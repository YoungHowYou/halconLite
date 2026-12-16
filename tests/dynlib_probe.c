/* dynlib_probe.c -- HDynLibOpen / HDynLibLookup / HDynLibClose.

   Exercises the three calls the way a plugin loader does: open kernel32, open it
   again to prove the handle is shared, resolve a symbol and call it, ask for a
   symbol that does not exist, then close both references. Only structural facts
   are printed -- handle and function addresses differ between runs. */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include "Halcon.h"

extern HLibExport Herror HDynLibOpen(char const* path, void** out, char report);
extern HLibExport Herror HDynLibLookup(void* lib, char const* name, void** out,
                                       char report);
extern HLibExport Herror HDynLibClose(void* lib);

typedef DWORD(WINAPI* GetPidFn)(void);

int main(void)
{
  Hproc_handle proc = NULL;
  void* a = NULL;
  void* b = NULL;
  void* fn = NULL;
  void* missing = NULL;
  void* bad = NULL;
  Herror rc;

  setvbuf(stdout, NULL, _IONBF, 0);

  /* The shipped loader reads the calling instance through HTSProcHandle, so an
     instance has to exist before any of the three calls is made. */
  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  printf("proc ok\n");

  rc = HDynLibOpen("kernel32.dll", &a, 0);
  printf("open_ok=%d\n", (rc == H_MSG_OK && a != NULL) ? 1 : 0);

  rc = HDynLibOpen("kernel32.dll", &b, 0);
  printf("reopen_ok=%d shared=%d\n", (rc == H_MSG_OK && b != NULL) ? 1 : 0,
         (a == b) ? 1 : 0);

  rc = HDynLibLookup(a, "GetCurrentProcessId", &fn, 0);
  printf("lookup_ok=%d\n", (rc == H_MSG_OK && fn != NULL) ? 1 : 0);
  if (fn != NULL)
  {
    DWORD got = ((GetPidFn)fn)();
    printf("call_correct=%d\n", (got == GetCurrentProcessId()) ? 1 : 0);
  }
  else
  {
    printf("call_correct=0\n");
  }

  rc = HDynLibLookup(a, "ThisSymbolDoesNotExist12345", &missing, 0);
  printf("miss_rc=%d miss_null=%d\n", (int)rc, missing == NULL ? 1 : 0);

  rc = HDynLibClose(a);
  printf("close1_rc=%d\n", (int)rc);
  rc = HDynLibClose(b);
  printf("close2_rc=%d\n", (int)rc);

  rc = HDynLibOpen("no_such_library_12345.dll", &bad, 0);
  printf("bad_rc=%d bad_null=%d\n", (int)rc, bad == NULL ? 1 : 0);

  HDeleteHProc(proc, false, H_MSG_OK);
  return 0;
}
