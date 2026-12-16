/* threshold.c test -- the first real image operator of HalconLite.
 *
 * Each case builds an image object, binds it as input object 1 exactly like
 * halconc does, dispatches through CCallHProc and compares the resulting
 * region run sequence with the values derived by hand from the target image.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"
#include "hlib/HInstance.h"
#include "hlib/DBNew.h"

#include "hproc_internal.h"
#include "objparam.h"

#define THRESHOLD_OPID 453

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

typedef struct
{
  int l, cb, ce;
} Run;


/* The image and region builders are internal to the DLL, so the test builds
   both with the published macros (HRLSize / HRLReset, include/HMacro.h). */
static Hrlregion* test_region_alloc(size_t num_max)
{
  Hrlregion* region = (Hrlregion*)malloc(HRLSize(num_max));
  if (region == NULL)
    return NULL;
  memset(region, 0, HRLSize(num_max));
  HRLReset(region);
  region->num_max = (HITEMCNT)num_max;
  return region;
}

static Herror test_region_add(Hrlregion* region, int l, int cb, int ce)
{
  if (region->num >= region->num_max)
    return H_MSG_FAIL;
  region->rl[region->num].l  = (HIMGCOOR)l;
  region->rl[region->num].cb = (HIMGCOOR)cb;
  region->rl[region->num].ce = (HIMGCOOR)ce;
  region->num++;
  return H_MSG_OK;
}

static size_t test_pixel_size(int kind)
{
  switch (kind)
  {
    case BYTE_IMAGE:  return 1;
    case INT4_IMAGE:  return sizeof(int32_t);
    case FLOAT_IMAGE: return sizeof(float);
    default:          return 0;
  }
}

/* Build an image of the given kind from a byte typed pixel array; values are
   interpreted as unsigned bytes and widened into the target representation. */
static Himage* test_image_alloc(int kind, int width, int height,
                               unsigned char const* pixels)
{
  Himage* image = (Himage*)calloc(1, sizeof(Himage));
  size_t  n = (size_t)width * (size_t)height;
  size_t  i;
  size_t  psz = test_pixel_size(kind);

  if (image == NULL || psz == 0)
    return NULL;
  image->pixel.b = (uint8_t*)malloc(n * psz);
  if (image->pixel.b == NULL)
  {
    free(image);
    return NULL;
  }
  for (i = 0; i < n; i++)
  {
    if (kind == BYTE_IMAGE)
      image->pixel.b[i] = pixels[i];
    else if (kind == INT4_IMAGE)
      image->pixel.l[i] = (int32_t)pixels[i];
    else
      image->pixel.f[i] = (float)pixels[i];
  }
  image->kind   = kind;
  image->width  = (HIMGDIM)width;
  image->height = (HIMGDIM)height;
  image->free   = true;
  return image;
}

/* Build an image object and make it input object 1 of the call. */
static Herror prepare_kind(Hproc_handle ph, int kind, int width, int height,
                          unsigned char const* pixels)
{
  HProcInstance* p = (HProcInstance*)ph;
  Hproc_handle   img_proc = ph;
  Himage*        image;
  Hkey           image_key = NULL;
  Hkey           region_key = NULL;
  Hkey           image_ids[1];
  Hkey           obj_key = NULL;
  Hrlregion*     domain;

  image = test_image_alloc(kind, width, height, pixels);
  if (image == NULL)
    return H_MSG_FAIL;

  if (DBStoreImage(img_proc, image, &image_key) != H_MSG_OK)
    return H_MSG_FAIL;

  /* the object domain: the whole image */
  domain = test_region_alloc((size_t)height);
  if (domain == NULL)
    return H_MSG_FAIL;
  /* the domain of a W x H image is one run per row */
  {
    int r;
    for (r = 0; r < height; r++)
      test_region_add(domain, r, 0, width - 1);
  }
  if (DBStoreRegion(img_proc, domain, &region_key) != H_MSG_OK)
    return H_MSG_FAIL;

  image_ids[0] = image_key;
  if (DBStoreObject(img_proc, region_key, image_ids, 1, true, &obj_key) != H_MSG_OK)
    return H_MSG_FAIL;

  (void)p;
  return CStoreInpKeyPar(ph, 1, obj_key);
}

