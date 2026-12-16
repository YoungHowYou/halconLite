/* image_ops.c test -- P4.2..P4.5 representative operators
 *
 * Every expectation below was captured from the shipped runtime
 * (tools/dump_image_ops.py and build/probe_one_img.py).
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "HalconC.h"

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

#define CHECK_NEAR(a, b) CHECK(fabs((a) - (b)) < 1e-9)

static void mk_i(Htuple* t, Hlong v) { F_create_tuple_i(t, v); }
static void mk_d(Htuple* t, double v) { F_create_tuple_d(t, v); }
static void mk_s(Htuple* t, char const* s) { F_create_tuple_s(t, s); }

/* 4x3 byte pattern: 10 20 30 40 / 50 60 70 80 / 90 100 110 120 */
static Hobject make_pattern(void)
{
  Hobject img = 0;
  Htuple  type = HTUPLE_INITIALIZER;
  Htuple  w = HTUPLE_INITIALIZER;
  Htuple  h = HTUPLE_INITIALIZER;
  int     r;
  int     c;
  static int const vals[3][4] = {{10, 20, 30, 40}, {50, 60, 70, 80},
                                 {90, 100, 110, 120}};

  mk_s(&type, "byte");
  mk_i(&w, 4);
  mk_i(&h, 3);
  if (T_gen_image_const(&img, type, w, h) != H_MSG_OK)
    img = 0;
  F_destroy_tuple(&type);
  F_destroy_tuple(&w);
  F_destroy_tuple(&h);
  if (img == 0)
    return 0;
  for (r = 0; r < 3; r++)
    for (c = 0; c < 4; c++)
    {
      Htuple row = HTUPLE_INITIALIZER;
      Htuple col = HTUPLE_INITIALIZER;
      Htuple v = HTUPLE_INITIALIZER;
      mk_i(&row, r);
      mk_i(&col, c);
      mk_i(&v, vals[r][c]);
      T_set_grayval(img, row, col, v);
      F_destroy_tuple(&row);
      F_destroy_tuple(&col);
      F_destroy_tuple(&v);
    }
  return img;
}

/* "l:cb-ce|l:cb-ce" of a region, matching the dump format */
static void region_text(Hobject reg, char* buf, size_t size)
{
  Htuple row = HTUPLE_INITIALIZER;
  Htuple cb = HTUPLE_INITIALIZER;
  Htuple ce = HTUPLE_INITIALIZER;
  size_t used = 0;
  Hlong  i;

  buf[0] = '\0';
  if (T_get_region_runs(reg, &row, &cb, &ce) != H_MSG_OK)
  {
    snprintf(buf, size, "ERR");
    return;
  }
  if (row.num == 0)
  {
    snprintf(buf, size, "empty");
    return;
  }
  for (i = 0; i < row.num && used < size; i++)
    used += (size_t)snprintf(buf + used, size - used, "%s%lld:%lld-%lld",
                             i ? "|" : "", (long long)F_get_i(&row, i),
                             (long long)F_get_i(&cb, i),
                             (long long)F_get_i(&ce, i));
  F_destroy_tuple(&row);
  F_destroy_tuple(&cb);
  F_destroy_tuple(&ce);
}

static void check_region(Hobject reg, char const* want)
{
  char got[256];

  region_text(reg, got, sizeof got);
  if (strcmp(got, want) != 0)
  {
    printf("FAIL region: want %s got %s\n", want, got);
    failures++;
  }
}

