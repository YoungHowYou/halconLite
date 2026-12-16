/* ext_error_probe.c -- the extended error record in the instance private block.

   Both builds carry the same HProcInstance layout, so the probe reaches p28 the
   way the shipped bodies do (instance+0x28) and reports the record fields at
   their documented offsets. That turns an otherwise invisible side effect into
   something two builds can be compared on. */
#include <stdio.h>
#include <string.h>
#include "Halcon.h"
#include "hlib/HInstance.h"

#define P28_FLAGS   0xB0
#define P28_CREATOR 0xB8
#define P28_CODE    0xC0
#define P28_MSG     0xC8

static void dump(char const* tag, Hproc_handle proc)
{
  unsigned char* p = *(unsigned char**)((char*)proc + 0x28);
  char*          msg;
  unsigned int   flags;
  long long      code;
  long long      creator;

  if (p == NULL) { printf("%-16s p28=null\n", tag); return; }
  flags   = *(unsigned int*)(p + P28_FLAGS);
  creator = *(long long*)(p + P28_CREATOR);
  code    = *(long long*)(p + P28_CODE);
  msg     = *(char**)(p + P28_MSG);
  printf("%-16s flags=%u creator=%lld code=%lld msg=%s\n", tag, flags, creator,
         code, (flags & 2) && msg ? msg : "-");
}

int main(void)
{
  Hproc_handle proc = NULL;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  printf("proc ok\n");

  dump("initial", proc);

  printf("set        rc=%d\n", HSetExtendedErrorInfo(proc, 2198, "boom"));
  dump("after set", proc);

  printf("set again  rc=%d\n", HSetExtendedErrorInfo(proc, 5000, "second longer text"));
  dump("after again", proc);

  printf("set null   rc=%d\n", HSetExtendedErrorInfo(proc, 1234, NULL));
  dump("after null", proc);

  printf("set empty  rc=%d\n", HSetExtendedErrorInfo(proc, 77, ""));
  dump("after empty", proc);

  printf("clear      rc=%d\n", HClearExtendedErrorInfo(proc));
  dump("after clear", proc);

  printf("clear2     rc=%d\n", HClearExtendedErrorInfo(proc));
  dump("after clear2", proc);

  HDeleteHProc(proc, false, H_MSG_OK);
  printf("end\n");
  return 0;
}