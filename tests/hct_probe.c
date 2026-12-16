/* hct_probe.c -- behavioural baseline for HctAppendArray on the shipping build.
   Records num/capacity/flags and the written element for the cross product of
   create memory type, the sixth-argument mode, and destination element type. */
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
extern Herror HctAppendArray(Hproc_handle proc, ProbeTuple* t, int memtype,
                             void const* src, INT4_8 count, INT4_8 mode);

static char const* type_name(int t)
{
  switch (t)
  {
    case 1:    return "long";
    case 2:    return "double";
    case 4:    return "string";
    case 8:    return "mixed";
    case 16:   return "handle";
    default:   return "?";
  }
}

int main(void)
{
  static int const  types[]    = { 1, 2, 4, 8, 16 };
  static int const  memtypes[] = { 1, 2 };
  static INT4_8 const modes[]  = { 0, 1, 2 };
  Hproc_handle proc = NULL;
  INT4_8       src[2];
  Herror       rc;
  int          ti, mi, ki;

  setvbuf(stdout, NULL, _IONBF, 0);
  src[0] = 11; src[1] = 22;
  printf("trace: created proc\n");
  if (HCreateHProc(-1, &proc) != H_MSG_OK) return 1;
  printf("trace: proc=%p\n", (void*)proc);

  for (ti = 0; ti < 5; ti++)
  {
    for (mi = 0; mi < 2; mi++)
    {
      for (ki = 0; ki < 3; ki++)
      {
        ProbeTuple t;
        memset(&t, 0, sizeof t);
        rc = HctCreateArray(proc, &t, types[ti], 10, memtypes[mi]);
        if (rc != H_MSG_OK)
        {
          printf("%-7s mem=%d mode=%lld  create rc=%d\n",
                 type_name(types[ti]), memtypes[mi], (long long)modes[ki], rc);
          continue;
        }
        t.num = t.capacity;
        fflush(stdout);
        rc = HctAppendArray(proc, &t, memtypes[mi], src, 1, modes[ki]);
        printf("%-7s mem=%d mode=%lld  rc=%-5d num=%-3lld cap=%-3lld flags=%d\n",
               type_name(types[ti]), memtypes[mi], (long long)modes[ki], rc,
               (long long)t.num, (long long)t.capacity, t.flags);
        fflush(stdout);
      }
    }
  }
  HDeleteHProc(proc, false, H_MSG_OK);
  return 0;
}