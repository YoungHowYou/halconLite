/* hct_element_probe.c -- does growing a tuple preserve the elements it already
   has? Needed because HctInsertArray left only the inserted values behind, which
   is either its own defect or the shared regrow path losing data. */
#include <stdio.h>
#include <string.h>
#include "Halcon.h"

typedef struct
{
  INT4_8 value; int32_t type; int32_t pad0;
  INT4_8 num; INT4_8 capacity; int32_t flags; int32_t pad2; void* elem;
} ProbeTuple;

extern Herror HctCreateArray(Hproc_handle proc, ProbeTuple* t, int elem_type,
                             INT4_8 capacity, int memtype);
extern Herror HctAppendArray(Hproc_handle proc, ProbeTuple* t, int memtype,
                             void const* src, INT4_8 count, INT4_8 mode);

static void dump(char const* tag, ProbeTuple const* t)
{
  INT4_8 const* e = (INT4_8 const*)t->elem;
  int i;

  printf("%-22s num=%-3lld cap=%-3lld  [", tag, (long long)t->num,
         (long long)t->capacity);
  for (i = 0; i < t->num && i < 8; i++)
    printf("%lld%s", (long long)e[i], (i + 1 < t->num && i < 7) ? " " : "");
  printf("]\n");
}

int main(void)
{
  static INT4_8 const a[] = { 1, 2, 3, 4 };
  static INT4_8 const b[] = { 77, 88 };
  Hproc_handle proc = NULL;
  ProbeTuple   t;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) return 1;

  memset(&t, 0, sizeof t);
  if (HctCreateArray(proc, &t, 1, 10, 1) != H_MSG_OK) return 1;
  dump("after create", &t);
  printf("append 4 -> %d\n", HctAppendArray(proc, &t, 1, a, 4, 2));
  dump("after append 4", &t);
  printf("append 2 -> %d\n", HctAppendArray(proc, &t, 1, b, 2, 2));
  dump("after append 2 (regrow)", &t);

  HDeleteHProc(proc, false, H_MSG_OK);
  return 0;
}