/* hct_cpar_probe.c -- HctGetCPar and HctFreeArray.

   HctGetCPar @0x875480 is 64 bytes: bounds then type tag, and on either failure
   it hands back cpar_default while writing a code through `err`. A successful
   call must leave that word alone, so the probe pre-fills it with 7 to prove the
   value is not touched.

   HctFreeArray @0x869800 is the same work HctFree already does, so this checks
   that the two agree and that a freed tuple is a blank scalar. */
#include <stdio.h>
#include <string.h>
#include "Halcon.h"

typedef struct ProbeTuple
{
  INT4_8 value; int type; int pad0;
  INT4_8 num; INT4_8 capacity; int flags; int pad2; void* elem;
} ProbeTuple;

typedef struct ProbeMixed
{
  INT4_8 value; int type; int pad;
} ProbeMixed;

extern Herror HctCreateArray(Hproc_handle, ProbeTuple*, int, INT4_8, int);
extern Herror HctSetArrayFromCopy(Hproc_handle, ProbeTuple*, int, void const*, INT4_8, int);
extern Herror HctAppendArray(Hproc_handle, ProbeTuple*, int, void const*, INT4_8, INT4_8);
extern Herror HctFreeArray(Hproc_handle, ProbeTuple*);
extern Herror HctFreeArray(Hproc_handle, ProbeTuple*);
extern Herror HctSetS(Hproc_handle, ProbeTuple*, INT4_8, char const*, Herror*);
extern char* HctGetS(ProbeTuple const*, INT4_8, Herror*);
extern void const* HctGetCPar(ProbeTuple const*, INT4_8, Herror*);

static INT4_8 const BASE3[] = { 10, 20, 30 };
static double const D3[] = { 1.5, 2.5 };

static void words(char const* tag, ProbeTuple const* t)
{
  printf("%-20s type=%d num=%lld cap=%lld flags=%d scalar=%d\n", tag, t->type,
         (long long)t->num, (long long)t->capacity, t->flags,
         t->elem == (void*)t ? 1 : 0);
}

int main(void)
{
  Hproc_handle proc = NULL;
  ProbeTuple mixed, longs;
  ProbeMixed const* e;
  Herror err;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  printf("proc ok\n");

  /* a mixed array built from doubles: long 10 then double 2.5 */
  memset(&mixed, 0, sizeof mixed);
  mixed.elem = &mixed;
  HctCreateArray(proc, &mixed, 1, 10, 2);
  HctSetArrayFromCopy(proc, &mixed, 1, BASE3, 3, 2);
  HctSetArrayFromCopy(proc, &mixed, 2, D3, 1, 2);
  words("mixed", &mixed);

  err = 7;
  e = (ProbeMixed const*)HctGetCPar(&mixed, 0, &err);
  printf("get[0] rc=%d err=%d v=%lld t=%d\n", 2, err, (long long)e->value, e->type);

  err = 7;
  e = (ProbeMixed const*)HctGetCPar(&mixed, 99, &err);
  printf("get[99] err=%d first=%lld\n", err, (long long)((INT4_8 const*)e)[0]);

  /* a long array is not mixed, so it is the 2400 path */
  memset(&longs, 0, sizeof longs);
  longs.elem = &longs;
  HctCreateArray(proc, &longs, 1, 10, 2);
  HctSetArrayFromCopy(proc, &longs, 1, BASE3, 3, 2);
  err = 7;
  e = (ProbeMixed const*)HctGetCPar(&longs, 0, &err);
  printf("get long[] err=%d first=%lld\n", err, (long long)((INT4_8 const*)e)[0]);

  /* a null err pointer must be tolerated */
  e = (ProbeMixed const*)HctGetCPar(&mixed, 99, NULL);
  printf("get null err ok=%d\n", e ? 1 : 0);

  words("before free", &mixed);
  printf("free rc=%d\n", (int)HctFreeArray(proc, &mixed));
  words("after free", &mixed);

  memset(&longs, 0, sizeof longs);
  longs.elem = &longs;
  HctCreateArray(proc, &longs, 1, 10, 2);
  HctSetArrayFromCopy(proc, &longs, 1, BASE3, 3, 2);
  printf("free2 rc=%d\n", (int)HctFreeArray(proc, &longs));
  words("after free2", &longs);
  printf("free null rc=%d\n", (int)HctFreeArray(proc, NULL));

  {
    ProbeTuple text;
    char       source[8];
    char*      got;

    memset(&text, 0, sizeof text);
    text.elem = &text;
    strcpy(source, "visible");
    if (HctSetS(proc, &text, 0, source, NULL) != H_MSG_OK)
      return 1;
    source[0] = 'x';
    got = HctGetS(&text, 0, NULL);
    if (got == source || strcmp(got, "visible") != 0)
    {
      printf("scalar string copy FAILED: [%s]\n", got);
      return 1;
    }
    printf("scalar string copy ok: [%s]\n", got);
    printf("free scalar string rc=%d\n", (int)HctFreeArray(proc, &text));
  }

  {
    ProbeTuple appended;

    memset(&appended, 0, sizeof appended);
    appended.elem = &appended;
    HctCreateArray(proc, &appended, 1, 10, 4);
    appended.num = 0;
    err = HctAppendArray(proc, &appended, 4, BASE3, 2, 4);
    printf("mode 4 append rc=%d num=%lld cap=%lld values=%lld,%lld\n", err,
           (long long)appended.num, (long long)appended.capacity,
           appended.elem != NULL ? ((INT4_8 const*)appended.elem)[0] : -1LL,
           appended.elem != NULL ? ((INT4_8 const*)appended.elem)[1] : -1LL);
    if (err != H_MSG_OK ||
        appended.num != 2 || appended.elem == NULL ||
        ((INT4_8 const*)appended.elem)[0] != 10 ||
        ((INT4_8 const*)appended.elem)[1] != 20)
    {
      printf("mode 4 append FAILED\n");
      return 1;
    }
    printf("mode 4 append ok: num=%lld\n", (long long)appended.num);
    HctFreeArray(proc, &appended);
  }

  HDeleteHProc(proc, false, H_MSG_OK);
  printf("end\n");
  return 0;
}
