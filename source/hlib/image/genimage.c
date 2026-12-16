/*****************************************************************************
 * genimage.c -- image creation operators
 *****************************************************************************
 *
 * gen_image_const (operator 607, RVA 0x229bd80)
 *
 *   Type    control parameter 0 (a string, one element)  @0x18229bdd6
 *           a wrong element count reports 1401 (0x579)  @0x18229bdf1
 *   Width   control parameter 1                          @0x18229be76
 *           must satisfy 1 <= value <= 0x7fff            @0x18229bebd
 *   Height  control parameter 2                          @0x18229befc
 *           same range check
 *   @0x18229bf5e  call 0x1807e2500(string) -> image kind
 *   @0x18229bf6e  the kind is validated before the image is allocated
 *
 * HalconLite maps the documented type names (byte/int1/int2/uint2/int4/int8/
 * real/direction/cyclic/complex) onto the image kinds and builds the image
 * together with a full-image domain region.
 *
 *****************************************************************************/

#include <stdlib.h>

#include "Halcon.h"
#include "hlib/DBNew.h"

#include "objparam.h"
#include "imgbase.h"
/* HtsInCtrl returns a pointer: without this declaration the compiler falls
   back to the C "implicit int" rule, truncating the pointer to 32 bits. On a
   process whose heap lives above 4 GB that turns into an access violation
   inside HtsElemString (symptom: crash at gen_image1). */
#include "tuple_op.h"

#define HERRLITE_WRONG_TYPE_COUNT 1401 /* 0x579 */
#define HERRLITE_BAD_SIZE         1302 /* 0x516 */
#define HERRLITE_MAX_DIM          0x7fff

static HProcParam* HtsInCtrlSlot(HProcContext* ctx, int par)
{
  HProcParam** arr = (HProcParam**)*(void**)((void*)((unsigned char*)ctx +
                                                    HPROC_CTX_IN_CTRL_BASE));
  return arr != NULL ? arr[par] : NULL;
}

/* Read one integer sized control parameter, accepting LONG and DOUBLE. */
static bool HtsReadInt(HProcParam const* slot, INT4_8* value)
{
  if (slot == NULL || slot->num != 1)
    return false;
  if (slot->type == HPROC_PARAM_TYPE_LONG)
  {
    *value = slot->elem.l[0];
    return true;
  }
  if (slot->type == HPROC_PARAM_TYPE_DOUBLE)
  {
    *value = (INT4_8)slot->elem.d[0];
    return true;
  }
  return false;
}

/* Build the full-image domain: one run per row. */
static Hrlregion* HtsFullDomain(int width, int height)
{
  Hrlregion* region = HtsRegionAlloc((size_t)height);
  int        r;

  if (region == NULL)
    return NULL;
  for (r = 0; r < height; r++)
  {
    if (HtsRegionAddRun(region, r, 0, width - 1) != H_MSG_OK)
    {
      free(region);
      return NULL;
    }
  }
  return region;
}

static Herror HtsGenImageConst(Hproc_handle ph)
{
  Hcpar type_name;
  Hcpar width;
  Hcpar height;
  int kind;
  Himage* image;
  Hrlregion* domain;
  Herror err;

  HAllocStringMem(ph, 64);
  HGetSPar(ph, 1, STRING_PAR, &type_name, 1);
  HGetSPar(ph, 2, LONG_PAR, &width, 1);
  HGetSPar(ph, 3, LONG_PAR, &height, 1);
  if (width.par.l < 1 || width.par.l > HERRLITE_MAX_DIM ||
      height.par.l < 1 || height.par.l > HERRLITE_MAX_DIM)
    return H_MSG_FAIL;
  kind = HtsImageKindFromName(type_name.par.s);
  if (kind == 0)
    return H_MSG_FAIL;
  image = HtsImageAlloc(kind, (int)width.par.l, (int)height.par.l);
  if (image == NULL)
    return H_MSG_FAIL;
  domain = HtsFullDomain((int)width.par.l, (int)height.par.l);
  if (domain == NULL)
  {
    HtsImageFree(image);
    return H_MSG_FAIL;
  }
  err = HProcSetOutObjImage(ph, 1, image, domain);
  if (err != H_MSG_OK)
  {
    HtsImageFree(image);
    free(domain);
  }
  return err;
}

void HtsOpGenImageConst(Hproc_handle ph) { HProcFail(ph, HtsGenImageConst(ph)); }

/* gen_image1 / gen_image3 (opid 606 / 605) -- build an image from raw pixel
 * pointers the caller supplies as control values (the C++ binding passes the
 * address of a cv::Mat buffer). The pixels are COPIED, so the caller may free
 * its buffer right after the call; gen_image1_extern / gen_image3_extern are
 * the no-copy variants and stay unimplemented.
 *
 * Control order: Type, Width, Height, PixelPointer[, PixelPointerGreen,
 * PixelPointerBlue] -- the same order the published signature lists. */
static Herror HtsGenImageFromPointers(Hproc_handle ph, int channels)
{
  HProcParam* type_slot = HtsInCtrl(ph, 0);
  HProcParam* w_slot    = HtsInCtrl(ph, 1);
  HProcParam* h_slot    = HtsInCtrl(ph, 2);
  char const* type_name;
  INT4_8      w;
  INT4_8      h;
  int         kind;
  size_t      pix;
  size_t      bytes;
  Himage*     out[3] = {NULL, NULL, NULL};
  Hrlregion*  domain;
  int         c;

  if (type_slot == NULL || w_slot == NULL || h_slot == NULL)
    return 1201;
  type_name = HtsElemString(type_slot, 0);
  w         = HtsElemLong(w_slot, 0);
  h         = HtsElemLong(h_slot, 0);
  if (type_name == NULL || w < 1 || w > HERRLITE_MAX_DIM || h < 1 ||
      h > HERRLITE_MAX_DIM)
    return 1201;
  kind = HtsImageKindFromName(type_name);
  if (kind == 0)
    return 1201;
  pix   = HtsImagePixelSize(kind);
  bytes = (size_t)w * (size_t)h * pix;
  if (bytes == 0)
    return 1201;
  for (c = 0; c < channels; c++)
  {
    HProcParam* p_slot = HtsInCtrl(ph, 3 + c);
    INT4_8      addr;
    void*       src;

    if (p_slot == NULL)
      goto fail;
    addr = HtsElemLong(p_slot, 0);
    if (addr == 0)
      goto fail;
    src = (void*)(intptr_t)addr;
    out[c] = HtsImageAlloc(kind, (int)w, (int)h);
    if (out[c] == NULL)
      goto fail;
    memcpy((void*)out[c]->pixel.b, src, bytes);
  }
  domain = HtsFullDomain((int)w, (int)h);
  if (domain == NULL)
    goto fail;
  if (HProcSetOutObjImageChannels(ph, 1, out, channels, domain) != H_MSG_OK)
  {
    free(domain);
    goto fail;
  }
  return H_MSG_OK;
fail:
  for (c = 0; c < channels; c++)
    if (out[c] != NULL)
      HtsImageFree(out[c]);
  return H_MSG_FAIL;
}

void HtsOpGenImage1(Hproc_handle ph)
{
  HProcFail(ph, HtsGenImageFromPointers(ph, 1));
}

void HtsOpGenImage3(Hproc_handle ph)
{
  HProcFail(ph, HtsGenImageFromPointers(ph, 3));
}
