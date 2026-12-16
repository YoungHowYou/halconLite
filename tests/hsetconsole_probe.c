/* hsetconsole_probe.c -- HSetConsole(0) must silence the standard streams.

   The check is deliberately indirect: a line is printed before the call and another
   after it, and only the first is expected to reach the captured output. The second
   line matters because a stub that does nothing would let it through. */
#include <stdio.h>
#include "Halcon.h"

extern void HSetConsole(int flag);

int main(void)
{
  setvbuf(stdout, NULL, _IONBF, 0);

  printf("visible-before\n");
  fflush(stdout);

  HSetConsole(0);

  printf("must-not-appear\n");
  fflush(stdout);

  return 0;
}
