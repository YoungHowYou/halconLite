#define _CRT_SECURE_NO_WARNINGS

/* region_obj.c -- connection / area_center / select_shape / gen_region_runs
 *
 * Every expected number was measured on the shipped runtime, either through
 * bin/hrun.exe (region_features and area_center on gen_region_runs inputs) or
 * from the decompiled bodies (CChSeg @0x2c31100, CIPAreaCenter @0x2c13f80,
 * CSelectShape @0x2c157c0). The region below is the one used for the probes,
 * so the numbers can be checked against the shipped hrun by hand:
 *
 *   gen_region_runs(R, [0,1,10], [0,2,5], [1,3,9])   -> area 9
 *     row 5.77778 (52/9)   column 4.55556 (41/9)
 *     row1 0 column1 0 row2 10 column2 9  width 10  height 11  ratio 1.1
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

static void mk_i(Htuple* t, Hlong v)
{
  F_create_tuple_i(t, v);
}

static void mk_3i(Htuple* t, Hlong a, Hlong b, Hlong c)
{
  F_create_tuple_i(t, a);
  F_resize_tuple(t, 3);
  F_set_i(t, a, 0);
  F_set_i(t, b, 1);
  F_set_i(t, c, 2);
}

/* the N runs of an object handle, straight out of the database */
static long run_count(Hobject obj)
{
  Hkey      region_id = NULL;
  Hkey*     images    = NULL;
  int       num       = 0;
  DBRegion* node;

  if (obj == NULL)
    return -1;
  if (DBFetchObject(NULL, obj, &region_id, &images, &num) != H_MSG_OK)
  {
    /* a one component result is a tuple; the operator layer unwraps it, so the
       test does the same to look at the payload */
    Hkey*  ids = NULL;
    INT4_8 cnt = 0;
    if (DBFetchTuple(NULL, obj, &ids, &cnt) != H_MSG_OK || cnt != 1)
      return -1;
    obj = (Hobject)ids[0];
    if (DBFetchObject(NULL, obj, &region_id, &images, &num) != H_MSG_OK)
      return -1;
  }
  if (region_id == NULL)
    return -1;
  node = (DBRegion*)region_id;
  return node->region != NULL ? (long)node->region->num : -1;
}

