/* hct_copy_probe.c -- HctSetArrayFromCopy, HctFreeArrayElementsRange,
   HctCloneArray and HctCopyArray.

   These four move element bodies between tuples, so the probe reports what a
   caller can observe: the type/num/capacity/flags words, whether two tuples share
   an element block, and -- for strings -- that a copy owns a distinct allocation
   with the same contents. Addresses are never printed; only their equality. */
#include <stdio.h>
#include <string.h>
#include "Halcon.h"

typedef struct ProbeTuple
{
  INT4_8 value; int32_t type; int32_t pad0;
  INT4_8 num; INT4_8 capacity; int32_t flags; int32_t pad2; void* elem;
} ProbeTuple;

extern Herror HctCreateArray(Hproc_handle proc, ProbeTuple* t, int elem_type,
                             INT4_8 capacity, int memtype);
extern Herror HctAppendArray(Hproc_handle proc, ProbeTuple* t, int memtype,
                             void const* src, INT4_8 count, INT4_8 mode);
extern Herror HctSetArrayFromCopy(Hproc_handle proc, ProbeTuple* dst,
                                 int srcType, void const* srcElem,
                                 INT4_8 srcNum, int mode);
extern Herror HctFreeArrayElementsRange(Hproc_handle proc, ProbeTuple* t,
                                       INT4_8 first, INT4_8 last);
extern Herror HctCloneArray(Hproc_handle proc, ProbeTuple* dst, ProbeTuple* src,
                            int mode);
extern Herror HctCopyArray(Hproc_handle proc, ProbeTuple* dst, ProbeTuple* src,
                           int mode);
extern Herror HctFreeArray(Hproc_handle proc, ProbeTuple* t);

static void words(char const* tag, ProbeTuple const* t)
{
  printf("%-22s type=%-3d num=%-3lld cap=%-3lld flags=%d\n", tag, t->type,
         (long long)t->num, (long long)t->capacity, t->flags);
}

static INT4_8 refcount(ProbeTuple const* t)
{
  if (t->capacity <= 0 || t->elem == NULL)
    return -1;
  return *(INT4_8 const*)((char const*)t->elem - 0x10);
}

static void share(char const* tag, ProbeTuple const* a, ProbeTuple const* b)
{
  printf("%-22s same_elem=%d refA=%lld refB=%lld\n", tag,
         a->elem == b->elem ? 1 : 0, (long long)refcount(a),
         (long long)refcount(b));
}

