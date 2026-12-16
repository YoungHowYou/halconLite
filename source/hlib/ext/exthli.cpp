/*****************************************************************************
 * exthli.cpp -- official HLI entry points implemented on the HalconLite
 *               database and tuple layers, so that extension packages
 *               (built against the shipped SDK headers) run unchanged on
 *               the rebuilt runtime.
 *
 *   - HNewImage proc-allocates a single image matrix (pixels move into the
 *     database via HPutDImage(copy=false));
 *   - HCrObj creates an EMPTY object and publishes it as the output
 *     parameter immediately; HPutDImage attaches channels and HPutRect
 *     replaces the domain in place (DBObjectSetImage/DBObjectSetRegion),
 *     mirroring the shipped in-place build-up semantics;
 *   - HPPutElem / HPGetPElemL/S / HPNumOfChannels follow the CORE1.h
 *     contracts.
 *****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"
#include "hlib/HError.h"
#include "hlib/DBNew.h"
#include "objparam.h"
#include "imgbase.h"
#include "tuple_op.h"

extern "C"
{
Herror DBObjectSetImage(Hproc_handle proc_handle, Hkey id, int comp,
                        Hkey image_id);
Herror DBObjectSetRegion(Hproc_handle proc_handle, Hkey id, Hkey region_id);
}

extern "C"
{

/* ---------------------------------------------------------------- pixels */

Herror HNewImage(Hproc_handle proc_handle, Himage* image, int kind, int width,
                 int height)
{
  Himage* fresh;

  if (image == NULL)
    return H_MSG_FAIL;
  fresh = HtsImageAlloc(kind, width, height);
  if (fresh == NULL)
    return H_MSG_FAIL;
  *image = *fresh; /* struct copy; the pixel buffer moves to the caller */
  free(fresh);
  (void)proc_handle;
  return H_MSG_OK;
}

Herror HPGetDImage(Hproc_handle proc_handle, Hkey key, int comp, Himage* image)
{
  Hkey   region = NULL;
  Hkey*  images = NULL;
  int    num    = 0;
  Himage* real  = NULL;

  if (image == NULL || comp < 1)
    return H_MSG_FAIL;
  if (DBFetchObject(proc_handle, key, &region, &images, &num) != H_MSG_OK)
    return H_MSG_FAIL;
  if (images == NULL || comp > num)
    return 1407; /* image number out of range */
  if (DBFetchImage(proc_handle, images[comp - 1], &real) != H_MSG_OK ||
      real == NULL)
    return H_MSG_FAIL;
  *image = *real; /* read-only view onto the stored pixels */
  return H_MSG_OK;
}

/* ------------------------------------------------- incremental object */

Herror HPCrObj(Hproc_handle proc_handle, int par, Hkey* key)
{
  Hrlregion* domain = NULL;
  Hkey       region_key = NULL;
  Hkey       obj_key = NULL;

  if (key == NULL || par < 1)
    return H_MSG_FAIL;
  domain = HtsRegionAlloc(1); /* empty region: filled by HPutRect */
  if (domain == NULL)
    return H_MSG_FAIL;
  if (DBStoreRegion(proc_handle, domain, &region_key) != H_MSG_OK)
  {
    free(domain);
    return H_MSG_FAIL;
  }
  if (DBStoreObject(proc_handle, region_key, NULL, 0, true, &obj_key) !=
      H_MSG_OK)
    return H_MSG_FAIL;
  /* Official HCrObj appends to the parameter's output list so a loop can
     emit an object tuple (e.g. cv_split); overwriting dropped all but one. */
  if (HtsAppendOutObjKey(proc_handle, par, obj_key) != H_MSG_OK)
    return H_MSG_FAIL;
  *key = obj_key;
  return H_MSG_OK;
}

