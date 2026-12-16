/* clearhandles_probe.c -- HClearAllHalconHandlesAndIds.

   With no handles outstanding the call has nothing to do beyond fetching and
   releasing the calling instance, so it must succeed and be repeatable. The
   interesting assertion is that a second call still succeeds: a registry left in a
   half-detached state would show up there. */
#include <stdio.h>
#include "Halcon.h"

extern HLibExport Herror HClearAllHalconHandlesAndIds(Hproc_handle proc);

int main(void)
{
  Hproc_handle proc = NULL;

  setvbuf(stdout, NULL, _IONBF, 0);

  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  printf("proc ok\n");

  printf("first=%d\n", (int)HClearAllHalconHandlesAndIds(proc));
  printf("second=%d\n", (int)HClearAllHalconHandlesAndIds(proc));
  printf("explicit_null=%d\n", (int)HClearAllHalconHandlesAndIds(NULL));

  HDeleteHProc(proc, false, H_MSG_OK);
  printf("end\n");
  return 0;
}
