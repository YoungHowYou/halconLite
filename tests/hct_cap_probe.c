/* hct_cap_probe.c -- one variable at a time: what capacity does HctResizeArray
   choose for a request that does not strictly grow the element count? */
#include <stdio.h>
#include <string.h>
#include "Halcon.h"

typedef struct ProbeTuple
{
  INT4_8 value; int32_t type; int32_t pad0;
  INT4_8 num; INT4_8 capacity; int32_t flags; int32_t pad2; void* elem;
} ProbeTuple;

extern Herror HctCreateArray(Hproc_handle proc, ProbeTuple* t, int elem_type,
                             INT4_8 capacity, int memtype);
extern Herror HctAppendArray(Hproc_handle proc, ProbeTuple* t, int memtype,
                             void const* src, INT4_8 count, INT4_8 mode);
extern Herror HctSetArrayFromCopy(Hproc_handle proc, ProbeTuple* dst,
                                 int srcType, void const* srcElem,
                                 INT4_8 srcNum, int mode);
extern Herror HctResizeArray(Hproc_handle proc, ProbeTuple* t, int elem_type,
                             INT4_8 newsize, int mode);

static void show(char const* tag, ProbeTuple const* t, Herror rc, INT4_8 want)
{
  printf("%-30s want=%-4lld rc=%-5d num=%-4lld cap=%-4lld flags=%d type=%d\n",
         tag, (long long)want, rc, (long long)t->num, (long long)t->capacity,
         t->flags, t->type);
}

int main(void)
{
  Hproc_handle proc = NULL;
  static INT4_8 const longs[4] = { 11, 22, 33, 44 };
  static INT4_8 const two[2] = { 7, 8 };
  ProbeTuple t;
  Herror rc;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  printf("proc ok\n");

  /* a: empty-ish block, num == capacity == 10, ask for the same count */
  memset(&t, 0, sizeof t);
  if (HctCreateArray(proc, &t, 1, 10, 2) != 2) { printf("a create\n"); return 1; }
  rc = HctResizeArray(proc, &t, 8, 10, 2);
  show("a num10 cap10 -> 8 x10 m2", &t, rc, 10);

  /* b: four elements in a ten slot block, ask for exactly those four */
  memset(&t, 0, sizeof t);
  if (HctCreateArray(proc, &t, 1, 10, 2) != 2) { printf("b create\n"); return 1; }
  if (HctSetArrayFromCopy(proc, &t, 1, longs, 4, 2) != 2) { printf("b set\n"); return 1; }
  rc = HctResizeArray(proc, &t, 8, 4, 2);
  show("b num4  cap10 -> 8 x4  m2", &t, rc, 4);

  /* c: twelve elements in a twelve slot block, ask for exactly twelve */
  memset(&t, 0, sizeof t);
  if (HctCreateArray(proc, &t, 1, 10, 1) != 2) { printf("c create\n"); return 1; }
  if (HctAppendArray(proc, &t, 1, two, 2, 2) != 2) { printf("c append\n"); return 1; }
  printf("c before: num=%lld cap=%lld\n", (long long)t.num, (long long)t.capacity);
  rc = HctResizeArray(proc, &t, 8, 12, 1);
  show("c num12 cap12 -> 8 x12 m1", &t, rc, 12);

  /* d: twelve elements in a twelve slot block, ask for exactly twelve, mode 2 */
  memset(&t, 0, sizeof t);
  if (HctCreateArray(proc, &t, 1, 10, 2) != 2) { printf("d create\n"); return 1; }
  if (HctAppendArray(proc, &t, 2, two, 2, 2) != 2) { printf("d append\n"); return 1; }
  printf("d before: num=%lld cap=%lld\n", (long long)t.num, (long long)t.capacity);
  rc = HctResizeArray(proc, &t, 8, 12, 2);
  show("d num12 cap12 -> 8 x12 m2", &t, rc, 12);

  /* e: twelve elements, ask for ten */
  memset(&t, 0, sizeof t);
  if (HctCreateArray(proc, &t, 1, 10, 2) != 2) { printf("e create\n"); return 1; }
  if (HctAppendArray(proc, &t, 2, two, 2, 2) != 2) { printf("e append\n"); return 1; }
  rc = HctResizeArray(proc, &t, 8, 10, 2);
  show("e num12 cap12 -> 8 x10 m2", &t, rc, 10);

  /* f: twelve elements, ask for twenty */
  memset(&t, 0, sizeof t);
  if (HctCreateArray(proc, &t, 1, 10, 2) != 2) { printf("f create\n"); return 1; }
  if (HctAppendArray(proc, &t, 2, two, 2, 2) != 2) { printf("f append\n"); return 1; }
  rc = HctResizeArray(proc, &t, 8, 20, 2);
  show("f num12 cap12 -> 8 x20 m2", &t, rc, 20);

  HDeleteHProc(proc, false, H_MSG_OK);
  printf("end\n");
  return 0;
}