static void set_int(HProcContext* ctx, int par, Hlong value)
{
  HProcParam** arr = (HProcParam**)*(void**)(void*)((unsigned char*)ctx +
                                                    HPROC_CTX_IN_CTRL_BASE);
  HProcParam*  slot = (HProcParam*)(void*)((unsigned char*)ctx +
                                           HPROC_CTX_IN_PARAM +
                                           (size_t)par * HPROC_PARAM_SIZE);
  slot->value.l  = value;
  slot->type     = HPROC_PARAM_TYPE_LONG;
  slot->num      = 1;
  slot->capacity = 0;
  slot->flags    = 0;
  slot->elem.l   = &slot->value.l;
  arr[par] = slot;
}

/* Run the operator and collect the output region runs. */
static int run_threshold(Hproc_handle ph, Hlong lo, Hlong hi, Run* out,
                         int max_runs)
{
  HProcInstance* p = (HProcInstance*)ph;
  HProcContext*  ctx = p->ctx;
  void**         data;
  INT4_8*        defined;
  Hkey           region_key;
  Hrlregion*     region = NULL;
  int            i;
  int            num;

  set_int(ctx, 0, lo);
  set_int(ctx, 1, hi);

  memset((unsigned char*)ctx + HPROC_CTX_OUT_OBJ_DATA, 0,
         HPROC_MAX_OBJ_PAR * sizeof(void*));
  memset((unsigned char*)ctx + HPROC_CTX_OUT_OBJ_DEF, 0,
         HPROC_MAX_OBJ_PAR * sizeof(INT4_8));

  if (CCallHProc(ph) != H_MSG_OK)
    return -1;

  data    = (void**)(void*)((unsigned char*)ctx + HPROC_CTX_OUT_OBJ_DATA);
  defined = (INT4_8*)(void*)((unsigned char*)ctx + HPROC_CTX_OUT_OBJ_DEF);
  if (defined[1] != 1 || data[1] == NULL)
    return -1;

  {
    /* the cell holds the object; the region has to be resolved from it */
    Hkey  obj_key = *(Hkey*)data[1];
    Hkey  region_id = NULL;
    Hkey* images = NULL;
    int   num_images = 0;

    if (DBFetchObject(ph, obj_key, &region_id, &images, &num_images) != H_MSG_OK)
      return -1;
    region_key = region_id;
  }
  if (DBFetchRegion(ph, region_key, &region) != H_MSG_OK || region == NULL)
    return -1;

  num = (int)region->num;
  for (i = 0; i < num && i < max_runs; i++)
  {
    out[i].l  = region->rl[i].l;
    out[i].cb = region->rl[i].cb;
    out[i].ce = region->rl[i].ce;
  }
  return num;
}

static void check_case_kind(char const* name, int kind, int width, int height,
                           unsigned char const* pixels, Hlong lo, Hlong hi,
                           Run const* expect, int n_expect)
{
  Hproc_handle ph = NULL;
  Run          got[64];
  int          num;
  int          i;

  if (HGetHProc(THRESHOLD_OPID, &ph) != H_MSG_OK || ph == NULL)
  {
    printf("%s: cannot get a proc handle\n", name);
    failures++;
    return;
  }
  if (DBInitRoots(ph) != H_MSG_OK)
  {
    printf("%s: DBInitRoots failed\n", name);
    failures++;
    return;
  }
  if (prepare_kind(ph, kind, width, height, pixels) != H_MSG_OK)
  {
    printf("%s: prepare failed\n", name);
    failures++;
    return;
  }

  num = run_threshold(ph, lo, hi, got, 64);
  if (num < 0)
  {
    printf("%s: threshold call failed\n", name);
    failures++;
    return;
  }
  if (num != n_expect)
  {
    printf("%s: expected %d runs, got %d\n", name, n_expect, num);
    failures++;
    return;
  }
  for (i = 0; i < num; i++)
  {
    if (got[i].l != expect[i].l || got[i].cb != expect[i].cb ||
        got[i].ce != expect[i].ce)
    {
      printf("%s: run %d expected (%d,%d,%d) got (%d,%d,%d)\n", name, i,
             expect[i].l, expect[i].cb, expect[i].ce,
             got[i].l, got[i].cb, got[i].ce);
      failures++;
    }
  }
}

