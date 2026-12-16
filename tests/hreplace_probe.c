/* hreplace_probe.c -- HReplaceElements.

   The official call site is hdevenginecpp.dll RVA 0x2b6400:

       sub  rsp, 0x28
       mov  rax, rcx
       mov  r9,  rdx
       xor  ecx, ecx            ; proc = NULL
       mov  rdx, r8
       mov  r8,  rax
       call HReplaceElements

   so the shape is HReplaceElements(null, &target, indices, values).  Every
   argument array below is static on purpose: HctSetArrayFromCopy is called with
   mode 2, which references the caller memory instead of copying it, so a
   compound literal on the stack would dangle. */
#include <stdio.h>
#include <string.h>
#include "Halcon.h"

typedef struct ProbeTuple
{
  INT4_8 value; int32_t type; int32_t pad0;
  INT4_8 num; INT4_8 capacity; int32_t flags; int32_t pad2; void* elem;
} ProbeTuple;

typedef struct ProbeMixed
{
  INT4_8 value; int32_t type; int32_t pad;
} ProbeMixed;

extern Herror HctCreateArray(Hproc_handle proc, ProbeTuple* t, int elem_type,
                             INT4_8 capacity, int memtype);
extern Herror HctSetArrayFromCopy(Hproc_handle proc, ProbeTuple* dst,
                                 int srcType, void const* srcElem,
                                 INT4_8 srcNum, int mode);
extern Herror HctCopyArray(Hproc_handle proc, ProbeTuple* dst, ProbeTuple* src,
                           int mode);
extern Herror HctMakeArrayExclusive(Hproc_handle proc, ProbeTuple* t, int mode);
extern Herror HReplaceElements(Hproc_handle proc, ProbeTuple** target,
                               ProbeTuple const* indices,
                               ProbeTuple const* values);

static INT4_8 const I_0[]   = { 0 };
static INT4_8 const I_1[]   = { 1 };
static INT4_8 const I_02[]  = { 0, 2 };
static INT4_8 const I_5[]   = { 5 };
static INT4_8 const I_M1[]  = { -1 };
static INT4_8 const V_7[]   = { 7 };
static INT4_8 const V_99[]  = { 99 };
static INT4_8 const V_42[]  = { 42 };
static INT4_8 const V_123[] = { 1, 2, 3 };
static INT4_8 const V_9_11[] = { 9, 11 };
static INT4_8 const BASE3[] = { 10, 20, 30 };
static double const D_15[]  = { 1.5 };
static double const D_25[]  = { 2.5 };
static char const* const S_xy[] = { "xy" };
static char const* const S_ab3[] = { "a", "b", "c" };

static void dump(char const* tag, ProbeTuple const* t)
{
  INT4_8 i, n;

  printf("%-22s type=%-3d num=%-3lld cap=%-3lld flags=%d |", tag, t->type,
         (long long)t->num, (long long)t->capacity, t->flags);
  n = t->num;
  if (n > 12) { printf(" (num>12)"); n = 12; }
  if (n > 0 && t->elem)
  {
    if (t->type == 4)
    {
      char const* const* s = (char const* const*)t->elem;
      for (i = 0; i < n; i++) printf(" %s", s[i] ? s[i] : "(undef)");
    }
    else if (t->type == 8)
    {
      ProbeMixed const* m = (ProbeMixed const*)t->elem;
      for (i = 0; i < n; i++) printf(" [%lld|%d]", (long long)m[i].value, m[i].type);
    }
    else if (t->type == 2)
    {
      double const* d = (double const*)t->elem;
      for (i = 0; i < n; i++) printf(" %g", d[i]);
    }
    else
    {
      INT4_8 const* l = (INT4_8 const*)t->elem;
      for (i = 0; i < n; i++) printf(" %lld", (long long)l[i]);
    }
  }
  printf("\n");
}

static void load(Hproc_handle proc, ProbeTuple* t, int type, void const* e, INT4_8 n)
{
  memset(t, 0, sizeof *t);
  t->elem = t;
  if (HctSetArrayFromCopy(proc, t, type, e, n, 2) != 2) printf("load failed\n");
}

static void fresh(Hproc_handle proc, ProbeTuple* t)
{
  memset(t, 0, sizeof *t);
  t->elem = t;
  if (HctCreateArray(proc, t, 1, 10, 2) != 2) printf("create failed\n");
  if (HctSetArrayFromCopy(proc, t, 1, BASE3, 3, 2) != 2) printf("set failed\n");
}