int main(void)
{
  Hobject R = NULL, CR = NULL, Sel = NULL, One = NULL;
  Htuple  row = HTUPLE_INITIALIZER;
  Htuple  cb = HTUPLE_INITIALIZER;
  Htuple  ce = HTUPLE_INITIALIZER;
  Htuple  n = HTUPLE_INITIALIZER;

  setvbuf(stdout, NULL, _IONBF, 0);

  /* --- gen_region_runs: 3 runs, area 9 --------------------------------- */
  mk_3i(&row, 0, 1, 10);
  mk_3i(&cb, 0, 2, 5);
  mk_3i(&ce, 1, 3, 9);
  CHECK(T_gen_region_runs(&R, row, cb, ce) == H_MSG_OK);
  CHECK(R != NULL);
  CHECK(run_count(R) == 3);

  {
    Htuple a = HTUPLE_INITIALIZER, r = HTUPLE_INITIALIZER, c = HTUPLE_INITIALIZER;
    CHECK(T_area_center(R, &a, &r, &c) == H_MSG_OK);
    CHECK(a.num == 1 && a.val.par.l == 9);
    CHECK(r.num == 1 && r.val.type == DOUBLE_PAR);
    if (r.num == 1 && r.val.type == DOUBLE_PAR)
      CHECK(r.val.par.d > 5.7777 && r.val.par.d < 5.7778);
    if (c.num == 1 && c.val.type == DOUBLE_PAR)
      CHECK(c.val.par.d > 4.5555 && c.val.par.d < 4.5556);
  }

  /* --- connection: rows 0/1 touch diagonally, row 10 does not ---------- */
  /* (the shipped runtime reports connect_num = 2 for this region) */
  CHECK(T_connection(R, &CR) == H_MSG_OK);
  CHECK(T_count_obj(CR, &n) == H_MSG_OK);
  CHECK(n.num == 1 && n.val.par.l == 2);
  {
    Htuple a = HTUPLE_INITIALIZER, r = HTUPLE_INITIALIZER, c = HTUPLE_INITIALIZER;
    CHECK(T_area_center(CR, &a, &r, &c) == H_MSG_OK);
    CHECK(a.num == 2);
    if (a.num == 2)
    {
      CHECK(a.elem.l[0] == 4);  /* rows 0 and 1: 2 + 2 pixels */
      CHECK(a.elem.l[1] == 5);  /* row 10      : 5 pixels   */
      CHECK(r.elem.d[0] < 0.5001 && r.elem.d[0] > 0.4999); /* (0+0+1+1)/4 */
      CHECK(r.elem.d[1] == 10.0);
    }
  }

  /* --- a disjoint region gives one object per component --------------- */
  {
    Hobject two = NULL;
    Htuple  r2 = HTUPLE_INITIALIZER, b2 = HTUPLE_INITIALIZER;
    Htuple  e2 = HTUPLE_INITIALIZER;

    /* a single run is a single component */
    mk_i(&r2, 5);
    mk_i(&b2, 5);
    mk_i(&e2, 9);
    CHECK(T_gen_region_runs(&two, r2, b2, e2) == H_MSG_OK);
    CHECK(T_connection(two, &CR) == H_MSG_OK);
    CHECK(T_count_obj(CR, &n) == H_MSG_OK);
    CHECK(n.val.par.l == 1);
    /* and a one component tuple is usable where one region is expected */
    CHECK(run_count(CR) == 1);
    (void)two;
  }

  {
    Hobject two = NULL, cc = NULL;
    Htuple  r2 = HTUPLE_INITIALIZER, b2 = HTUPLE_INITIALIZER;
    Htuple  e2 = HTUPLE_INITIALIZER;
    Htuple  a = HTUPLE_INITIALIZER, rr = HTUPLE_INITIALIZER;
    Htuple  cc2 = HTUPLE_INITIALIZER;

    /* two runs far apart -> two components, ascending row order */
    mk_3i(&r2, 10, 20, 30);
    mk_3i(&b2, 10, 20, 30);
    mk_3i(&e2, 14, 24, 34);
    CHECK(T_gen_region_runs(&two, r2, b2, e2) == H_MSG_OK);
    CHECK(T_connection(two, &cc) == H_MSG_OK);
    CHECK(T_count_obj(cc, &n) == H_MSG_OK);
    CHECK(n.num == 1 && n.val.par.l == 3);
    CHECK(T_area_center(cc, &a, &rr, &cc2) == H_MSG_OK);
    CHECK(a.num == 3);
    if (a.num == 3)
    {
      CHECK(a.elem.l[0] == 5 && a.elem.l[1] == 5 && a.elem.l[2] == 5);
    }
    CHECK(rr.num == 3);
    if (rr.num == 3)
    {
      CHECK(rr.elem.d[0] == 10.0 && rr.elem.d[1] == 20.0 && rr.elem.d[2] == 30.0);
    }
    CHECK(cc2.num == 3);
    if (cc2.num == 3)
    {
      CHECK(cc2.elem.d[0] == 12.0 && cc2.elem.d[1] == 22.0 &&
            cc2.elem.d[2] == 32.0);
    }

    /* --- select_shape keeps the middle component only ----------------- */
    {
      Htuple feat = HTUPLE_INITIALIZER, op = HTUPLE_INITIALIZER;
      Htuple lo = HTUPLE_INITIALIZER, hi = HTUPLE_INITIALIZER;
      Htuple a2 = HTUPLE_INITIALIZER, r2o = HTUPLE_INITIALIZER;
      Htuple c2o = HTUPLE_INITIALIZER;

      F_create_tuple_s(&feat, "row");
      F_create_tuple_s(&op, "and");
      F_create_tuple_d(&lo, 15.0);
      F_create_tuple_d(&hi, 25.0);
      CHECK(T_select_shape(cc, &Sel, feat, op, lo, hi) == H_MSG_OK);
      CHECK(T_count_obj(Sel, &n) == H_MSG_OK);
      CHECK(n.val.par.l == 1);
      CHECK(T_area_center(Sel, &a2, &r2o, &c2o) == H_MSG_OK);
      /* a single surviving component answers scalars */
      CHECK(a2.num == 1 && a2.val.par.l == 5);
      CHECK(r2o.num == 1 && r2o.val.par.d == 20.0);
      CHECK(c2o.num == 1 && c2o.val.par.d == 22.0);
    }

    /* --- select_shape that keeps nothing ------------------------------ */
    {
      Htuple feat = HTUPLE_INITIALIZER, op = HTUPLE_INITIALIZER;
      Htuple lo = HTUPLE_INITIALIZER, hi = HTUPLE_INITIALIZER;
      Htuple a3 = HTUPLE_INITIALIZER;

      F_create_tuple_s(&feat, "area");
      F_create_tuple_s(&op, "and");
      F_create_tuple_d(&lo, 100.0);
      F_create_tuple_d(&hi, 200.0);
      CHECK(T_select_shape(cc, &Sel, feat, op, lo, hi) == H_MSG_OK);
      CHECK(T_count_obj(Sel, &n) == H_MSG_OK);
      CHECK(n.val.par.l == 0);
      CHECK(T_area_center(Sel, &a3, &lo, &hi) == H_MSG_OK);
      CHECK(a3.num == 0); /* empty tuple, like the shipped runtime */
    }

    /* --- 'or' over two features --------------------------------------- */
    {
      Htuple feat = HTUPLE_INITIALIZER, op = HTUPLE_INITIALIZER;
      Htuple lo = HTUPLE_INITIALIZER, hi = HTUPLE_INITIALIZER;

      /* two feature names in one tuple (the T_ tuple wrappers are still
         stubs, so the tuple is built directly; tuple_concat itself is
         exercised by tests/hdev/expr.hdev and the tuple differential) */
      F_create_tuple_type(&feat, 2, STRING_PAR);
      F_set_s(&feat, "area", 0);
      F_set_s(&feat, "row", 1);
      CHECK(feat.num == 2);
      F_create_tuple_s(&op, "or");
      F_create_tuple_d(&lo, 100.0); /* area >= 100 (never) */
      F_resize_tuple(&lo, 2);
      F_set_d(&lo, 15.0, 1);        /* or row >= 15 */
      F_create_tuple_d(&hi, 200.0);
      F_resize_tuple(&hi, 2);
      F_set_d(&hi, 25.0, 1);
      CHECK(T_select_shape(cc, &Sel, feat, op, lo, hi) == H_MSG_OK);
      CHECK(T_count_obj(Sel, &n) == H_MSG_OK);
      CHECK(n.val.par.l == 1); /* only row 20 is inside 15..25 */
    }
  }

  /* --- an unimplemented feature name fails instead of guessing -------- */
  {
    Htuple feat = HTUPLE_INITIALIZER, op = HTUPLE_INITIALIZER;
    Htuple lo = HTUPLE_INITIALIZER, hi = HTUPLE_INITIALIZER;
    Hobject bad = NULL;

    /* `contlength` is a real feature but needs contour data the runs do not
       carry, so the call fails instead of answering a wrong number. The code
       is the one the shipped runtime uses for a name it cannot resolve:
       measured, select_shape (R, S, 'zzz_bad', 'and', 1, 100) answers 3101
       "Unknown feature". */
    F_create_tuple_s(&feat, "contlength");
    F_create_tuple_s(&op, "and");
    F_create_tuple_d(&lo, 0.0);
    F_create_tuple_d(&hi, 1000.0);
    CHECK(T_select_shape(CR, &bad, feat, op, lo, hi) == 3101);
  }

  CHECK(T_clear_obj(CR) == H_MSG_OK);
  CHECK(T_clear_obj(R) == H_MSG_OK);
  (void)One;

  if (failures == 0)
    printf("region_obj: all checks passed\n");
  else
    printf("region_obj: %d FAILURES\n", failures);
  return failures != 0;
}
