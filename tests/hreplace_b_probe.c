#include <stdio.h>
#include <string.h>
#include "Halcon.h"

typedef struct ProbeTuple
{
  INT4_8 value; int32_t type; int32_t pad0;
  INT4_8 num; INT4_8 capacity; int32_t flags; int32_t pad2; void* elem;
} ProbeTuple;

extern Herror HctCreateArray(Hproc_handle, ProbeTuple*, int, INT4_8, int);
extern Herror HctSetArrayFromCopy(Hproc_handle, ProbeTuple*, int, void const*, INT4_8, int);
extern Herror HctCopyArray(Hproc_handle, ProbeTuple*, ProbeTuple*, int);
extern Herror HReplaceElements(Hproc_handle, ProbeTuple**, ProbeTuple const*, ProbeTuple const*);

static INT4_8 const BASE3[] = { 10, 20, 30 };
static INT4_8 const V99[] = { 99 };
static INT4_8 const I0[] = { 0 };
static INT4_8 const I1[] = { 1 };
static INT4_8 const I2[] = { 2 };

static void fresh(Hproc_handle proc, ProbeTuple* t)
{
  memset(t, 0, sizeof *t);
  t->elem = t;
  HctCreateArray(proc, t, 1, 10, 2);
  HctSetArrayFromCopy(proc, t, 1, BASE3, 3, 2);
}

static void run(Hproc_handle proc, char const* tag, INT4_8 const* ix, INT4_8 n)
{
  ProbeTuple t, idx, val;
  ProbeTuple* tp = &t;

  fresh(proc, &t);
  printf("%s ref=%lld ", tag, (long long)*(INT4_8*)((char*)t.elem - 0x10));
  memset(&idx, 0, sizeof idx); idx.elem = &idx;
  HctSetArrayFromCopy(proc, &idx, 1, ix, n, 2);
  memset(&val, 0, sizeof val); val.elem = &val;
  HctSetArrayFromCopy(proc, &val, 1, V99, 1, 2);
  printf("rc=%d num=%lld cap=%lld vals=%lld,%lld,%lld\n",
         (int)HReplaceElements(NULL, &tp, &idx, &val),
         (long long)t.num, (long long)t.capacity,
         (long long)((INT4_8*)t.elem)[0], (long long)((INT4_8*)t.elem)[1],
         (long long)((INT4_8*)t.elem)[2]);
}

int main(void)
{
  Hproc_handle proc = NULL;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }

  run(proc, "idx0 ", I0, 1);
  run(proc, "idx1 ", I1, 1);
  run(proc, "idx2 ", I2, 1);

  /* shared block, fresh state */
  {
    ProbeTuple a, b, idx, val;

    fresh(proc, &a);
    memset(&b, 0, sizeof b);
    b.elem = &b;
    HctCopyArray(proc, &b, &a, 2);
    printf("shared ref=%lld same=%d ", (long long)*(INT4_8*)((char*)b.elem - 0x10),
           a.elem == b.elem ? 1 : 0);
    memset(&idx, 0, sizeof idx); idx.elem = &idx;
    HctSetArrayFromCopy(proc, &idx, 1, I0, 1, 2);
    memset(&val, 0, sizeof val); val.elem = &val;
    HctSetArrayFromCopy(proc, &val, 1, V99, 1, 2);
    {
      ProbeTuple* bp = &b;

    printf("rc=%d same=%d a=%lld,%lld,%lld b=%lld,%lld,%lld\n",
           (int)HReplaceElements(NULL, &bp, &idx, &val),
           a.elem == b.elem ? 1 : 0,
           (long long)((INT4_8*)a.elem)[0], (long long)((INT4_8*)a.elem)[1],
           (long long)((INT4_8*)a.elem)[2],
           (long long)((INT4_8*)b.elem)[0], (long long)((INT4_8*)b.elem)[1],
           (long long)((INT4_8*)b.elem)[2]);
    }
  }

  /* doubles into a long tuple */
  {
    ProbeTuple t, idx, val;
    ProbeTuple* tp = &t;
    static double const D15[] = { 1.5 };

    fresh(proc, &t);
    memset(&idx, 0, sizeof idx); idx.elem = &idx;
    HctSetArrayFromCopy(proc, &idx, 1, I1, 1, 2);
    memset(&val, 0, sizeof val); val.elem = &val;
    HctSetArrayFromCopy(proc, &val, 2, D15, 1, 2);
    printf("mixed rc=%d type=%d num=%lld v0=%lld t0=%d t1=%d\n",
           (int)HReplaceElements(NULL, &tp, &idx, &val), t.type, (long long)t.num,
           (long long)*(INT4_8*)t.elem, *(int*)((int*)t.elem + 2),
           *(int*)((int*)t.elem + 6));
  }

  HDeleteHProc(proc, false, H_MSG_OK);
  printf("end\n");
  return 0;
}
