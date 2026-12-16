/* tuple_stress.c -- allocation/lifetime stress for the Htuple C layer.
 *
 * Exercises the paths that own memory (per-element typing, strings, copy on
 * write, resize, attach) in a loop and reports the working set before and
 * after. Build and run with:
 *
 *   cl /nologo /W4 /MT /I include tests\tuple_stress.c ^
 *      /link /LIBPATH:out\lib\Release halconc.lib psapi.lib
 *
 * A flat working set after 200k iterations means the layer neither leaks nor
 * double frees. Running the same exe against the shipped DLLs gives the
 * reference numbers.
 */

#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>

#include <windows.h>
#include <psapi.h>

#include "HalconC.h"

#define ITERATIONS 200000

static size_t working_set_kb(void)
{
  PROCESS_MEMORY_COUNTERS pmc;
  if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc))
    return pmc.WorkingSetSize / 1024;
  return 0;
}

int main(void)
{
  int    i;
  Htuple a;
  Htuple b;
  Htuple c;
  size_t before;
  char   s[16];

  /* warm up the allocator pools before taking the baseline */
  for (i = 0; i < 1000; i++)
  {
    create_tuple(&a, 4);
    destroy_tuple(a);
  }
  before = working_set_kb();

  for (i = 0; i < ITERATIONS; i++)
  {
    create_tuple(&a, 4);
    set_i(a, i, 0);
    set_d(a, i * 0.5, 1);
    sprintf(s, "s%d", i);
    set_s(a, s, 2);
    set_i(a, i, 3);

    copy_tuple(a, &b);
    set_s(b, "writer", 2); /* forces copy on write */
    resize_tuple(&b, 9);

    create_tuple_s(&c, "temp");
    attach_tuple(c, &b); /* moves c into b, releasing b's old array */

    destroy_tuple(b);
    destroy_tuple(a);
  }

  printf("tuple_stress: %zu KB -> %zu KB after %d iterations\n", before, working_set_kb(),
         ITERATIONS);
  return 0;
}