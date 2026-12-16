/* language_probe.c -- HSetLanguage and what it changes.

   The tag is observable through HGVGet_Language directly and through HErrText,
   which picks its table row by comparing the tag against en_US and de_DE. So the
   probe reports both: the stored string, and one English-only code whose German
   row differs from its English row. */
#include <stdio.h>
#include <string.h>
#include "Halcon.h"
#include "hlib/HInstance.h"

static void show(char const* what)
{
  char text[1024];

  memset(text, 0, sizeof text);
  HErrText(1201, text);
  printf("%-10s tag=%-12s text=%s\n", what,
         HGVGet_Language() ? HGVGet_Language() : "(null)", text);
}

int main(void)
{
  Hproc_handle proc = NULL;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  printf("proc ok\n");

  show("default");

  HSetLanguage("english");
  show("english");

  HSetLanguage("german");
  show("german");

  HSetLanguage("english");
  show("english2");

  HSetLanguage("fr_FR");
  show("verbatim");

  HSetLanguage("");
  show("empty");

  HDeleteHProc(proc, false, H_MSG_OK);
  printf("end\n");
  return 0;
}