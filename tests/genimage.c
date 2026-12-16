/* genimage.c test -- the whole chain through the published C API only
 *
 *   T_gen_image_const(Type, Width, Height)  -> image object
 *   threshold + HcStoreOO                   -> region object
 *   T_get_region_runs                       -> run tuples
 *
 * gen_image_const fills the image with zeros, so the expected regions are
 * either the complete image (interval includes 0) or empty.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "HalconC.h"
#include "hlib/HInstance.h"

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

static void free_tuple(Htuple* t)
{
  /* never free t->elem directly: the element block carries a header */
  F_destroy_tuple(t);
  memset(t, 0, sizeof *t);
}

/* threshold on the C interface */
static Hobject run_threshold(Hobject image, Hlong lo, Hlong hi, Herror* out_err)
{
  Hproc_handle ph = NULL;
  Hobject      region = 0;
  Herror       err;

  err = HcPreCall(453, &ph);
  if (err != H_MSG_OK)
  {
    *out_err = err;
    return 0;
  }
  err = HcStoreIO(ph, 1, image);
  if (err == H_MSG_OK)
    err = HcStoreICL(ph, 0, lo);
  if (err == H_MSG_OK)
    err = HcStoreICL(ph, 1, hi);
  if (err == H_MSG_OK)
    err = CCallHProc(ph);
  err = HcStoreOO(ph, 1, &region, err);
  HcPostCall(ph, err);
  *out_err = err;
  return region;
}

int main(void)
{
  Htuple   type = HTUPLE_INITIALIZER;
  Htuple   width = HTUPLE_INITIALIZER;
  Htuple   height = HTUPLE_INITIALIZER;
  Hobject  image = 0;
  Hobject  region = 0;
  Herror   err;
  Hlong    i;

  /* --- image construction ---------------------------------------------- */
  F_create_tuple_s(&type, "byte");
  F_create_tuple_i(&width, 4);
  F_create_tuple_i(&height, 3);
  err = T_gen_image_const(&image, type, width, height);
  CHECK(err == H_MSG_OK);
  CHECK(image != 0);
  if (image == 0)
  {
    printf("genimage: cannot create an image (err %d)\n", (int)err);
    return 1;
  }

  /* --- the whole image is inside [0, 255] ------------------------------ */
  region = run_threshold(image, 0, 255, &err);
  CHECK(err == H_MSG_OK);
  CHECK(region != 0);
  {
    Htuple row = HTUPLE_INITIALIZER;
    Htuple cb  = HTUPLE_INITIALIZER;
    Htuple ce  = HTUPLE_INITIALIZER;

    CHECK(T_get_region_runs(region, &row, &cb, &ce) == H_MSG_OK);
    CHECK(row.num == 3);          /* one run per row */
    CHECK(cb.num == 3);
    CHECK(ce.num == 3);
    for (i = 0; i < 3 && i < row.num; i++)
    {
      CHECK(F_get_i(&row, i) == i);
      CHECK(F_get_i(&cb, i) == 0);
      CHECK(F_get_i(&ce, i) == 3);
    }
    free_tuple(&row);
    free_tuple(&cb);
    free_tuple(&ce);
  }

  /* --- nothing is inside [1, 255] because the image is all zeros ------- */
  region = run_threshold(image, 1, 255, &err);
  CHECK(err == H_MSG_OK);
  CHECK(region != 0);
  {
    Htuple row = HTUPLE_INITIALIZER;
    Htuple cb  = HTUPLE_INITIALIZER;
    Htuple ce  = HTUPLE_INITIALIZER;

    CHECK(T_get_region_runs(region, &row, &cb, &ce) == H_MSG_OK);
    CHECK(row.num == 0);
    CHECK(cb.num == 0);
    CHECK(ce.num == 0);
    free_tuple(&row);
    free_tuple(&cb);
    free_tuple(&ce);
  }

  /* --- degenerate arguments -------------------------------------------- */
  {
    Hobject bad = 0;
    Htuple  w0 = HTUPLE_INITIALIZER;

    F_create_tuple_i(&w0, 0);
    err = T_gen_image_const(&bad, type, w0, height);
    CHECK(err != H_MSG_OK);
    CHECK(bad == 0);
  }
  {
    Hobject bad = 0;
    Htuple  unknown = HTUPLE_INITIALIZER;

    F_create_tuple_s(&unknown, "no_such_type");
    err = T_gen_image_const(&bad, unknown, width, height);
    CHECK(err != H_MSG_OK);
    CHECK(bad == 0);
  }

  F_destroy_tuple(&type);
  F_destroy_tuple(&width);
  F_destroy_tuple(&height);

  if (failures == 0)
  {
    printf("genimage: OK\n");
    return 0;
  }
  printf("genimage: %d failure(s)\n", failures);
  return 1;
}