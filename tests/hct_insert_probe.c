/* hct_insert_probe.c -- behaviour of the shipping HctInsertArray.

   0x867bc0 is entered with proc, tuple, index, type, then three arguments on the
   stack. `mov esi, r9d` shows the fourth is the element type and that zero there
   is the error path; the stack slots at [rsp+0xb8] and [rsp+0xc0] are the count
   and the mode. The middle stack slot is exercised too so the layout is not
   assumed. */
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
extern Herror HctInsertArray(Hproc_handle proc, ProbeTuple* t, INT4_8 index,
                             int elem_type, void const* src, INT4_8 count,
                             INT4_8 mode);

static void dump(char const* tag, ProbeTuple const* t, INT4_8 const* got)
{
  printf("%-26s num=%-3lld cap=%-3lld flags=%d type=%-2d  [%lld %lld %lld %lld]\n",
         tag, (long long)t->num, (long long)t->capacity, t->flags, t->type,
         (long long)got[0], (long long)got[1], (long long)got[2],
         (long long)got[3]);
}

int main(void)
{
  static INT4_8 const base[]  = { 1, 2, 3, 4 };
  static INT4_8 const ins[]   = { 77, 88 };
  static INT4_8 const idxs[]  = { 0, 2, 4 };
  static INT4_8 const modes[] = { 0, 1, 2 };
  Hproc_handle proc = NULL;
  int          ii, mi;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) return 1;

  for (ii = 0; ii < 3; ii++)
  {
    for (mi = 0; mi < 3; mi++)
    {
      ProbeTuple t;
      Herror rc;
      char tag[64];

      memset(&t, 0, sizeof t);
      if (HctCreateArray(proc, &t, 1, 10, 1) != H_MSG_OK) return 1;
      if (HctAppendArray(proc, &t, 1, base, 4, 2) != H_MSG_OK) return 1;
      rc = HctInsertArray(proc, &t, idxs[ii], 1, ins, 2, modes[mi]);
      sprintf_s(tag, sizeof tag, "idx=%lld mode=%lld rc=%d",
                (long long)idxs[ii], (long long)modes[mi], rc);
      dump(tag, &t, (INT4_8 const*)t.elem);
    }
  }
  HDeleteHProc(proc, false, H_MSG_OK);
  return 0;
}