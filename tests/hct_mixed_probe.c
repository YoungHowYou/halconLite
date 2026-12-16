/* hct_mixed_probe.c -- HctConvert2Mixed.

   Converts a plainly typed array into the 0x10 byte per element mixed form and
   reports only what a caller can observe: the header words, whether the element
   count survived, and each element's value together with its own type tag. */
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
extern Herror HctAppendArray(Hproc_handle proc, ProbeTuple* t, int memtype,
                             void const* src, INT4_8 count, INT4_8 mode);
extern Herror HctSetArrayFromCopy(Hproc_handle proc, ProbeTuple* dst,
                                 int srcType, void const* srcElem,
                                 INT4_8 srcNum, int mode);
extern Herror HctConvert2Mixed(Hproc_handle proc, ProbeTuple* t, int mode);

static void words(char const* tag, ProbeTuple const* t)
{
  printf("%-20s type=%-3d num=%-3lld cap=%-3lld flags=%d\n", tag, t->type,
         (long long)t->num, (long long)t->capacity, t->flags);
}

static void dump_mixed(char const* tag, ProbeTuple const* t)
{
  ProbeMixed const* m = (ProbeMixed const*)t->elem;
  INT4_8 i;

  printf("%-20s", tag);
  for (i = 0; i < t->num; i++)
    printf(" [%lld|%d]", (long long)m[i].value, m[i].type);
  printf("\n");
}

int main(void)
{
  Hproc_handle proc = NULL;
  static INT4_8 const longs[4] = { 11, 22, 33, 44 };
  ProbeTuple   t;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  printf("proc ok\n");

  /* 1. four longs become mixed, each element keeping its own type tag */
  memset(&t, 0, sizeof t);
  if (HctCreateArray(proc, &t, 1, 10, 2) != 2) { printf("create failed\n"); return 1; }
  if (HctSetArrayFromCopy(proc, &t, 1, longs, 4, 2) != 2) { printf("set failed\n"); return 1; }
  words("plain", &t);
  if (HctConvert2Mixed(proc, &t, 2) != 2) { printf("convert failed\n"); return 1; }
  words("mixed", &t);
  dump_mixed("  elements", &t);

  /* 2. converting again is a no-op */
  if (HctConvert2Mixed(proc, &t, 2) != 2) { printf("reconvert failed\n"); return 1; }
  words("mixed again", &t);

  /* 3. a fresh tuple built from scratch with temp memory keeps flags 1 */
  {
    ProbeTuple s;

    memset(&s, 0, sizeof s);
    if (HctCreateArray(proc, &s, 1, 10, 2) != 2) { printf("s create failed\n"); return 1; }
    if (HctSetArrayFromCopy(proc, &s, 1, longs, 2, 2) != 2) { printf("s set failed\n"); return 1; }
    words("temp plain", &s);
    if (HctConvert2Mixed(proc, &s, 1) != 2) { printf("temp convert failed\n"); return 1; }
    words("temp mixed", &s);
    dump_mixed("  elements", &s);
    s.num = 0;
  }

  /* 4. a scalar and an empty array are left untouched */
  {
    ProbeTuple sc, em;

    memset(&sc, 0, sizeof sc);
    sc.value = 7;
    sc.type = 1;
    sc.num = 1;
    sc.elem = &sc;
    if (HctConvert2Mixed(proc, &sc, 2) != 2) { printf("scalar failed\n"); return 1; }
    words("scalar", &sc);

    memset(&em, 0, sizeof em);
    if (HctCreateArray(proc, &em, 1, 10, 2) != 2) { printf("em create failed\n"); return 1; }
    words("empty", &em);
    if (HctConvert2Mixed(proc, &em, 2) != 2) { printf("empty convert failed\n"); return 1; }
    words("empty converted", &em);
  }

  /* 5. strings keep their text and gain the string tag */
  {
    static char const* texts[3] = { "alpha", "beta", "gamma" };
    ProbeTuple st;
    ProbeMixed const* m;

    memset(&st, 0, sizeof st);
    st.elem = &st;
    if (HctSetArrayFromCopy(proc, &st, 4, texts, 3, 2) != 2) { printf("str set failed\n"); return 1; }
    words("strings", &st);
    if (HctConvert2Mixed(proc, &st, 2) != 2) { printf("str convert failed\n"); return 1; }
    words("strings mixed", &st);
    m = (ProbeMixed const*)st.elem;
    printf("  text %s %s %s types %d %d %d\n", (char*)m[0].value, (char*)m[1].value,
           (char*)m[2].value, m[0].type, m[1].type, m[2].type);
  }

  HDeleteHProc(proc, false, H_MSG_OK);
  printf("end\n");
  return 0;
}
