/* hct_create_probe.c -- what HctCreateArray alone leaves behind.

   tests/hct_probe.c forces num = capacity before appending, so it can never
   observe the num that HctCreateArray itself writes. This probe calls create
   and reports the tuple verbatim, including whether elem points at the tuple
   itself, across element type, capacity and memory type. */
#include <stdio.h>
#include <string.h>
#include "Halcon.h"

typedef struct
{
  INT4_8 value; int32_t type; int32_t pad0;
  INT4_8 num; INT4_8 capacity; int32_t flags; int32_t pad2; void* elem;
} ProbeTuple;

extern Herror HctCreateArray(Hproc_handle proc, ProbeTuple* t, int elem_type,
                             INT4_8 capacity, int memtype);

static char const* type_name(int t)
{
  switch (t)
  {
    case 0:    return "mixed";
    case 1:    return "long";
    case 2:    return "double";
    case 4:    return "string";
    case 8:    return "mixed8";
    case 16:   return "handle";
    default:   return "?";
  }
}

int main(void)
{
  static int const    types[]  = { 1, 2, 4, 8, 16 };
  static INT4_8 const caps[]   = { 0, 1, 2, 3, 6, 10 };
  static int const    memtypes[] = { 1, 2, 4 };
  Hproc_handle proc = NULL;
  Herror       rc;
  int          ti, ci, mi;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) return 1;

  for (ti = 0; ti < 5; ti++)
  {
    for (ci = 0; ci < 6; ci++)
    {
      for (mi = 0; mi < 3; mi++)
      {
        ProbeTuple t;
        memset(&t, 0x5a, sizeof t);
        rc = HctCreateArray(proc, &t, types[ti], caps[ci], memtypes[mi]);
        printf("%-7s cap=%-2lld mem=%d  rc=%-3d type=%-2d num=%-2lld capa=%-2lld "
               "flags=%d elem_self=%d elem_null=%d\n",
               type_name(types[ti]), (long long)caps[ci], memtypes[mi], rc,
               t.type, (long long)t.num, (long long)t.capacity, t.flags,
               t.elem == (void*)&t ? 1 : 0, t.elem == NULL ? 1 : 0);
      }
    }
  }
  HDeleteHProc(proc, false, H_MSG_OK);
  return 0;
}
