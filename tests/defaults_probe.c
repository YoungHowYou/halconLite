/* defaults_probe.c -- the exported data symbols the language interfaces link to.

   s_default is a pointer to an empty string, h_default is NULL, get_s_default
   returns the same pointer s_default holds, and HTraceMemory starts at zero. The
   report is intentionally value-based: addresses are only compared for equality. */
#include <stdio.h>
#include <string.h>
#include "Halcon.h"

extern HLibExport char  HTraceMemory;
extern HLibExport char* s_default;
extern HLibExport void* h_default;
extern HLibExport char* get_s_default(void);

int main(void)
{
  setvbuf(stdout, NULL, _IONBF, 0);

  printf("HTraceMemory=%d\n", (int)HTraceMemory);
  printf("s_default_null=%d\n", s_default == NULL ? 1 : 0);
  if (s_default != NULL)
    printf("s_default_len=%d\n", (int)strlen(s_default));
  printf("h_default_null=%d\n", h_default == NULL ? 1 : 0);
  printf("get_equals_s=%d\n", get_s_default() == s_default ? 1 : 0);
  printf("get_len=%d\n", get_s_default() == NULL ? -1 : (int)strlen(get_s_default()));
  return 0;
}