int main(void)
{
  Hobject img;

  setvbuf(stdout, NULL, _IONBF, 0);

  img = make_pattern();
  CHECK(img != 0);

  /* P4.2 image access: get_image_size -> i:4 i:3, get_grayval(1,2) -> 70 */
  {
    Htuple w = HTUPLE_INITIALIZER;
    Htuple h = HTUPLE_INITIALIZER;
    CHECK(T_get_image_size(img, &w, &h) == H_MSG_OK);
    CHECK(w.num == 1 && F_get_i(&w, 0) == 4);
    CHECK(h.num == 1 && F_get_i(&h, 0) == 3);
    F_destroy_tuple(&w);
    F_destroy_tuple(&h);
  }
  {
    Htuple row = HTUPLE_INITIALIZER;
    Htuple col = HTUPLE_INITIALIZER;
    Htuple g = HTUPLE_INITIALIZER;
    mk_i(&row, 1);
    mk_i(&col, 2);
    /* A byte image answers an integer tuple: the shipped runtime reports
       tuple_is_int(get_grayval(byteImage,...)) == 1, and a real image is the
       only kind that answers a real tuple. */
    CHECK(T_get_grayval(img, row, col, &g) == H_MSG_OK);
    CHECK(g.num == 1 && g.val.type == INT_PAR);
    if (g.num == 1)
      CHECK_NEAR((double)F_get_i(&g, 0), 70.0);
    F_destroy_tuple(&g);
    F_destroy_tuple(&row);
    F_destroy_tuple(&col);
  }

  /* P4.2 region base: gen_rectangle1(1,1,2,3) -> 1:1-3|2:1-3 */
  {
    Hobject rect = 0;
    Htuple  r1 = HTUPLE_INITIALIZER;
    Htuple  c1 = HTUPLE_INITIALIZER;
    Htuple  r2 = HTUPLE_INITIALIZER;
    Htuple  c2 = HTUPLE_INITIALIZER;
    mk_i(&r1, 1);
    mk_i(&c1, 1);
    mk_i(&r2, 2);
    mk_i(&c2, 3);
    CHECK(T_gen_rectangle1(&rect, r1, c1, r2, c2) == H_MSG_OK);
    check_region(rect, "1:1-3|2:1-3");
    F_destroy_tuple(&r1);
    F_destroy_tuple(&c1);
    F_destroy_tuple(&r2);
    F_destroy_tuple(&c2);
  }

  /* Boundary contracts, all measured with tools/probe_gaps.py:
     get_grayval / set_grayval out of range and gen_rectangle1 with reversed
     corners make the shipped runtime leave the process on its error path.
     HalconLite never terminates the host and its operator ABI is still `void`,
     so the rejection shows up as "no output published" instead of an error
     code -- an explicit limitation of the dispatch layer, recorded in
     docs/HANDOVER.md. */
  {
    Htuple row = HTUPLE_INITIALIZER;
    Htuple col = HTUPLE_INITIALIZER;
    Htuple g = HTUPLE_INITIALIZER;
    mk_i(&row, 3);
    mk_i(&col, 0);
    CHECK(T_get_grayval(img, row, col, &g) == H_MSG_OK);
    CHECK(g.num == 0);
    F_destroy_tuple(&g);
    F_destroy_tuple(&row);
    F_destroy_tuple(&col);
  }
  {
    Htuple row = HTUPLE_INITIALIZER;
    Htuple col = HTUPLE_INITIALIZER;
    Htuple v = HTUPLE_INITIALIZER;
    mk_i(&row, 0);
    mk_i(&col, 4);
    mk_i(&v, 1);
    CHECK(T_set_grayval(img, row, col, v) == H_MSG_OK);
    /* the pixel must be untouched */
    {
      Htuple ok_row = HTUPLE_INITIALIZER;
      Htuple ok_col = HTUPLE_INITIALIZER;
      Htuple check = HTUPLE_INITIALIZER;
      mk_i(&ok_row, 0);
      mk_i(&ok_col, 3);
      CHECK(T_get_grayval(img, ok_row, ok_col, &check) == H_MSG_OK);
      CHECK(check.num == 1);
      if (check.num == 1)
        CHECK_NEAR((double)F_get_i(&check, 0), 40.0);
      F_destroy_tuple(&check);
      F_destroy_tuple(&ok_row);
      F_destroy_tuple(&ok_col);
    }
    F_destroy_tuple(&row);
    F_destroy_tuple(&col);
    F_destroy_tuple(&v);
  }
  {
    Hobject bad = 0;
    Htuple  r1 = HTUPLE_INITIALIZER;
    Htuple  c1 = HTUPLE_INITIALIZER;
    Htuple  r2 = HTUPLE_INITIALIZER;
    Htuple  c2 = HTUPLE_INITIALIZER;
    mk_i(&r1, 2);
    mk_i(&c1, 3);
    mk_i(&r2, 1);
    mk_i(&c2, 1);
    /* object outputs are checked by HcStoreOO, so a rejected call really does
       come back with an error code here (7200 = output object undefined) */
    CHECK(T_gen_rectangle1(&bad, r1, c1, r2, c2) != H_MSG_OK);
    CHECK(bad == 0);
    F_destroy_tuple(&r1);
    F_destroy_tuple(&c1);
    F_destroy_tuple(&r2);
    F_destroy_tuple(&c2);
  }

  /* P4.3 segmentation: threshold(pattern,55,200) -> connection -> 1:1-3|2:0-3 */
  {
    Hobject reg = 0;
    Hobject conn = 0;
    Htuple  lo = HTUPLE_INITIALIZER;
    Htuple  hi = HTUPLE_INITIALIZER;
    mk_i(&lo, 55);
    mk_i(&hi, 200);
    CHECK(T_threshold(img, &reg, lo, hi) == H_MSG_OK);
    check_region(reg, "1:1-3|2:0-3");
    CHECK(T_connection(reg, &conn) == H_MSG_OK);
    check_region(conn, "1:1-3|2:0-3");

    /* P4.4 shape selection: area 5..1000 keeps everything */
    {
      Hobject sel = 0;
      Htuple  feat = HTUPLE_INITIALIZER;
      Htuple  op = HTUPLE_INITIALIZER;
      Htuple  mn = HTUPLE_INITIALIZER;
      Htuple  mx = HTUPLE_INITIALIZER;
      mk_s(&feat, "area");
      mk_s(&op, "and");
      mk_d(&mn, 5.0);
      mk_d(&mx, 1000.0);
      CHECK(T_select_shape(reg, &sel, feat, op, mn, mx) == H_MSG_OK);
      check_region(sel, "1:1-3|2:0-3");
      F_destroy_tuple(&feat);

      /* further features, every range taken from probe_gaps.py: the region has
         area 7, centre (row 1.571, column 1.714), width 4, height 2,
         row1 1, row2 2, column1 0, column2 3 */
      {
        struct
        {
          char const* feature;
          double      lo;
          double      hi;
          char const* want;
        } const cases[] = {
            {"area", 50.0, 1000.0, "empty"},
            {"row", 1.57, 1.58, "1:1-3|2:0-3"},
            {"row", 1.6, 2.0, "empty"},
            {"column", 1.71, 1.72, "1:1-3|2:0-3"},
            {"width", 4.0, 5.0, "1:1-3|2:0-3"},
            {"width", 1.0, 3.0, "empty"},
            {"height", 2.0, 3.0, "1:1-3|2:0-3"},
            {"height", 1.0, 1.0, "empty"},
            {"row1", 1.0, 1.0, "1:1-3|2:0-3"},
            {"row2", 2.0, 2.0, "1:1-3|2:0-3"},
            {"column1", 0.0, 0.0, "1:1-3|2:0-3"},
            {"column2", 3.0, 3.0, "1:1-3|2:0-3"},
        };
        size_t ci;
        for (ci = 0; ci < sizeof(cases) / sizeof(cases[0]); ci++)
        {
          Hobject sub = 0;
          Htuple  f2 = HTUPLE_INITIALIZER;
          Htuple  o2 = HTUPLE_INITIALIZER;
          Htuple  l2 = HTUPLE_INITIALIZER;
          Htuple  h2 = HTUPLE_INITIALIZER;
          mk_s(&f2, cases[ci].feature);
          mk_s(&o2, "and");
          mk_d(&l2, cases[ci].lo);
          mk_d(&h2, cases[ci].hi);
          CHECK(T_select_shape(reg, &sub, f2, o2, l2, h2) == H_MSG_OK);
          check_region(sub, cases[ci].want);
          F_destroy_tuple(&f2);
          F_destroy_tuple(&o2);
          F_destroy_tuple(&l2);
          F_destroy_tuple(&h2);
        }
      }
      F_destroy_tuple(&op);
      F_destroy_tuple(&mn);
      F_destroy_tuple(&mx);
    }
    F_destroy_tuple(&lo);
    F_destroy_tuple(&hi);
  }

  /* P4.4 geometric measurement */
  {
    Htuple r1 = HTUPLE_INITIALIZER;
    Htuple c1 = HTUPLE_INITIALIZER;
    Htuple r2 = HTUPLE_INITIALIZER;
    Htuple c2 = HTUPLE_INITIALIZER;
    Htuple d = HTUPLE_INITIALIZER;
    Htuple a = HTUPLE_INITIALIZER;

    mk_i(&r1, 0); mk_i(&c1, 0); mk_i(&r2, 3); mk_i(&c2, 4);
    CHECK(T_distance_pp(r1, c1, r2, c2, &d) == H_MSG_OK);
    CHECK(d.num == 1);
    if (d.num == 1)
      CHECK_NEAR(F_get_d(&d, 0), 5.0);
    F_destroy_tuple(&d);
    F_destroy_tuple(&r2);
    F_destroy_tuple(&c2);

    /* angle_lx(0,0,1,0) = -pi/2, (0,0,0,1) = -0, (0,0,1,1) = -pi/4,
       (0,0,-1,0) = +pi/2 */
    mk_i(&r2, 1); mk_i(&c2, 0);
    CHECK(T_angle_lx(r1, c1, r2, c2, &a) == H_MSG_OK);
    if (a.num == 1)
      CHECK_NEAR(F_get_d(&a, 0), -1.5707963267948966);
    F_destroy_tuple(&a);
    F_destroy_tuple(&r2);
    F_destroy_tuple(&c2);

    mk_i(&r2, 0); mk_i(&c2, 1);
    CHECK(T_angle_lx(r1, c1, r2, c2, &a) == H_MSG_OK);
    if (a.num == 1)
      CHECK_NEAR(F_get_d(&a, 0), 0.0);
    F_destroy_tuple(&a);
    F_destroy_tuple(&r2);
    F_destroy_tuple(&c2);

    mk_i(&r2, 1); mk_i(&c2, 1);
    CHECK(T_angle_lx(r1, c1, r2, c2, &a) == H_MSG_OK);
    if (a.num == 1)
      CHECK_NEAR(F_get_d(&a, 0), -0.7853981633974483);
    F_destroy_tuple(&a);
    F_destroy_tuple(&r2);
    F_destroy_tuple(&c2);

    mk_i(&r2, -1); mk_i(&c2, 0);
    CHECK(T_angle_lx(r1, c1, r2, c2, &a) == H_MSG_OK);
    if (a.num == 1)
      CHECK_NEAR(F_get_d(&a, 0), 1.5707963267948966);
    F_destroy_tuple(&a);
    F_destroy_tuple(&r1);
    F_destroy_tuple(&c1);
    F_destroy_tuple(&r2);
    F_destroy_tuple(&c2);
  }

  /* P4.5 homogeneous matrices */
  {
    Htuple id = HTUPLE_INITIALIZER;
    Htuple tx = HTUPLE_INITIALIZER;
    Htuple ty = HTUPLE_INITIALIZER;
    Htuple moved = HTUPLE_INITIALIZER;
    Htuple rot = HTUPLE_INITIALIZER;
    Htuple phi = HTUPLE_INITIALIZER;
    Htuple zero = HTUPLE_INITIALIZER;
    Htuple px = HTUPLE_INITIALIZER;
    Htuple py = HTUPLE_INITIALIZER;
    Htuple qx = HTUPLE_INITIALIZER;
    Htuple qy = HTUPLE_INITIALIZER;

    CHECK(T_hom_mat2d_identity(&id) == H_MSG_OK);
    CHECK(id.num == 6);
    if (id.num == 6)
    {
      CHECK_NEAR(F_get_d(&id, 0), 1.0);
      CHECK_NEAR(F_get_d(&id, 1), 0.0);
      CHECK_NEAR(F_get_d(&id, 2), 0.0);
      CHECK_NEAR(F_get_d(&id, 3), 0.0);
      CHECK_NEAR(F_get_d(&id, 4), 1.0);
      CHECK_NEAR(F_get_d(&id, 5), 0.0);
    }

    mk_d(&tx, 10.0);
    mk_d(&ty, 20.0);
    CHECK(T_hom_mat2d_translate(id, tx, ty, &moved) == H_MSG_OK);
    CHECK(moved.num == 6);
    if (moved.num == 6)
    {
      CHECK_NEAR(F_get_d(&moved, 0), 1.0);
      CHECK_NEAR(F_get_d(&moved, 2), 10.0);
      CHECK_NEAR(F_get_d(&moved, 4), 1.0);
      CHECK_NEAR(F_get_d(&moved, 5), 20.0);
    }

    /* affine_trans_point_2d(translate(10,20), 1, 2) -> (11, 22) */
    {
      Htuple one = HTUPLE_INITIALIZER;
      Htuple two = HTUPLE_INITIALIZER;
      mk_d(&one, 1.0);
      mk_d(&two, 2.0);
      CHECK(T_affine_trans_point_2d(moved, one, two, &qx, &qy) == H_MSG_OK);
      CHECK(qx.num == 1 && qy.num == 1);
      if (qx.num == 1)
        CHECK_NEAR(F_get_d(&qx, 0), 11.0);
      if (qy.num == 1)
        CHECK_NEAR(F_get_d(&qy, 0), 22.0);
      F_destroy_tuple(&qx);
      F_destroy_tuple(&qy);
      F_destroy_tuple(&one);
      F_destroy_tuple(&two);
    }

    /* rotate by 90 degrees about the origin: 6.12e-17,-1,0,1,6.12e-17,0 */
    mk_d(&phi, 1.5707963267948966);
    mk_d(&zero, 0.0);
    mk_d(&px, 0.0);
    mk_d(&py, 0.0);
    CHECK(T_hom_mat2d_rotate(id, phi, px, py, &rot) == H_MSG_OK);
    CHECK(rot.num == 6);
    if (rot.num == 6)
    {
      CHECK_NEAR(F_get_d(&rot, 0), 6.123233995736766e-17);
      CHECK_NEAR(F_get_d(&rot, 1), -1.0);
      CHECK_NEAR(F_get_d(&rot, 2), 0.0);
      CHECK_NEAR(F_get_d(&rot, 3), 1.0);
      CHECK_NEAR(F_get_d(&rot, 4), 6.123233995736766e-17);
      CHECK_NEAR(F_get_d(&rot, 5), 0.0);
    }

    /* rotate by 90 degrees about (10,20): probe_gaps.py answered
       6.12e-17|-1|30|1|6.12e-17|10 */
    {
      Htuple cphi = HTUPLE_INITIALIZER;
      Htuple cpx = HTUPLE_INITIALIZER;
      Htuple cpy = HTUPLE_INITIALIZER;
      Htuple prot = HTUPLE_INITIALIZER;
      mk_d(&cphi, 1.5707963267948966);
      mk_d(&cpx, 10.0);
      mk_d(&cpy, 20.0);
      CHECK(T_hom_mat2d_rotate(id, cphi, cpx, cpy, &prot) == H_MSG_OK);
      CHECK(prot.num == 6);
      if (prot.num == 6)
      {
        CHECK_NEAR(F_get_d(&prot, 0), 6.123233995736766e-17);
        CHECK_NEAR(F_get_d(&prot, 1), -1.0);
        CHECK_NEAR(F_get_d(&prot, 2), 30.0);
        CHECK_NEAR(F_get_d(&prot, 3), 1.0);
        CHECK_NEAR(F_get_d(&prot, 4), 6.123233995736766e-17);
        CHECK_NEAR(F_get_d(&prot, 5), 10.0);
      }
      F_destroy_tuple(&cphi);
      F_destroy_tuple(&cpx);
      F_destroy_tuple(&cpy);
      F_destroy_tuple(&prot);
    }

    F_destroy_tuple(&id);
    F_destroy_tuple(&tx);
    F_destroy_tuple(&ty);
    F_destroy_tuple(&moved);
    F_destroy_tuple(&rot);
    F_destroy_tuple(&phi);
    F_destroy_tuple(&zero);
    F_destroy_tuple(&px);
    F_destroy_tuple(&py);
  }

  if (failures == 0)
  {
    printf("image_ops: OK\n");
    return 0;
  }
  printf("image_ops: %d failure(s)\n", failures);
  return 1;
}