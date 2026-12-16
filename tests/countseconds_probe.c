/* countseconds_probe.c -- HCountSeconds reports wall clock seconds.

   The absolute value differs between runs by design, so the check is structural:
   the reading must sit inside one day and a second reading must not go backwards
   within the same call pair. */
#include <stdio.h>
#include "Halcon.h"

extern HLibExport double HCountSeconds(void);

int main(void)
{
  double a, b;

  setvbuf(stdout, NULL, _IONBF, 0);

  a = HCountSeconds();
  b = HCountSeconds();

  printf("in_day=%d\n", (a >= 0.0 && a < 86400.0) ? 1 : 0);
  printf("non_decreasing=%d\n", (b >= a) ? 1 : 0);
  printf("fraction_valid=%d\n", (a - (double)(long)a) >= 0.0 ? 1 : 0);
  printf("delta_sane=%d\n", (b - a) < 5.0 ? 1 : 0);
  return 0;
}
