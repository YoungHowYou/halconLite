/* cli_license_probe.c -- compares CLIIsLicenseError over 1900..2500 with the
   shipping build so the two range windows are verified, not assumed. */
#include <stdio.h>
#include "Halcon.h"
#include "hlib/HInstance.h"


int main(void)
{
  int e;

  setvbuf(stdout, NULL, _IONBF, 0);
  for (e = 1900; e <= 2500; e++)
    printf("%d %d\n", e, CLIIsLicenseError(e) ? 1 : 0);
  return 0;
}