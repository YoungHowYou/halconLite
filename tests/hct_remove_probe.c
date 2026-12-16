/* hct_remove_probe.c -- HctRemove.

   Reports header words, surviving element values, and for a shared block whether the
   other owner kept its data. Removed strings are reported only through the survivors,
   since the freed ones are gone by design. */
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
extern Herror HctRemove(Hproc_handle proc, ProbeTuple* t, INT4_8 index,
                        INT4_8 count);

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
  static INT4_8 const five[5] = { 11, 22, 33, 44, 55 };
  ProbeTuple t;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  printf("proc ok\n");

  /* 1. remove one element from the middle */
  memset(&t, 0, sizeof t);
  if (HctCreateArray(proc, &t, 1, 10, 2) != 2) { printf("create failed\n"); return 1; }
  if (HctSetArrayFromCopy(proc, &t, 1, five, 5, 2) != 2) { printf("set failed\n"); return 1; }
  words("before", &t); values("  values", &t);
  if (HctRemove(proc, &t, 2, 1) != 2) { printf("remove failed\n"); return 1; }
  words("after [2,2]", &t); values("  values", &t);

  /* 2. remove a run of two */
  if (HctRemove(proc, &t, 1, 2) != 2) { printf("remove2 failed\n"); return 1; }
  words("after [1,2]", &t); values("  values", &t);

  /* 3. overrunning run is clipped, leaving a scalar */
  if (HctRemove(proc, &t, 1, 99) != 2) { printf("remove3 failed\n"); return 1; }
  words("after [1,99]", &t);
  printf("  scalar value=%lld\n", (long long)t.value);

  /* 4. out of range requests change nothing */
  memset(&t, 0, sizeof t);
  if (HctCreateArray(proc, &t, 1, 10, 2) != 2) { printf("c2 failed\n"); return 1; }
  if (HctSetArrayFromCopy(proc, &t, 1, five, 3, 2) != 2) { printf("s2 failed\n"); return 1; }
  if (HctRemove(proc, &t, 5, 1) != 2) { printf("remove4 failed\n"); return 1; }
  if (HctRemove(proc, &t, 0, 0) != 2) { printf("remove5 failed\n"); return 1; }
  words("after no-ops", &t); values("  values", &t);

  /* 5. a shared block is rebuilt so the other owner keeps everything */
  {
    ProbeTuple a, b;

    memset(&a, 0, sizeof a);
    if (HctCreateArray(proc, &a, 1, 10, 2) != 2) { printf("a failed\n"); return 1; }
    if (HctSetArrayFromCopy(proc, &a, 1, five, 5, 2) != 2) { printf("as failed\n"); return 1; }
    memset(&b, 0, sizeof b);
    b.elem = &b;
    if (HctCopyArray(proc, &b, &a, 2) != 2) { printf("copy failed\n"); return 1; }
    printf("shared same=%d\n", a.elem == b.elem ? 1 : 0);
    if (HctRemove(proc, &b, 1, 2) != 2) { printf("b remove failed\n"); return 1; }
    printf("shared same=%d\n", a.elem == b.elem ? 1 : 0);
    words("a kept", &a); values("  a values", &a);
    words("b removed", &b); values("  b values", &b);
  }

  /* 6. strings in the middle disappear, neighbours survive */
  {
    static char const* texts[4] = { "alpha", "beta", "gamma", "delta" };
    ProbeTuple st;

    memset(&st, 0, sizeof st);
    st.elem = &st;
    if (HctSetArrayFromCopy(proc, &st, 4, texts, 4, 2) != 2) { printf("str failed\n"); return 1; }
    words("strings before", &st);
    if (HctRemove(proc, &st, 1, 1) != 2) { printf("str remove failed\n"); return 1; }
    words("strings after", &st);
    printf("  text %s %s %s\n", ((char**)st.elem)[0], ((char**)st.elem)[1],
           ((char**)st.elem)[2]);
  }

  /* 7. mixed elements come out tagged correctly */
  memset(&t, 0, sizeof t);
  if (HctCreateArray(proc, &t, 1, 10, 2) != 2) { printf("m failed\n"); return 1; }
  if (HctSetArrayFromCopy(proc, &t, 1, five, 4, 2) != 2) { printf("ms failed\n"); return 1; }
  if (HctConvert2Mixed(proc, &t, 2) != 2) { printf("mix failed\n"); return 1; }
  if (HctRemove(proc, &t, 0, 2) != 2) { printf("mix remove failed\n"); return 1; }
  words("mixed after", &t);
  {
    ProbeMixed const* m = (ProbeMixed const*)t.elem;

    printf("  elements [%lld|%d] [%lld|%d]\n", (long long)m[0].value, m[0].type,
           (long long)m[1].value, m[1].type);
  }

  HDeleteHProc(proc, false, H_MSG_OK);
  printf("end\n");
  return 0;
}
