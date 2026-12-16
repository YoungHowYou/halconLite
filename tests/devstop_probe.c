/* devstop_probe.c -- HDevStop and HDevReleaseStop over the documented modes.
   Both export the same answer on a runtime with no registered stop callbacks,
   which is what lets the two builds be compared directly. */
#include <stdio.h>
#include "Halcon.h"
#include "hlib/HInstance.h"

int main(void)
{
  static int const modes[] = { 0, 1, 2, 0x13, 0x14, 0x15, 0x16, 0x17, -1, 100 };
  Hproc_handle proc = NULL;
  int i;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  for (i = 0; i < (int)(sizeof modes / sizeof modes[0]); i++)
  {
    Herror a = HDevStop(modes[i]);
    Herror b = HDevReleaseStop();
    printf("mode=%-4d stop=%-4d release=%-4d\n", modes[i], a, b);
  }
  HDeleteHProc(proc, false, H_MSG_OK);
  return 0;
}