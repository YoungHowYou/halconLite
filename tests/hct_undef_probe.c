/* hct_undef_probe.c -- HctInsertUndef.

   Prints header words and element values. Undefined longs and doubles read as zero;
   an undefined string is the shared sentinel, so only whether the slot is undefined
   and whether the neighbours survived is reported. */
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
extern Herror HctInsertUndef(Hproc_handle proc, ProbeTuple* t, INT4_8 count,
                             INT4_8 index, int mode);

static void words(char const* tag, ProbeTuple const* t)
{
  printf("%-24s type=%-3d num=%-3lld cap=%-3lld flags=%d\n", tag, t->type,
         (long long)t->num, (long long)t->capacity, t->flags);
}

static void values(char const* tag, ProbeTuple const* t)
{
  INT4_8 i;

  printf("%-24s", tag);
  for (i = 0; i < t->num; i++)
    printf(" %lld", (long long)((INT4_8*)t->elem)[i]);
  printf("\n");
}

int main(void)
{
  Hproc_handle proc = NULL;
  static INT4_8 const four[4] = { 11, 22, 33, 44 };
  ProbeTuple t;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  printf("proc ok\n");

  /* 1. two undefined slots in the middle push the tail right */
  memset(&t, 0, sizeof t);
  if (HctCreateArray(proc, &t, 1, 10, 2) != 2) { printf("create failed\n"); return 1; }
  if (HctSetArrayFromCopy(proc, &t, 1, four, 4, 2) != 2) { printf("set failed\n"); return 1; }
  words("before", &t); values("  values", &t);
  if (HctInsertUndef(proc, &t, 2, 1, 2) != 2) { printf("insert failed\n"); return 1; }
  words("after (2 at 1)", &t); values("  values", &t);

  /* 2. inserting at the end appends */
  if (HctInsertUndef(proc, &t, 2, t.num, 2) != 2) { printf("append failed\n"); return 1; }
  words("after append", &t); values("  values", &t);

  /* 3. inserting past the end fills the gap as well */
  memset(&t, 0, sizeof t);
  if (HctCreateArray(proc, &t, 1, 10, 2) != 2) { printf("c2 failed\n"); return 1; }
  if (HctSetArrayFromCopy(proc, &t, 1, four, 2, 2) != 2) { printf("s2 failed\n"); return 1; }
  words("before gap", &t); values("  values", &t);
  if (HctInsertUndef(proc, &t, 1, 5, 2) != 2) { printf("gap failed\n"); return 1; }
  words("after gap", &t); values("  values", &t);

  /* 4. strings get the sentinel, and the earlier ones survive */
  {
    static char const* texts[3] = { "alpha", "beta", "gamma" };
    ProbeTuple st;

    memset(&st, 0, sizeof st);
    st.elem = &st;
    if (HctSetArrayFromCopy(proc, &st, 4, texts, 3, 2) != 2) { printf("str failed\n"); return 1; }
    words("strings before", &st);
    if (HctInsertUndef(proc, &st, 2, 1, 2) != 2) { printf("str ins failed\n"); return 1; }
    words("strings after", &st);
    printf("  distinct=%d %d %d %d %d\n",
           ((char**)st.elem)[0] != ((char**)st.elem)[1] ? 1 : 0,
           ((char**)st.elem)[1] != ((char**)st.elem)[2] ? 1 : 0,
           ((char**)st.elem)[1] == ((char**)st.elem)[2] ? 1 : 0,
           ((char**)st.elem)[3] != ((char**)st.elem)[4] ? 1 : 0,
           ((char**)st.elem)[1] == ((char**)st.elem)[4] ? 1 : 0);
    printf("  text %s | %s | %s\n", ((char**)st.elem)[0], ((char**)st.elem)[3],
           ((char**)st.elem)[4]);
  }

  /* 5. a shared block is made private before the edit */
  {
    ProbeTuple a, b;

    memset(&a, 0, sizeof a);
    if (HctCreateArray(proc, &a, 1, 10, 2) != 2) { printf("a failed\n"); return 1; }
    if (HctSetArrayFromCopy(proc, &a, 1, four, 4, 2) != 2) { printf("as failed\n"); return 1; }
    memset(&b, 0, sizeof b);
    b.elem = &b;
    if (HctCopyArray(proc, &b, &a, 2) != 2) { printf("copy failed\n"); return 1; }
    printf("shared same=%d\n", a.elem == b.elem ? 1 : 0);
    if (HctInsertUndef(proc, &b, 1, 0, 2) != 2) { printf("b ins failed\n"); return 1; }
    printf("shared same=%d\n", a.elem == b.elem ? 1 : 0);
    words("a kept", &a); values("  a values", &a);
    words("b edited", &b); values("  b values", &b);
  }

  /* 6. a scalar becomes a mixed array when the result no longer fits one value */
  {
    ProbeTuple sc;

    memset(&sc, 0, sizeof sc);
    sc.value = 7;
    sc.type = 1;
    sc.num = 1;
    sc.elem = &sc;
    words("scalar", &sc);
    if (HctInsertUndef(proc, &sc, 2, 1, 2) != 2) { printf("scalar ins failed\n"); return 1; }
    words("scalar grown", &sc);
    if (sc.type == 8)
    {
      ProbeMixed const* m = (ProbeMixed const*)sc.elem;

      printf("  elements [%lld|%d] [%lld|%d] [%lld|%d]\n", (long long)m[0].value,
             m[0].type, (long long)m[1].value, m[1].type, (long long)m[2].value,
             m[2].type);
    }
    else
    {
      values("  values", &sc);
    }
  }

  HDeleteHProc(proc, false, H_MSG_OK);
  printf("end\n");
  return 0;
}
