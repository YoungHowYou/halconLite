/* handletolong_probe.c -- HHandleToLong answers the pointer as a long.

   A null handle answers zero without touching anything. A non-null value comes
   back unchanged, because the instance's TSPS node carries a zero byte at +0x4C
   in both builds, which selects the branch that does not tag the handle.
   Addresses differ between runs, so only the round trip is reported. */
#include <stdio.h>
#include <string.h>
#include "Halcon.h"

extern HLibExport Hlong HHandleToLong(Hproc_handle proc, void* handle);

int main(void)
{
  Hproc_handle proc = NULL;
  char         object[64];

  setvbuf(stdout, NULL, _IONBF, 0);

  printf("null_zero=%d\n", HHandleToLong(NULL, NULL) == 0 ? 1 : 0);

  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  printf("proc ok\n");

  memset(object, 0, sizeof object);
  printf("roundtrip_proc=%d\n",
         (void*)(intptr_t)HHandleToLong(proc, object) == (void*)object ? 1 : 0);
  printf("roundtrip_null=%d\n",
         (void*)(intptr_t)HHandleToLong(NULL, object) == (void*)object ? 1 : 0);

  HDeleteHProc(proc, false, H_MSG_OK);
  printf("end\n");
  return 0;
}