static void check_case(char const* name, int width, int height,
                      unsigned char const* pixels, Hlong lo, Hlong hi,
                      Run const* expect, int n_expect)
{
  check_case_kind(name, BYTE_IMAGE, width, height, pixels, lo, hi, expect,
                  n_expect);
}

int main(void)
{
  /* single_band: one band in the middle column */
  static unsigned char single_band[12] = {
      10, 50, 50, 10,
      50, 50, 50, 50,
      0, 50, 50, 200};
  static Run single_band_runs[3] = {{0, 1, 2}, {1, 0, 3}, {2, 1, 2}};

  /* all_in: every pixel inside the interval */
  static unsigned char all_in[6] = {100, 100, 100, 100, 100, 100};
  static Run all_in_runs[2] = {{0, 0, 2}, {1, 0, 2}};

  /* all_out: nothing matches */
  static unsigned char all_out[6] = {10, 20, 30, 40, 50, 60};

  /* checker: alternating columns, two matches per row */
  static unsigned char checker[20] = {
      0, 100, 0, 100, 0,
      100, 0, 100, 0, 100,
      0, 100, 0, 100, 0,
      100, 0, 100, 0, 100};
  static Run checker_runs[10] = {
      {0, 1, 1}, {0, 3, 3},
      {1, 0, 0}, {1, 2, 2}, {1, 4, 4},
      {2, 1, 1}, {2, 3, 3},
      {3, 0, 0}, {3, 2, 2}, {3, 4, 4}};

  /* edge_inclusive: the interval bounds themselves are inside */
  static unsigned char edge[3] = {10, 20, 30};
  static Run edge_runs[1] = {{0, 0, 2}};

  check_case("single_band", 4, 3, single_band, 40, 60, single_band_runs, 3);
  check_case("all_in", 3, 2, all_in, 0, 255, all_in_runs, 2);
  check_case("all_out", 3, 2, all_out, 200, 255, NULL, 0);
  check_case("checker", 5, 4, checker, 90, 110, checker_runs, 10);
  check_case("edge_inclusive", 3, 1, edge, 10, 30, edge_runs, 1);

  /* clamping: a negative lower bound and a bound above 255 behave like the
     shipped BYTE branch (max(lo,0) / min(hi,255)) */
  check_case("clamped_lo", 3, 1, edge, -50, 30, edge_runs, 1);

  /* the same expectations hold for the INT4 and FLOAT scan branches */
  check_case_kind("int4_single_band", INT4_IMAGE, 4, 3, single_band, 40, 60,
                  single_band_runs, 3);
  check_case_kind("float_single_band", FLOAT_IMAGE, 4, 3, single_band, 40, 60,
                  single_band_runs, 3);
  check_case_kind("int4_checker", INT4_IMAGE, 5, 4, checker, 90, 110,
                  checker_runs, 10);
  check_case_kind("float_edge", FLOAT_IMAGE, 3, 1, edge, 10, 30, edge_runs, 1);

  if (failures == 0)
  {
    printf("threshold: OK\n");
    return 0;
  }
  printf("threshold: %d failure(s)\n", failures);
  return 1;
}