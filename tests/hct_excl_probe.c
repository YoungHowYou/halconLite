/* hct_excl_probe.c -- HctMakeArrayExclusive.

   Reports the header words, whether a second tuple still shares the block, and the
   element values, which together show that the call really produced a private
   block instead of handing back the old one. */
#include <stdio.h>
#include <string.h>
#include "Halcon.h"

typedef struct ProbeTuple
{
  INT4_8 value; int32_t type; int32_t pad0;
  INT4_8 num; INT4_8 capacity; int32_t flags; int32_t pad2; void* elem;
} ProbeTuple;

typedef struct ProbeMixed
{
  INT4_8 value; int32_t type; int32_t pad;
} ProbeMixed;

extern Herror HctCreateArray(Hproc_handle proc, ProbeTuple* t, int elem_type,
                             INT4_8 capacity, int memtype);
extern Herror HctSetArrayFromCopy(Hproc_handle proc, ProbeTuple* dst,
                                 int srcType, void const* srcElem,
                                 INT4_8 srcNum, int mode);
extern Herror HctCopyArray(Hproc_handle proc, ProbeTuple* dst, ProbeTuple* src,
                           int mode);
extern Herror HctConvert2Mixed(Hproc_handle proc, ProbeTuple* t, int mode);
extern Herror HctMakeArrayExclusive(Hproc_handle proc, ProbeTuple* t);

static void words(char const* tag, ProbeTuple const* t)
{
  printf("%-22s type=%-3d num=%-3lld cap=%-3lld flags=%d\n", tag, t->type,
         (long long)t->num, (long long)t->capacity, t->flags);
}

static INT4_8 refcount(ProbeTuple const* t)
{
  if (t->capacity <= 0 || t->elem == NULL)
    return -1;
  return *(INT4_8 const*)((char const*)t->elem - 0x10);
}

int main(void)
{
  Hproc_handle proc = NULL;
  static INT4_8 const longs[4] = { 11, 22, 33, 44 };
  ProbeTuple   t;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  printf("proc ok\n");

  /* 1. an exclusive block is rebuilt with exactly as many slots as it holds */
  memset(&t, 0, sizeof t);
  if (HctCreateArray(proc, &t, 1, 10, 2) != 2) { printf("create failed\n"); return 1; }
  if (HctSetArrayFromCopy(proc, &t, 1, longs, 4, 2) != 2) { printf("set failed\n"); return 1; }
  words("before", &t);
  printf("  ref=%lld\n", (long long)refcount(&t));
  if (HctMakeArrayExclusive(proc, &t) != 2) { printf("excl failed\n"); return 1; }
  words("after", &t);
  printf("  elems %lld %lld %lld %lld ref=%lld\n", (long long)((INT4_8*)t.elem)[0],
         (long long)((INT4_8*)t.elem)[1], (long long)((INT4_8*)t.elem)[2],
         (long long)((INT4_8*)t.elem)[3], (long long)refcount(&t));

  /* 2. a shared block becomes private and the other owner keeps its reference */
  {
    ProbeTuple a, b;

    memset(&a, 0, sizeof a);
    if (HctCreateArray(proc, &a, 1, 10, 2) != 2) { printf("a create failed\n"); return 1; }
    if (HctSetArrayFromCopy(proc, &a, 1, longs, 4, 2) != 2) { printf("a set failed\n"); return 1; }
    memset(&b, 0, sizeof b);
    b.elem = &b;
    if (HctCopyArray(proc, &b, &a, 2) != 2) { printf("b copy failed\n"); return 1; }
    printf("shared  same=%d refA=%lld refB=%lld\n", a.elem == b.elem ? 1 : 0,
           (long long)refcount(&a), (long long)refcount(&b));
    if (HctMakeArrayExclusive(proc, &b) != 2) { printf("b excl failed\n"); return 1; }
    printf("excl b  same=%d refA=%lld refB=%lld\n", a.elem == b.elem ? 1 : 0,
           (long long)refcount(&a), (long long)refcount(&b));
    printf("  a elems %lld %lld  b elems %lld %lld\n", (long long)((INT4_8*)a.elem)[0],
           (long long)((INT4_8*)a.elem)[1], (long long)((INT4_8*)b.elem)[0],
           (long long)((INT4_8*)b.elem)[1]);
  }

  /* 3. mixed elements keep both halves */
  memset(&t, 0, sizeof t);
  if (HctCreateArray(proc, &t, 1, 10, 2) != 2) { printf("m create failed\n"); return 1; }
  if (HctSetArrayFromCopy(proc, &t, 1, longs, 3, 2) != 2) { printf("m set failed\n"); return 1; }
  if (HctConvert2Mixed(proc, &t, 2) != 2) { printf("m convert failed\n"); return 1; }
  words("mixed before", &t);
  if (HctMakeArrayExclusive(proc, &t) != 2) { printf("m excl failed\n"); return 1; }
  words("mixed after", &t);
  {
    ProbeMixed const* m = (ProbeMixed const*)t.elem;

    printf("  elements [%lld|%d] [%lld|%d] [%lld|%d]\n", (long long)m[0].value,
           m[0].type, (long long)m[1].value, m[1].type, (long long)m[2].value,
           m[2].type);
  }

  /* 4. a scalar is just reset */
  {
    ProbeTuple sc;

    memset(&sc, 0, sizeof sc);
    sc.value = 9;
    sc.type = 1;
    sc.num = 1;
    sc.elem = &sc;
    if (HctMakeArrayExclusive(proc, &sc) != 2) { printf("scalar failed\n"); return 1; }
    words("scalar", &sc);
  }

  /* 5. strings move across with their bodies intact */
  {
    static char const* texts[3] = { "alpha", "beta", "gamma" };
    ProbeTuple st;

    memset(&st, 0, sizeof st);
    st.elem = &st;
    if (HctSetArrayFromCopy(proc, &st, 4, texts, 3, 2) != 2) { printf("str set failed\n"); return 1; }
    words("strings before", &st);
    if (HctMakeArrayExclusive(proc, &st) != 2) { printf("str excl failed\n"); return 1; }
    words("strings after", &st);
    printf("  text %s %s %s\n", ((char**)st.elem)[0], ((char**)st.elem)[1],
           ((char**)st.elem)[2]);
  }

  HDeleteHProc(proc, false, H_MSG_OK);
  printf("end\n");
  return 0;
}
