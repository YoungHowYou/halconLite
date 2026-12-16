/* regionop.c test -- get_region_runs on top of a threshold result
 *
 * This is the first complete chain of HalconLite:
 *   image object -> threshold (453) -> region object -> get_region_runs (635)
 * The run sequence read back is compared with the values derived by hand from
 * the 4x3 test image.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"
#include "hlib/HInstance.h"
#include "hlib/DBNew.h"

#include "hproc_internal.h"
#include "objparam.h"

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

/* ---- helpers ------------------------------------------------------------ */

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

static Himage* test_image_alloc(int width, int height, unsigned char const* px)
{
  Himage* image = (Himage*)calloc(1, sizeof(Himage));
  size_t  n = (size_t)width * (size_t)height;
  if (image == NULL)
    return NULL;
  image->pixel.b = (uint8_t*)malloc(n);
  if (image->pixel.b == NULL)
  {
    free(image);
    return NULL;
  }
  memcpy(image->pixel.b, px, n);
  image->kind   = BYTE_IMAGE;
  image->width  = (HIMGDIM)width;
  image->height = (HIMGDIM)height;
  image->free   = true;
  return image;
}

/* Build an image object (domain = the whole image, one run per row). */
static Herror build_image_object(Hproc_handle ph, int width, int height,
                                unsigned char const* px, Hkey* obj_key)
{
  Himage*    image;
  Hrlregion* domain;
  Hkey       image_key = NULL;
  Hkey       region_key = NULL;
  Hkey       image_ids[1];
  int        r;

  image = test_image_alloc(width, height, px);
  if (image == NULL)
    return H_MSG_FAIL;
  if (DBStoreImage(ph, image, &image_key) != H_MSG_OK)
    return H_MSG_FAIL;

  domain = test_region_alloc((size_t)height);
  if (domain == NULL)
    return H_MSG_FAIL;
  for (r = 0; r < height; r++)
    test_region_add(domain, r, 0, width - 1);
  if (DBStoreRegion(ph, domain, &region_key) != H_MSG_OK)
    return H_MSG_FAIL;

  image_ids[0] = image_key;
  return DBStoreObject(ph, region_key, image_ids, 1, true, obj_key);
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

static void clear_call(HProcContext* ctx)
{
  memset((unsigned char*)ctx + HPROC_CTX_OUT_OBJ_DATA, 0,
         HPROC_MAX_OBJ_PAR * sizeof(void*));
  memset((unsigned char*)ctx + HPROC_CTX_OUT_OBJ_DEF, 0,
         HPROC_MAX_OBJ_PAR * sizeof(INT4_8));
  memset((unsigned char*)ctx + HPROC_CTX_INIT_OC_BITS, 0, sizeof(uint32_t));
}

static HProcParam* out_ctrl(HProcContext* ctx, int par)
{
  HProcParam** arr = (HProcParam**)*(void**)(void*)((unsigned char*)ctx +
                                                    HPROC_CTX_OUT_CTRL_BASE);
  HProcParam*  slot = (HProcParam*)(void*)((unsigned char*)ctx +
                                           HPROC_CTX_OUT_PARAM +
                                           (size_t)par * HPROC_PARAM_SIZE);
  arr[par] = slot;
  return slot;
}

/* Run one operator on the instance and return its output object 1. */
static Hkey call_and_take_object(Hproc_handle ph, bool* ok)
{
  HProcInstance* p = (HProcInstance*)ph;
  HProcContext*  ctx = p->ctx;
  void**         data;
  INT4_8*        def;

  clear_call(ctx);
  *ok = CCallHProc(ph) == H_MSG_OK;
  if (!*ok)
    return NULL;
  data = (void**)(void*)((unsigned char*)ctx + HPROC_CTX_OUT_OBJ_DATA);
  def  = (INT4_8*)(void*)((unsigned char*)ctx + HPROC_CTX_OUT_OBJ_DEF);
  if (def[1] != 1 || data[1] == NULL)
  {
    *ok = false;
    return NULL;
  }
  /* the data slot points at a cell holding the object handle */
  return *(Hkey*)data[1];
}

/* ---- the chain ---------------------------------------------------------- */

static Hkey threshold_to_region(Hproc_handle ph_thr, unsigned char const* px,
                               int width, int height, Hlong lo, Hlong hi)
{
  HProcInstance* p = (HProcInstance*)ph_thr;
  HProcContext*  ctx = p->ctx;
  Hkey           image_obj = NULL;
  bool           ok = false;

  if (build_image_object(ph_thr, width, height, px, &image_obj) != H_MSG_OK)
    return NULL;
  if (CStoreInpKeyPar(ph_thr, 1, image_obj) != H_MSG_OK)
    return NULL;

  set_int(ctx, 0, lo);
  set_int(ctx, 1, hi);
  return call_and_take_object(ph_thr, &ok);
}

int main(void)
{
  static unsigned char band[12] = {
      10, 50, 50, 10,
      50, 50, 50, 50,
      0, 50, 50, 200};
  /* expected runs of threshold(band, 40, 60) */
  static INT4_8 const exp_row[3] = {0, 1, 2};
  static INT4_8 const exp_cb[3]  = {1, 0, 1};
  static INT4_8 const exp_ce[3]  = {2, 3, 2};

  static unsigned char none[6] = {10, 20, 30, 40, 50, 60};

  Hproc_handle ph_thr = NULL;
  Hproc_handle ph_runs = NULL;
  Hkey         region_key;
  Hkey         region_obj = NULL;
  bool         ok = false;
  int          i;

  CHECK(HCreateHProc(453, &ph_thr) == H_MSG_OK);
  CHECK(DBInitRoots(ph_thr) == H_MSG_OK);

  /* --- 1. image -> threshold -> region -------------------------------- */
  region_key = threshold_to_region(ph_thr, band, 4, 3, 40, 60);
  CHECK(region_key != NULL);
  if (region_key == NULL)
    return 1;

  /* --- 2. the threshold result already is an object -> get_region_runs -- */
  region_obj = region_key;
  CHECK(HDeleteHProc(ph_thr, false, H_MSG_OK) == H_MSG_OK);
  CHECK(HCreateHProc(635, &ph_runs) == H_MSG_OK);
  CHECK(CStoreInpKeyPar(ph_runs, 1, region_obj) == H_MSG_OK);
  {
    HProcInstance* p = (HProcInstance*)ph_runs;
    HProcContext*  ctx = p->ctx;
    HProcParam*    row;
    HProcParam*    cb;
    HProcParam*    ce;

    /* bind the output control slots first, exactly like HcInitOCL does */
    row = out_ctrl(ctx, 0);
    cb  = out_ctrl(ctx, 1);
    ce  = out_ctrl(ctx, 2);

    CHECK(call_and_take_object(ph_runs, &ok) != NULL);
    CHECK(ok);

    CHECK(row->num == 3);
    CHECK(cb->num == 3);
    CHECK(ce->num == 3);
    for (i = 0; i < 3 && i < (int)row->num; i++)
    {
      CHECK(row->elem.l[i] == exp_row[i]);
      CHECK(cb->elem.l[i] == exp_cb[i]);
      CHECK(ce->elem.l[i] == exp_ce[i]);
    }
  }

  /* --- 3. an empty region answers with empty tuples -------------------- */
  CHECK(HDeleteHProc(ph_runs, false, H_MSG_OK) == H_MSG_OK);
  CHECK(HCreateHProc(453, &ph_thr) == H_MSG_OK);
  {
    Hkey empty_obj = threshold_to_region(ph_thr, none, 3, 2, 200, 255);

    CHECK(HDeleteHProc(ph_thr, false, H_MSG_OK) == H_MSG_OK);
    CHECK(HCreateHProc(635, &ph_runs) == H_MSG_OK);
    CHECK(empty_obj != NULL);
    if (empty_obj != NULL)
    {
      HProcInstance* p = (HProcInstance*)ph_runs;
      HProcContext*  ctx = p->ctx;

      CHECK(CStoreInpKeyPar(ph_runs, 1, empty_obj) == H_MSG_OK);
      out_ctrl(ctx, 0);
      out_ctrl(ctx, 1);
      out_ctrl(ctx, 2);
      CHECK(call_and_take_object(ph_runs, &ok) != NULL);
      CHECK(ok);
      CHECK(out_ctrl(ctx, 0)->num == 0);
      CHECK(out_ctrl(ctx, 1)->num == 0);
      CHECK(out_ctrl(ctx, 2)->num == 0);
    }
  }

  if (failures == 0)
  {
    printf("regionop: OK\n");
    return 0;
  }
  printf("regionop: %d failure(s)\n", failures);
  return 1;
}