#define _CRT_SECURE_NO_WARNINGS

/* objops.c -- count_obj / gen_empty_obj / concat_obj / copy_obj / clear_obj
 *
 * The expectations come from the shipped runtime twice over: the operator
 * bodies were decompiled out of halcon.dll (CCountObj @0x2e70b80,
 * CConcatObj @0x2e723c0, CCopyObj @0x2e71b40, CEmptyObject @0x17e3c0 which is
 * literally `mov eax,2; ret`) and the resulting contract was measured against
 * the shipped halconc.dll:
 *
 *   gen_empty_obj(E)        -> 2, count_obj(E) == 0
 *   gen_rectangle1(R)       -> count_obj(R) == 1
 *   concat_obj(R,R,T)       -> count_obj(T) == 2
 *   concat_obj(E,R,One)     -> count_obj(One) == 1
 *   concat_obj(E,E,Z)       -> count_obj(Z) == 0
 *   copy_obj(T,C,1,2)       -> Index is 1-based, count_obj(C) == 2
 *   copy_obj(T,C,0,1)       -> 1302 (Index 0 is not a valid position)
 *   clear_obj(T)            -> count_obj(T) == 4051 "already deleted"
 *
 * The region behind every component is checked as well, so a bug that only
 * counts correctly but loses the payload cannot pass.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "HalconC.h"
#include "hlib/DBNew.h"

static int failures = 0;

#define CHECK(cond)                                                           \
  do                                                                          \
  {                                                                           \
    if (!(cond))                                                              \
    {                                                                         \
      printf("FAIL line %d: %s\n", __LINE__, #cond);                          \
      failures++;                                                             \
    }                                                                         \
  } while (0)

static void mk_l(Htuple* t, Hlong v)
{
  F_create_tuple_i(t, v);
}

/* number of runs of the region behind one object, -1 when unreadable */
static long runs_of(Hobject obj)
{
  Hkey      region_id = NULL;
  Hkey*     images    = NULL;
  int       num       = 0;
  DBRegion* node;

  if (DBFetchObject(NULL, obj, &region_id, &images, &num) != H_MSG_OK)
    return -1;
  if (region_id == NULL)
    return -1;
  node = (DBRegion*)region_id;
  return node->region != NULL ? (long)node->region->num : -1;
}

/* region height of one object, taken from the run count of a solid rectangle */
static Hobject component(Hobject handle, Hlong index0)
{
  Hkey*  ids = NULL;
  INT4_8 num = 0;

  if (handle == NULL || index0 < 0)
    return NULL;
  if (*(uint32_t const*)handle == (uint32_t)DB_MAGIC_OBJECT)
    return index0 == 0 ? handle : NULL;
  if (*(uint32_t const*)handle != (uint32_t)DB_MAGIC_OBJECT_TUPLE)
    return NULL;
  if (DBFetchTuple(NULL, handle, &ids, &num) != H_MSG_OK)
    return NULL;
  return (index0 < num) ? (Hobject)ids[index0] : NULL;
}

