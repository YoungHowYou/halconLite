/* cliict_probe.c -- CLIStoreICTEnc publishes an input tuple into the call context.

   The observable contract has two halves. Publishing is unconditional: after the
   call the pointer array at ctx+0x108+par*8 must point at the tuple, and a scalar
   tuple must have been re-seated on itself. Transcoded text lands in the slot body
   instead, which the shipped body reaches arithmetically at ctx+0x1A8+par*0x30.

   Only the published pointer and the tuple's own header are reported, because the
   slot contents depend on the machine's codeset.

   No return code is reported: the shipped body is declared void, and its return
   register still holds whatever the last call in it left behind, so comparing that
   value would be comparing noise. */
#include <stdio.h>
#include <string.h>
#include "Halcon.h"

typedef struct ProbeTuple
{
  INT4_8 value; int32_t type; int32_t pad0;
  INT4_8 num; INT4_8 capacity; int32_t flags; int32_t pad2; void* elem;
} ProbeTuple;

extern HLibExport Herror HctSetArrayFromCopy(Hproc_handle proc, ProbeTuple* dst,
                                            int srcType, void const* srcElem,
                                            INT4_8 srcNum, int mode);
extern HLibExport Herror CLIStoreICTEnc(Hproc_handle proc, int par,
                                       ProbeTuple* tuple, char encoded);

#define CTX_IN_CTRL_PTR  0x108
#define CTX_IN_CTRL_SLOT 0x1a8

int main(void)
{
  Hproc_handle proc = NULL;
  static char const* texts[2] = { "alpha", "beta" };
  ProbeTuple t;
  char*      ctx;
  void**     arr;
  char*      slot;
  Herror     rc;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  printf("proc ok\n");

  ctx  = *((char**)proc + 4); /* proc->ctx is the fifth pointer */
  arr  = (void**)(void*)(ctx + CTX_IN_CTRL_PTR);
  slot = ctx + CTX_IN_CTRL_SLOT;

  printf("slot_clear_before=%d\n", arr[0] == NULL ? 1 : 0);

  /* A string array, so the transcoding path is taken when the encodings differ. */
  memset(&t, 0, sizeof t);
  t.elem = &t;
  if (HctSetArrayFromCopy(proc, &t, 4, texts, 2, 2) != H_MSG_OK)
  { printf("set failed\n"); return 1; }

  rc = CLIStoreICTEnc(proc, 0, &t, 0);
  (void)rc;
  printf("published=%d\n", arr[0] == (void*)&t ? 1 : 0);
  printf("elem_alive=%d\n", t.elem != NULL ? 1 : 0);
  printf("num_kept=%d\n", t.num == 2 ? 1 : 0);

  /* The slot body now describes the same shape, whether or not it was re-written. */
  printf("slot_type=%d\n", *(int*)(slot + 8));
  printf("slot_num=%d\n", (int)*(INT4_8*)(slot + 0x10));

  /* A scalar is re-seated on itself before publishing. */
  {
    ProbeTuple s;

    memset(&s, 0, sizeof s);
    s.value = 7;
    s.type = 1;
    s.num = 1;
    s.elem = (void*)0x1;   /* deliberately not self, to see the re-seat */
    rc = CLIStoreICTEnc(proc, 1, &s, 0);
    (void)rc;
    printf("scalar_reseated=%d\n", s.elem == (void*)&s ? 1 : 0);
    printf("scalar_published=%d\n", arr[1] == (void*)&s ? 1 : 0);
  }

  HDeleteHProc(proc, false, H_MSG_OK);
  printf("end\n");
  return 0;
}
