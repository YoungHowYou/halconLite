/* halconroot_probe.c -- HGetHalconRoot, HGetHalconRootPh and HGetEnv.

   The interesting paths only run when HALCONROOT is absent, so the harness clears
   it before starting. Both root getters share a one-shot fallback flag, so each is
   exercised in its own invocation by picking a case number on the command line. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "Halcon.h"
#include "hlib/HBaseGP.h"
#include "hlib/HInstance.h"

/* The two builds run from different directories and each finds its own
   halcon.dll, so comparing absolute paths would only report that difference.
   What must hold is that the answer is the directory the executable sits in --
   that is what the shipped rule produces for a dll that is not laid out as
   <root>/bin/<arch>/. */
static char const* exe_dir(void)
{
  static char dir[MAX_PATH];
  static int  ready = 0;

  if (!ready)
  {
    char* p;
    DWORD n = GetModuleFileNameA(NULL, dir, (DWORD)sizeof dir);

    if (n == 0) { strcpy(dir, "?"); }
    else if ((p = strrchr(dir, '\\')) != NULL) { *p = '\0'; }
    ready = 1;
  }
  return dir;
}

static void show(char const* tag, char* p)
{
  char want[MAX_PATH];

  strcpy(want, exe_dir());
  printf("%-18s %s  is_exe_dir=%d\n", tag, p ? p : "(null)",
         (p != NULL && _stricmp(p, want) == 0) ? 1 : 0);
}

int main(int argc, char** argv)
{
  Hproc_handle proc = NULL;
  int          which = (argc > 1) ? atoi(argv[1]) : 0;

  setvbuf(stdout, NULL, _IONBF, 0);
  printf("env HALCONROOT=%s\n", getenv("HALCONROOT") ? getenv("HALCONROOT") : "(unset)");

  if (which == 1)
  {
    show("Root", HGetHalconRoot());
  }
  else if (which == 2)
  {
    show("RootPh(null)", HGetHalconRootPh(NULL));
  }
  else
  {
    if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
    show("RootPh(proc)", HGetHalconRootPh(proc));
    show("env-after", getenv("HALCONROOT") ? getenv("HALCONROOT") : "(unset)");
    show("GetEnv", HGetEnv("HALCONROOT"));
    HDeleteHProc(proc, false, H_MSG_OK);
  }
  printf("end\n");
  return 0;
}