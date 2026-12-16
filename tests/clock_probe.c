/* clock_probe.c -- HElapsedSeconds has no meaningful absolute value, so the
   probe reports properties that must hold on any correct implementation: the
   reading is finite and positive, two readings bracket a known sleep, and the
   units really are seconds rather than milliseconds or ticks. */
#include <stdio.h>
#include <math.h>
#include "Halcon.h"
#include "hlib/HInstance.h"

int main(void)
{
  double a, b, c;

  setvbuf(stdout, NULL, _IONBF, 0);

  a = HElapsedSeconds();
  printf("finite=%d positive=%d\n", isfinite(a) ? 1 : 0, a > 0.0 ? 1 : 0);

  Sleep(250);
  b = HElapsedSeconds();
  /* 250 ms of sleep must land between 0.15 s and 1.0 s if the unit is seconds. */
  printf("advanced=%d in_seconds=%d\n", b > a ? 1 : 0,
         (b - a > 0.15 && b - a < 1.0) ? 1 : 0);

  c = HElapsedSeconds();
  printf("monotonic=%d\n", c >= b ? 1 : 0);
  return 0;
}