Herror HPPutDImage(Hproc_handle proc_handle, Hkey key, int comp, Himage* image,
                   bool copy, Hkey* image_key)
{
  Himage* store;
  Hkey    stored = NULL;

  if (image == NULL || comp < 1)
    return H_MSG_FAIL;
  if (copy)
  {
    size_t bytes;

    store = HtsImageAlloc(image->kind, (int)image->width, (int)image->height);
    if (store == NULL)
      return H_MSG_FAIL;
    bytes = (size_t)image->width * (size_t)image->height *
            HtsImagePixelSize(image->kind);
    memcpy(store->pixel.b, image->pixel.b, bytes);
  }
  else
  {
    store = (Himage*)malloc(sizeof(Himage));
    if (store == NULL)
      return H_MSG_FAIL;
    *store = *image; /* adopts the pixel buffer (free flag moves too) */
    store->free = true;
  }
  if (DBStoreImage(proc_handle, store, &stored) != H_MSG_OK)
  {
    HtsImageFree(store);
    return H_MSG_FAIL;
  }
  if (DBObjectSetImage(proc_handle, key, comp, stored) != H_MSG_OK)
    return H_MSG_FAIL;
  if (image_key != NULL)
    *image_key = stored;
  return H_MSG_OK;
}

Herror HPPutRect(Hproc_handle proc_handle, Hkey key, int width, int height)
{
  Hrlregion* domain = NULL;
  Hkey       region_key = NULL;
  int        r;

  if (width < 1 || height < 1)
    return H_MSG_FAIL;
  domain = HtsRegionAlloc((size_t)height);
  if (domain == NULL)
    return H_MSG_FAIL;
  for (r = 0; r < height; r++)
    if (HtsRegionAddRun(domain, r, 0, width - 1) != H_MSG_OK)
      return H_MSG_FAIL;
  if (DBStoreRegion(proc_handle, domain, &region_key) != H_MSG_OK)
    return H_MSG_FAIL;
  return DBObjectSetRegion(proc_handle, key, region_key);
}

/* -------------------------------------------------------------- tuples */

Herror HPPutElem(Hproc_handle proc_handle, int par, void const* elem,
                 INT4_8 num, int type)
{
  if (par < 1 || num < 0)
    return H_MSG_FAIL;
  switch (type)
  {
    case LONG_PAR:
      return HtsOutLongs(proc_handle, par - 1, (INT4_8 const*)elem, num);
    case DOUBLE_PAR:
      return HtsOutDoubles(proc_handle, par - 1, (double const*)elem, num);
    case STRING_PAR:
      return HtsOutStrings(proc_handle, par - 1,
                           (char const* const*)elem, num);
    default:
      return H_MSG_FAIL;
  }
}

Herror HPGetPElemL(Hproc_handle proc_handle, int par, int convert,
                   INT4_8 const* H_RESTRICT* elem, INT4_8* num)
{
  HProcParam* slot = HtsInCtrl(proc_handle, par - 1);
  INT4_8*     converted;
  INT4_8      i;

  (void)convert;
  if (slot == NULL)
    return 0x899;
  if (elem == NULL || num == NULL)
    return H_MSG_FAIL;
  *elem = NULL;
  *num  = slot->num;
  /* empty tuple: every element read answers 0 elements (see HPGetPElemD). */
  if (slot->num == 0)
    return H_MSG_OK;
  if (slot->type == HPROC_PARAM_TYPE_LONG)
  {
    *elem = slot->capacity == 0 ? &slot->value.l : slot->elem.l;
    return H_MSG_OK;
  }
  if (slot->type != HPROC_PARAM_TYPE_DOUBLE &&
      slot->type != HPROC_PARAM_TYPE_MIXED)
    return par + 0x4b0;
  converted = (INT4_8*)malloc((size_t)slot->num * sizeof(INT4_8));
  if (converted == NULL)
    return H_MSG_FAIL;
  for (i = 0; i < slot->num; i++)
  {
    if (slot->type == HPROC_PARAM_TYPE_DOUBLE)
      converted[i] = (INT4_8)(slot->capacity == 0 ? slot->value.d
                                                  : slot->elem.d[i]);
    else
    {
      Hcpar const* value = (Hcpar const*)slot->elem.p + i;
      if (value->type == LONG_PAR)
        converted[i] = value->par.l;
      else if (value->type == DOUBLE_PAR)
        converted[i] = (INT4_8)value->par.d;
      else
      {
        free(converted);
        return par + 0x4b0;
      }
    }
  }
  *elem = converted;
  return H_MSG_OK;
}