int main(void)
{
  Hproc_handle proc = NULL;
  ProbeTuple   src, dst;
  static INT4_8 const longs[4] = { 11, 22, 33, 44 };

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  printf("proc ok\n");

  /* 1. copy four longs into a fresh tuple */
  memset(&src, 0, sizeof src);
  if (HctCreateArray(proc, &src, 1, 10, 2) != 2) { printf("create failed\n"); return 1; }
  if (HctSetArrayFromCopy(proc, &src, 1, longs, 4, 2) != 2) { printf("setcopy failed\n"); return 1; }
  words("after setcopy", &src);
  printf("  elems %lld %lld %lld %lld\n", (long long)((INT4_8*)src.elem)[0],
         (long long)((INT4_8*)src.elem)[1], (long long)((INT4_8*)src.elem)[2],
         (long long)((INT4_8*)src.elem)[3]);

  memset(&dst, 0, sizeof dst);
  dst.elem = &dst;
  if (HctCopyArray(proc, &dst, &src, 2) != 2) { printf("copy failed\n"); return 1; }
  words("after copy", &dst);
  share("  sharing", &src, &dst);
  printf("  value %lld %lld\n", (long long)((INT4_8*)dst.elem)[0],
         (long long)((INT4_8*)dst.elem)[1]);

  /* 2. self clone of a shared tuple must produce a private block */
  if (HctCloneArray(proc, &dst, &dst, 2) != 2) { printf("clone failed\n"); return 1; }
  words("after self clone", &dst);
  share("  sharing", &src, &dst);

  /* 3. strings: a copy owns a separate allocation with the same text */
  {
    static char const* texts[3] = { "alpha", "beta", "gamma" };
    ProbeTuple s2, d2;

    memset(&s2, 0, sizeof s2);
    s2.elem = &s2;
    if (HctSetArrayFromCopy(proc, &s2, 4, texts, 3, 2) != 2) { printf("str setcopy failed\n"); return 1; }
    words("strings", &s2);
    printf("  text %s %s %s\n", ((char**)s2.elem)[0], ((char**)s2.elem)[1],
           ((char**)s2.elem)[2]);

    memset(&d2, 0, sizeof d2);
    d2.elem = &d2;
    if (HctSetArrayFromCopy(proc, &d2, 4, s2.elem, 3, 2) != 2) { printf("str copy failed\n"); return 1; }
    printf("  distinct_ptr=%d same_text=%d\n",
           ((char**)s2.elem)[0] != ((char**)d2.elem)[0] ? 1 : 0,
           strcmp(((char**)s2.elem)[1], ((char**)d2.elem)[1]) == 0 ? 1 : 0);

    /* 4. freeing a range of strings leaves the rest alone. Only one pass: the
       release does not null the slots, so releasing the same range twice would
       free the same pointers again. */
    if (HctFreeArrayElementsRange(proc, &d2, 1, 2) != 2) { printf("freerange failed\n"); return 1; }
    printf("  freed 1..2, elem0 still=%s\n", ((char**)d2.elem)[0]);

    /* the whole tuple is dropped here by the process exit, which is what the
       shipped runtime does for tuples a caller abandons */
    d2.num = 1;
  }

  /* 5. a shared destination copied over must drop one reference, not free */
  {
    ProbeTuple a, b;

    memset(&a, 0, sizeof a);
    if (HctCreateArray(proc, &a, 1, 10, 2) != 2) { printf("a create failed\n"); return 1; }
    if (HctSetArrayFromCopy(proc, &a, 1, longs, 4, 2) != 2) { printf("a set failed\n"); return 1; }
    memset(&b, 0, sizeof b);
    b.elem = &b;
    if (HctCopyArray(proc, &b, &a, 2) != 2) { printf("b copy failed\n"); return 1; }
    share("shared a/b", &a, &b);

    memset(&dst, 0, sizeof dst);
    if (HctCreateArray(proc, &dst, 1, 10, 2) != 2) { printf("dst create failed\n"); return 1; }
    if (HctSetArrayFromCopy(proc, &dst, 1, longs, 2, 2) != 2) { printf("dst set failed\n"); return 1; }
    words("dst before", &dst);
    if (HctCopyArray(proc, &dst, &a, 2) != 2) { printf("dst copy failed\n"); return 1; }
    words("dst after", &dst);
    share("  sharing", &a, &dst);
    printf("  a_ref_after=%lld\n", (long long)refcount(&a));
  }

  /* 6. a temporary source array must be deep-copied before it is released. */
  {
    static char const* texts[3] = { "one", "two", "three" };
    ProbeTuple temp, global;

    memset(&temp, 0, sizeof temp);
    if (HctCreateArray(proc, &temp, 4, 3, 1) != 2) { printf("temp create failed\n"); return 1; }
    if (HctSetArrayFromCopy(proc, &temp, 4, texts, 3, 1) != 2) { printf("temp set failed\n"); return 1; }
    memset(&global, 0, sizeof global);
    global.elem = &global;
    if (HctCopyArray(proc, &global, &temp, 4) != 2) { printf("global copy failed\n"); return 1; }
    printf("  temp copy distinct=%d flags=%d\n", global.elem != temp.elem,
           global.flags);
    if (HctFreeArray(proc, &temp) != 2) { printf("temp free failed\n"); return 1; }
    printf("  after source free: %s %s %s\n",
           ((char**)global.elem)[0], ((char**)global.elem)[1],
           ((char**)global.elem)[2]);
    if (HctFreeArray(proc, &global) != 2) { printf("global free failed\n"); return 1; }
  }

  HDeleteHProc(proc, false, H_MSG_OK);
  printf("end\n");
  return 0;
}