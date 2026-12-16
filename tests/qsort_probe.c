/* qsort_probe.c -- HQSort orders a raw array through a caller supplied comparator.

   The result of a sort is fully determined by the comparison function, so the
   report is the ordered data itself. Coverage: an unordered run, an already sorted
   run, a reversed run, duplicates, and the degenerate counts that must be no-ops. */
#include <stdio.h>
#include <string.h>
#include "Halcon.h"

typedef int (*Cmp)(void const*, void const*);

extern HLibExport Herror HQSort(Hproc_handle proc, void* base, INT4_8 count,
                                INT4_8 elem_size, Cmp cmp);

static int CmpLong(void const* pa, void const* pb)
{
  INT4_8 const a = *(INT4_8 const*)pa;
  INT4_8 const b = *(INT4_8 const*)pb;

  return (a > b) - (a < b);
}

static void show(char const* tag, INT4_8 const* v, INT4_8 n, Herror rc)
{
  INT4_8 i;

  printf("%-14s rc=%d n=%d:", tag, (int)rc, (int)n);
  for (i = 0; i < n; i++)
    printf(" %d", (int)v[i]);
  printf("\n");
}

int main(void)
{
  Hproc_handle proc = NULL;
  INT4_8 a[6] = { 5, 2, 9, 1, 7, 3 };
  INT4_8 b[5] = { 1, 2, 3, 4, 5 };
  INT4_8 c[5] = { 5, 4, 3, 2, 1 };
  INT4_8 d[6] = { 4, 2, 4, 1, 2, 4 };
  INT4_8 single[1] = { 42 };
  Herror rc;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  printf("proc ok\n");

  rc = HQSort(proc, a, 6, (INT4_8)sizeof(INT4_8), CmpLong);
  show("mixed", a, 6, rc);

  rc = HQSort(proc, b, 5, (INT4_8)sizeof(INT4_8), CmpLong);
  show("sorted", b, 5, rc);

  rc = HQSort(proc, c, 5, (INT4_8)sizeof(INT4_8), CmpLong);
  show("reversed", c, 5, rc);

  rc = HQSort(proc, d, 6, (INT4_8)sizeof(INT4_8), CmpLong);
  show("duplicates", d, 6, rc);

  rc = HQSort(proc, single, 1, (INT4_8)sizeof(INT4_8), CmpLong);
  show("single", single, 1, rc);

  rc = HQSort(proc, a, 0, (INT4_8)sizeof(INT4_8), CmpLong);
  show("zero", a, 0, rc);

  HDeleteHProc(proc, false, H_MSG_OK);
  printf("end\n");
  return 0;
}