int main(void)
{
  Hproc_handle proc = NULL;
  ProbeTuple t, idx, val;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  printf("proc ok\n");

  /* 1. a null target is created on demand; one index keeps it a scalar */
  {
    ProbeTuple* nt = NULL;

    load(proc, &idx, 1, I_0, 1);
    load(proc, &val, 1, V_7, 1);
    printf("null idx0 rc=%d\n", (int)HReplaceElements(NULL, &nt, &idx, &val));
    printf("  set=%d\n", nt ? 1 : 0);
    if (nt) dump("  new", nt);
  }

  /* 2. a null target with a far index sizes the result to index+1 */
  {
    ProbeTuple* nt = NULL;

    load(proc, &idx, 1, I_5, 1);
    load(proc, &val, 1, V_42, 1);
    printf("null idx5 rc=%d\n", (int)HReplaceElements(NULL, &nt, &idx, &val));
    printf("  set=%d\n", nt ? 1 : 0);
    if (nt) dump("  new", nt);
  }

  /* 3. in place, single slot */
  fresh(proc, &t);
  dump("3 before", &t);
  {
    ProbeTuple* tp = &t;

    load(proc, &idx, 1, I_1, 1);
    load(proc, &val, 1, V_99, 1);
    printf("3 rc=%d same=%d\n", (int)HReplaceElements(NULL, &tp, &idx, &val),
           tp == &t ? 1 : 0);
  }
  dump("3 after", &t);

  /* 4. a one element value is broadcast over several indices */
  {
    ProbeTuple* tp = &t;

    load(proc, &idx, 1, I_02, 2);
    load(proc, &val, 1, V_7, 1);
    printf("4 rc=%d\n", (int)HReplaceElements(NULL, &tp, &idx, &val));
  }
  dump("4 after", &t);

  /* 5. several values replace several indices one by one */
  {
    ProbeTuple* tp = &t;

    load(proc, &idx, 1, I_02, 2);
    load(proc, &val, 1, V_9_11, 2);
    printf("5 rc=%d\n", (int)HReplaceElements(NULL, &tp, &idx, &val));
  }
  dump("5 after", &t);

  /* 6. an index past the end grows the tuple and leaves holes */
  {
    ProbeTuple* tp = &t;

    load(proc, &idx, 1, I_5, 1);
    load(proc, &val, 1, V_42, 1);
    printf("6 rc=%d\n", (int)HReplaceElements(NULL, &tp, &idx, &val));
  }
  dump("6 after", &t);

  /* 7. count mismatch is rejected and changes nothing */
  {
    ProbeTuple* tp = &t;

    load(proc, &idx, 1, I_02, 2);
    load(proc, &val, 1, V_123, 3);
    printf("7 rc=%d (want 1402)\n", (int)HReplaceElements(NULL, &tp, &idx, &val));
  }
  dump("7 after", &t);

  /* 8. a negative index is rejected */
  {
    ProbeTuple* tp = &t;

    load(proc, &idx, 1, I_M1, 1);
    load(proc, &val, 1, V_7, 1);
    printf("8 rc=%d (want 1302)\n", (int)HReplaceElements(NULL, &tp, &idx, &val));
  }
  dump("8 after", &t);

  /* 9. no indices is a no-op */
  {
    ProbeTuple* tp = &t;

    load(proc, &idx, 1, I_0, 0);
    load(proc, &val, 1, V_7, 0);
    printf("9 rc=%d\n", (int)HReplaceElements(NULL, &tp, &idx, &val));
  }
  dump("9 after", &t);

  /* 10. doubles into a long tuple */
  fresh(proc, &t);
  {
    ProbeTuple* tp = &t;

    load(proc, &idx, 1, I_1, 1);
    load(proc, &val, 2, D_15, 1);
    printf("10 rc=%d\n", (int)HReplaceElements(NULL, &tp, &idx, &val));
  }
  dump("10 after", &t);

  /* 11. longs into a double tuple */
  memset(&t, 0, sizeof t);
  t.elem = &t;
  HctSetArrayFromCopy(proc, &t, 2, D_25, 1, 2);
  {
    ProbeTuple* tp = &t;

    load(proc, &idx, 1, I_0, 1);
    load(proc, &val, 1, V_7, 1);
    printf("11 rc=%d\n", (int)HReplaceElements(NULL, &tp, &idx, &val));
  }
  dump("11 after", &t);

  /* 12. strings */
  memset(&t, 0, sizeof t);
  t.elem = &t;
  HctSetArrayFromCopy(proc, &t, 4, S_ab3, 3, 2);
  dump("12 before", &t);
  {
    ProbeTuple* tp = &t;

    load(proc, &idx, 1, I_1, 1);
    load(proc, &val, 4, S_xy, 1);
    printf("12 rc=%d\n", (int)HReplaceElements(NULL, &tp, &idx, &val));
  }
  dump("12 after", &t);

  /* 13. a shared element block is made private before the edit */
  {
    ProbeTuple a, b;

    fresh(proc, &a);
    memset(&b, 0, sizeof b);
    b.elem = &b;
    if (HctCopyArray(proc, &b, &a, 2) != 2) printf("copy failed\n");
    printf("13 shared=%d aflags=%d bflags=%d\n", a.elem == b.elem ? 1 : 0,
           a.flags, b.flags);
    load(proc, &idx, 1, I_0, 1);
    load(proc, &val, 1, V_99, 1);
    {
      ProbeTuple* bp = &b;

      printf("13 rc=%d\n", (int)HReplaceElements(NULL, &bp, &idx, &val));
    }
    printf("13 shared=%d\n", a.elem == b.elem ? 1 : 0);
    dump("13 a", &a);
    dump("13 b", &b);
  }

  /* 14. the same shared pair, but made private first */
  {
    ProbeTuple a, b;

    fresh(proc, &a);
    memset(&b, 0, sizeof b);
    b.elem = &b;
    HctCopyArray(proc, &b, &a, 2);
    printf("14 exclusive rc=%d\n", (int)HctMakeArrayExclusive(proc, &b, 2));
    printf("14 shared=%d bref=%lld\n", a.elem == b.elem ? 1 : 0,
           (long long)*(INT4_8*)((char*)b.elem - 0x10));
    load(proc, &idx, 1, I_0, 1);
    load(proc, &val, 1, V_99, 1);
    {
      ProbeTuple* bp = &b;

      printf("14 rc=%d\n", (int)HReplaceElements(NULL, &bp, &idx, &val));
    }
    dump("14 a", &a);
    dump("14 b", &b);
  }

  HDeleteHProc(proc, false, H_MSG_OK);
  printf("end\n");
  return 0;
}
