/* dicttostring_probe.c -- HDictToString degenerate inputs.

   A full round trip needs a dictionary, and the only way to build one from
   outside the dll is through the dict operators, which this probe deliberately
   avoids: the shipped body of HDictToString requires the runtime's own dict
   bookkeeping to be live and faults when handed a bare allocation.

   What is checked here is the contract that holds regardless: a null dictionary
   or a non-positive capacity writes nothing and reports zero, and neither faults.
   The rendered text itself is covered indirectly by the dict operators' own
   tests. */
#include <stdio.h>
#include <string.h>
#include "Halcon.h"

extern HLibExport INT4_8 HDictToString(void* dict, char* buf, INT4_8 cap,
                                       char const* fmt, void* extra);

int main(void)
{
  char   buf[64];
  INT4_8 n;

  setvbuf(stdout, NULL, _IONBF, 0);

  memset(buf, 'x', sizeof buf);
  n = HDictToString(NULL, buf, (INT4_8)sizeof buf, NULL, NULL);
  printf("null_rc=%d cleared=%d\n", (int)n, buf[0] == '\0' ? 1 : 0);

  memset(buf, 'x', sizeof buf);
  n = HDictToString(NULL, buf, 0, NULL, NULL);
  printf("zero_cap_rc=%d untouched=%d\n", (int)n, buf[0] == 'x' ? 1 : 0);

  n = HDictToString(NULL, NULL, 64, NULL, NULL);
  printf("null_buf_rc=%d\n", (int)n);

  return 0;
}
