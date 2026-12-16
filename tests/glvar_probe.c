/* glvar_probe.c -- HAccessGlVar boundary behaviour.

   The three error codes and the accepted element range are what a differential can
   actually compare: the stored values themselves are internal runtime state on the
   shipped side and per-instance slots here, so only the accept/reject decisions are
   reported.

   Modes come from HConst.h: 0 write, 1 read, 2 init, 3 get address, 4 realloc,
   5 lock, 6 unlock, 7 or, 8 and, 9 write reference, 10 read reference. */
#include <stdio.h>
#include "Halcon.h"

extern HLibExport Herror HAccessGlVar(Hproc_handle proc, int element,
                                      unsigned mode, int* out, double value,
                                      char* out_str, void* key, INT4_8 index);

static int call(Hproc_handle p, int el, unsigned mode)
{
  int    v = 0;
  return (int)HAccessGlVar(p, el, mode, &v, 0.0, NULL, NULL, 0);
}

int main(void)
{
  Hproc_handle proc = NULL;
  int          v = 0;

  setvbuf(stdout, NULL, _IONBF, 0);

  printf("null_proc=%d\n", call(NULL, 2, 1));

  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  printf("proc ok\n");

  /* element range: the shipped jump table spans 2..180 */
  printf("el_0=%d\n",   call(proc, 0, 1));
  printf("el_1=%d\n",   call(proc, 1, 1));
  printf("el_2=%d\n",   call(proc, 2, 1));
  printf("el_180=%d\n", call(proc, 180, 1));
  printf("el_181=%d\n", call(proc, 181, 1));
  printf("el_999=%d\n", call(proc, 999, 1));

  /* lock and unlock are element independent */
  printf("lock=%d\n",   call(proc, 2, 5));
  printf("unlock=%d\n", call(proc, 2, 6));

  /* a write followed by a read must agree with itself */
  (void)HAccessGlVar(proc, 2, 0, NULL, 21.0, NULL, NULL, 0);
  (void)HAccessGlVar(proc, 2, 1, &v, 0.0, NULL, NULL, 0);
  printf("roundtrip=%d\n", v);

  (void)HAccessGlVar(proc, 2, 2, NULL, 0.0, NULL, NULL, 0);
  (void)HAccessGlVar(proc, 2, 1, &v, 0.0, NULL, NULL, 0);
  printf("after_init=%d\n", v);

  /* bitwise or / and */
  (void)HAccessGlVar(proc, 2, 0, NULL, 8.0, NULL, NULL, 0);
  (void)HAccessGlVar(proc, 2, 7, NULL, 4.0, NULL, NULL, 0);
  (void)HAccessGlVar(proc, 2, 1, &v, 0.0, NULL, NULL, 0);
  printf("after_or=%d\n", v);
  (void)HAccessGlVar(proc, 2, 8, NULL, 12.0, NULL, NULL, 0);
  (void)HAccessGlVar(proc, 2, 1, &v, 0.0, NULL, NULL, 0);
  printf("after_and=%d\n", v);

  HDeleteHProc(proc, false, H_MSG_OK);
  printf("end\n");
  return 0;
}