Herror HPGetPElemS(Hproc_handle proc_handle, int par, int convert,
                   char const* const* H_RESTRICT* elem, INT4_8* num)
{
  HProcParam* slot = HtsInCtrl(proc_handle, par - 1);
  INT4_8      i;

  (void)convert;
  if (slot == NULL)
    return 0x899;
  if (elem == NULL || num == NULL)
    return H_MSG_FAIL;
  *elem = NULL;
  *num  = slot->num;
  if (slot->num == 0)
    return H_MSG_OK;
  if (slot->type != HPROC_PARAM_TYPE_STRING &&
      slot->type != HPROC_PARAM_TYPE_MIXED)
    return par + 0x4b0;
  {
    char** out = (char**)malloc((size_t)slot->num * sizeof(char*));
    if (out == NULL)
      return H_MSG_FAIL;
    for (i = 0; i < slot->num; i++)
    {
      if (slot->type == HPROC_PARAM_TYPE_STRING)
        out[i] = slot->capacity == 0 ? slot->value.s : slot->elem.s[i];
      else
      {
        Hcpar const* value = (Hcpar const*)slot->elem.p + i;
        if (value->type != STRING_PAR)
        {
          free(out);
          return par + 0x4b0;
        }
        out[i] = value->par.s;
      }
    }
    *elem = out;
  }
  return H_MSG_OK;
}

Herror HPNumOfChannels(Hproc_handle proc_handle, int one, INT4_8 obj_num,
                       int* num)
{
  Hkey  handle;
  Hkey  region = NULL;
  Hkey* images = NULL;
  int   n      = 0;

  (void)one;
  if (num == NULL)
    return H_MSG_FAIL;
  *num = 0;
  handle = HProcInObjHandle(((HProcInstance*)proc_handle)->ctx, (int)obj_num);
  if (handle == NULL)
    return H_MSG_FAIL;
  if (DBFetchObject(proc_handle, handle, &region, &images, &n) != H_MSG_OK)
    return H_MSG_FAIL;
  *num = n;
  return H_MSG_OK;
}

/* ----------------------------------------------------------- err text */

/* 按线程保存最近一次 HSetErrText：HDevelop 的 par_start 会在不同线程里同时跑
   算子，全局缓冲会被另一条线程覆盖，报出来的原因对不上。HLibExport 让运行时
   的引擎（litedevengine）也能读到它——扩展包算子失败时，这是唯一还活着的
   原因文本（proc 槽位在 HcPostCall 时已经没了）。 */
static thread_local char g_err_text[512];

HLibExport char const* HtsExtLastErrText(void)
{
  return g_err_text;
}

Herror IOSpyElem(Hproc_handle proc_handle, int par, void const* elem,
                 INT4_8 num, int type, bool input)
{
  (void)proc_handle;
  (void)par;
  (void)elem;
  (void)num;
  (void)type;
  (void)input;
  return H_MSG_OK;
}

} /* extern "C" */

/* Defined with C++ linkage to match include/hlib/HError.h. */
Herror HSetErrText(char* text)
{
  if (text == NULL)
    g_err_text[0] = (char)0;
  else
  {
    strncpy(g_err_text, text, sizeof g_err_text - 1);
    g_err_text[sizeof g_err_text - 1] = (char)0;
  }
  return H_MSG_OK;
}
