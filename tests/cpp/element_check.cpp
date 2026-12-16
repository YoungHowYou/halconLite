// HTupleElement / operator[] acceptance test.
//
// Before this layer existed, `t[0].L()` dereferenced a null HTupleElement and
// crashed. Now it must read real values and `t[i] = v` must write back into the
// parent tuple, matching what the shipped engine does for the same operations.
#include "halconcpp/HalconCpp.h"

#include <cstdio>

using namespace HalconCpp;

static int fails = 0;

static void expect(const char* what, double got, double want)
{
  if (got != want)
  {
    printf("FAIL %s: got %g want %g\n", what, got, want);
    fails++;
  }
}

int main()
{
  HTuple t(7);
  expect("HTuple(Hlong).L", (double)t[0].L(), 7);

  HTuple d(2.5);
  expect("HTuple(double).D", t[0].L() == 7 ? d[0].D() : -1, 2.5);

  HTuple s("hello");
  expect("HTuple(string) length", (double)s.Length(), 1);
  expect("HTuple(string).C[0]", (double)(s[0].C()[0] == 'h'), 1);

  /* grow by writing past the end: same padding rule as assign_at */
  HTuple list(HTuple(10));
  list[1] = HTupleElement(20);
  list[2] = HTupleElement(30);
  expect("list length", (double)list.Length(), 3);
  expect("list[1]", (double)list[1].L(), 20);
  expect("list[2]", (double)list[2].L(), 30);

  /* write back through the element view */
  list[1] = HTupleElement(99);
  expect("write list[1]", (double)list[1].L(), 99);

  /* type of an element */
  expect("type of long", (double)(list[0].Type() == eElementTypeLong), 1);
  expect("type of string", (double)(s[0].Type() == eElementTypeString), 1);

  /* bounds */
  expect("IndexInBounds ok", (double)list[1].IndexInBounds(), 1);
  expect("ParentLength", (double)list[1].ParentLength(), 3);

  if (fails != 0)
  {
    printf("FAILED: %d check(s)\n", fails);
    return 1;
  }
  printf("ok: HTupleElement reads and writes correctly\n");
  return 0;
}