int main(void)
{
  Hobject R = NULL, R2 = NULL, E = NULL, T = NULL, C = NULL;
  Htuple  index = HTUPLE_INITIALIZER;
  Htuple  numobj = HTUPLE_INITIALIZER;

  setvbuf(stdout, NULL, _IONBF, 0);

  /* --- gen_empty_obj gives a live handle with count 0 ------------------- */
  CHECK(T_gen_empty_obj(&E) == H_MSG_OK);
  CHECK(E != NULL);
  {
    Htuple n = HTUPLE_INITIALIZER;
    CHECK(T_count_obj(E, &n) == H_MSG_OK);
    CHECK(n.num == 1 && n.val.par.l == 0);
  }

  /* --- a single region counts 1 and keeps its payload ------------------- */
  {
    Htuple r1 = HTUPLE_INITIALIZER, c1 = HTUPLE_INITIALIZER;
    Htuple r2 = HTUPLE_INITIALIZER, c2 = HTUPLE_INITIALIZER;
    mk_l(&r1, 1); mk_l(&c1, 1); mk_l(&r2, 5); mk_l(&c2, 5);
    CHECK(T_gen_rectangle1(&R, r1, c1, r2, c2) == H_MSG_OK);
    mk_l(&r1, 10); mk_l(&c1, 10); mk_l(&r2, 19); mk_l(&c2, 19);
    CHECK(T_gen_rectangle1(&R2, r1, c1, r2, c2) == H_MSG_OK);
  }
  CHECK(runs_of(R) == 5);
  CHECK(runs_of(R2) == 10);
  {
    Htuple n = HTUPLE_INITIALIZER;
    CHECK(T_count_obj(R, &n) == H_MSG_OK);
    CHECK(n.num == 1 && n.val.par.l == 1);
  }

  /* --- concat_obj builds a tuple with both payloads --------------------- */
  CHECK(T_concat_obj(R, R2, &T) == H_MSG_OK);
  {
    Htuple n = HTUPLE_INITIALIZER;
    CHECK(T_count_obj(T, &n) == H_MSG_OK);
    CHECK(n.num == 1 && n.val.par.l == 2);
  }
  CHECK(runs_of(component(T, 0)) == 5);
  CHECK(runs_of(component(T, 1)) == 10);

  /* an empty operand contributes nothing */
  {
    Hobject one = NULL, zero = NULL;
    Htuple  n = HTUPLE_INITIALIZER;
    CHECK(T_concat_obj(E, R, &one) == H_MSG_OK);
    CHECK(T_count_obj(one, &n) == H_MSG_OK);
    CHECK(n.val.par.l == 1);
    n = (Htuple)HTUPLE_INITIALIZER;
    CHECK(T_concat_obj(E, E, &zero) == H_MSG_OK);
    CHECK(T_count_obj(zero, &n) == H_MSG_OK);
    CHECK(n.val.par.l == 0);
    (void)zero;
  }

  /* --- copy_obj: 1-based Index, NumObj == -1 means "to the end" --------- */
  mk_l(&index, 2);
  mk_l(&numobj, 1);
  CHECK(T_copy_obj(T, &C, index, numobj) == H_MSG_OK);
  {
    Htuple n = HTUPLE_INITIALIZER;
    CHECK(T_count_obj(C, &n) == H_MSG_OK);
    CHECK(n.val.par.l == 1);
  }
  CHECK(runs_of(component(C, 0)) == 10); /* the second component */

  {
    Hobject all = NULL;
    Htuple  n = HTUPLE_INITIALIZER;
    Htuple  minus1 = HTUPLE_INITIALIZER;
    mk_l(&index, 1);
    mk_l(&minus1, -1);
    CHECK(T_copy_obj(T, &all, index, minus1) == H_MSG_OK);
    CHECK(T_count_obj(all, &n) == H_MSG_OK);
    CHECK(n.val.par.l == 2);
  }

  /* --- error paths ------------------------------------------------------ */
  {
    Htuple zero_idx = HTUPLE_INITIALIZER;
    Hobject bad = NULL;
    Htuple  one = HTUPLE_INITIALIZER;
    mk_l(&zero_idx, 0);
    mk_l(&one, 1);
    CHECK(T_copy_obj(T, &bad, zero_idx, one) == 1302); /* Index 0 */

    {
      Htuple too_far = HTUPLE_INITIALIZER;
      mk_l(&too_far, 5);
      CHECK(T_copy_obj(T, &bad, too_far, one) == 1301); /* out of range */
    }
    {
      Htuple two = HTUPLE_INITIALIZER;
      Htuple one_idx = HTUPLE_INITIALIZER;
      mk_l(&two, 2);
      F_resize_tuple(&two, 2); /* [2, 1] -- two values */
      F_set_i(&two, 2, 0);
      F_set_i(&two, 1, 1);
      CHECK(two.num == 2);
      mk_l(&one_idx, 1);
      /* two NumObj values against one Index -> wrong number of values */
      CHECK(T_copy_obj(T, &bad, one_idx, two) == 1402);
    }
  }

  /* --- clear_obj releases and later access answers 4051 ----------------- */
  CHECK(T_clear_obj(T) == H_MSG_OK);
  {
    Htuple n = HTUPLE_INITIALIZER;
    CHECK(T_count_obj(T, &n) == 4051);
  }
  /* the components C borrowed from T are still alive */
  CHECK(runs_of(component(C, 0)) == 10);

  /* --- cleanup ---------------------------------------------------------- */
  CHECK(T_clear_obj(R) == H_MSG_OK);
  CHECK(T_clear_obj(R2) == H_MSG_OK);
  CHECK(T_clear_obj(E) == H_MSG_OK);
  CHECK(T_clear_obj(C) == H_MSG_OK);

  if (failures == 0)
    printf("objops: all checks passed\n");
  else
    printf("objops: %d FAILURES\n", failures);
  return failures != 0;
}
