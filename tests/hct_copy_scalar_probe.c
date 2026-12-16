/* hct_copy_scalar_probe.c -- what HctCopyArray does to a scalar's elem.

   A scalar tuple keeps its value in the tuple itself, so `elem` names the tuple
   address. Deleting a tuple and assigning it to another one copies the header
   verbatim; whether the destination's `elem` is then re-pointed at the
   destination or still names the source decides whether the destination is
   usable after the source is released. */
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
extern Herror HctCopyArray(Hproc_handle proc, ProbeTuple* dst, ProbeTuple* src,
                           int mode);

int main(void)
{
  Hproc_handle proc = NULL;
  ProbeTuple   src, dst;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) return 1;

  memset(&src, 0, sizeof src);
  HctCreateArray(proc, &src, 4, 0, 1);
  printf("scalar: type=%d num=%lld cap=%lld elem_self=%d\n", src.type,
         (long long)src.num, (long long)src.capacity,
         src.elem == (void*)&src ? 1 : 0);

  memset(&dst, 0, sizeof dst);
  printf("copy rc=%d\n", (int)HctCopyArray(proc, &dst, &src, 1));
  printf("dst: type=%d num=%lld cap=%lld elem_self=%d elem_is_src=%d\n",
         dst.type, (long long)dst.num, (long long)dst.capacity,
         dst.elem == (void*)&dst ? 1 : 0, dst.elem == (void*)&src ? 1 : 0);

  HDeleteHProc(proc, false, H_MSG_OK);
  return 0;
}
