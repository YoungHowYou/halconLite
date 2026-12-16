/* errtext_probe.c -- HErrText and HErrorMessage over a spread of codes.

   Both read the two-language table the shipped image carries, so this compares
   real text, the fallback wording, and the extension-error path that takes its
   message out of the instance block and consumes it. */
#include <stdio.h>
#include <string.h>
#include "Halcon.h"
#include "hlib/HInstance.h"

static void both(char const* tag, Hproc_handle proc, Herror err)
{
  char a[1024];
  char b[1024];

  memset(a, 0, sizeof a);
  memset(b, 0, sizeof b);
  printf("%-14s text=%d/%-4s | msg=%d/%-4s\n", tag,
         HErrText(err, a), a,
         HErrorMessage(err, b), b);
}

int main(void)
{
  Hproc_handle proc = NULL;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  printf("proc ok\n");

  both("ok",         proc, 2);
  both("false",      proc, 3);
  both("fail",       proc, 5);
  both("cp1",        proc, 1201);
  both("regtype",    proc, 3514);      /* text contains a real newline */
  both("ocr-utf8",   proc, 8300);      /* German row, umlaut, never selected */
  both("unused",     proc, 1999);      /* gap: no row for this code */
  both("edge-9999",  proc, 9999);
  both("edge-10000", proc, 10000);     /* extension path, nothing stored */
  both("edge-12345", proc, 12345);

  /* The extension path consumes what it reports, so a second call must fall back
     to the "unknown extension error" wording. */
  {
    char a[1024];
    printf("set ext     rc=%d\n", HSetExtendedErrorInfo(proc, 2198, "stored text"));
    memset(a, 0, sizeof a);
    printf("ext-1       text=%d/%-4s\n", HErrText(20000, a), a);
    memset(a, 0, sizeof a);
    printf("ext-2       text=%d/%-4s\n", HErrText(20000, a), a);
  }

  HDeleteHProc(proc, false, H_MSG_OK);
  printf("end\n");
  return 0;
}