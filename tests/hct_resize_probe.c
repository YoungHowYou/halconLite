/* hct_resize_probe.c -- behaviour of the shipping HctResizeArray.

   The body at 0x877e00 takes proc, tuple, type, newsize and a fifth argument
   that arrives on the stack ([rsp+0xd0] after its own frame).  This probe keeps
   the tuple a plain long array and varies the target size, the type and the
   fifth argument, reporting what the call leaves behind. */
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
extern Herror HctResizeArray(Hproc_handle proc, ProbeTuple* t, int elem_type,
                             INT4_8 newsize, int arg5);

int main(void)
{
  static INT4_8 const sizes[]  = { 5, 10, 12, 20 };
  static int const   a5s[]     = { 0, 1, 2, 4 };
  Hproc_handle proc = NULL;
  INT4_8       src[2];
  int          si, ai;

  setvbuf(stdout, NULL, _IONBF, 0);
  src[0] = 11; src[1] = 22;
  if (HCreateHProc(-1, &proc) != H_MSG_OK) return 1;

  /* A: resize a plain long array, second argument fixed to the tuple type. */
  for (si = 0; si < 4; si++)
  {
    for (ai = 0; ai < 4; ai++)
    {
      ProbeTuple t;
      Herror rc;
      memset(&t, 0, sizeof t);
      if (HctCreateArray(proc, &t, 1, 10, 1) != H_MSG_OK) { printf("create failed\n"); return 1; }
      if (HctAppendArray(proc, &t, 1, src, 2, 2) != H_MSG_OK) { printf("append failed\n"); return 1; }
      rc = HctResizeArray(proc, &t, 1, sizes[si], a5s[ai]);
      printf("A size=%-3lld a5=%d  rc=%-5d num=%-3lld cap=%-3lld flags=%d\n",
             (long long)sizes[si], a5s[ai], rc, (long long)t.num,
             (long long)t.capacity, t.flags);
    }
  }

  /* B: same but asking to change the element type to mixed. */
  for (si = 0; si < 4; si++)
  {
    ProbeTuple t;
    Herror rc;
    memset(&t, 0, sizeof t);
    if (HctCreateArray(proc, &t, 1, 10, 1) != H_MSG_OK) { printf("create failed\n"); return 1; }
    if (HctAppendArray(proc, &t, 1, src, 2, 2) != H_MSG_OK) { printf("append failed\n"); return 1; }
    rc = HctResizeArray(proc, &t, 8, sizes[si], 1);
    printf("B mixed size=%-3lld rc=%-5d num=%-3lld cap=%-3lld flags=%d type=%d\n",
           (long long)sizes[si], rc, (long long)t.num, (long long)t.capacity,
           t.flags, t.type);
  }
  HDeleteHProc(proc, false, H_MSG_OK);
  return 0;
}