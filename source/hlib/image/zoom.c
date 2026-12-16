/*****************************************************************************
 * zoom.c -- geometric image resampling (zoom_image_factor)
 *****************************************************************************
 *
 * Recovered from the shipped runtime by feeding a 6x5 ramp image
 * (Image[r][c] = 10*r + c) through it and reading every output pixel back
 * (tests/hdev/zoom.hdev):
 *
 *   output size   floor(in_size * factor + 0.5)
 *                 6x5 with factor 0.5 answers 3x3, i.e. the height rounds up
 *                 from 2.5, and 6x5 with factor 2 answers 12x10
 *
 *   nearest       src = floor(dst * in_size / out_size)
 *                 shrinking the height 5 -> 3 maps rows 0,1,2 to 0,1,3
 *                 (5/3 = 1.667, so row 2 lands on 3, not on 2), and doubling
 *                 answers Out[2r][2c] = Image[r][c]
 *
 *   bilinear      srcf = (dst + 0.5) * in_size / out_size - 0.5
 *                 the usual pixel-centre mapping; doubling samples column 2,4,6,8
 *                 at 0.75,1.75,2.75,3.75 which the shipped runtime prints as
 *                 12,18,24,31 for this ramp, i.e. 11.875,18.125,24.375,30.625
 *                 ROUNDED, not truncated -- HtsImageSetPixel truncates, so the
 *                 rounding has to happen here for the integer pixel kinds
 *
 *****************************************************************************/

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"
#include "hlib/DBNew.h"

#include "objparam.h"
#include "imgbase.h"

#include "tuple_op.h"

extern HProcParam* HtsInCtrlSlotOf(HProcContext* ctx, int par);

/* Build the full-image domain: one run per row (same body as genimage.c). */
static Hrlregion* HtsZoomFullDomain(int width, int height)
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

/* The integer pixel kinds need the interpolated value rounded before the
   narrowing store, because HtsImageSetPixel casts (truncates).  The rounding is
   rint, i.e. ties-to-even, not floor(v + 0.5): shrinking 6x5 with factor 0.5
   samples the middle output pixel at an exact 22.5 and the shipped runtime
   answers 22, while floor(22.5 + 0.5) would give 23.  Every non-tie case agrees
   either way (11.875 -> 12, 18.125 -> 18, 19.25 -> 19, 30.625 -> 31). */
static double HtsZoomStoreValue(int kind, double v)
{
  switch (kind)
  {
  case FLOAT_IMAGE:
    return v;
  default:
    return rint(v);
  }
}

static double HtsZoomSampleBilinear(Himage const* im, double r, double c)
{
  int    r0;
  int    c0;
  int    r1;
  int    c1;
  double fr;
  double fc;
  double v00;
  double v01;
  double v10;
  double v11;

  if (r < 0.0)
    r = 0.0;
  if (c < 0.0)
    c = 0.0;
  if (r > (double)(im->height - 1))
    r = (double)(im->height - 1);
  if (c > (double)(im->width - 1))
    c = (double)(im->width - 1);
  r0 = (int)floor(r);
  c0 = (int)floor(c);
  fr = r - (double)r0;
  fc = c - (double)c0;
  r1 = (r0 + 1 <= im->height - 1) ? r0 + 1 : r0;
  c1 = (c0 + 1 <= im->width - 1) ? c0 + 1 : c0;
  v00 = HtsImageGetPixel(im, r0, c0);
  v01 = HtsImageGetPixel(im, r0, c1);
  v10 = HtsImageGetPixel(im, r1, c0);
  v11 = HtsImageGetPixel(im, r1, c1);
  return (1.0 - fr) * (1.0 - fc) * v00 + (1.0 - fr) * fc * v01 +
         fr * (1.0 - fc) * v10 + fr * fc * v11;
}

/* Shared body of zoom_image_factor @1618 and zoom_image_size @1619: the only
   difference is how the output size is chosen. */
static void HtsZoomRun(Hproc_handle proc_handle, int ow, int oh, int bilinear)
{
  Himage*    in;
  Himage*    out;
  Hrlregion* domain;
  int        r;
  int        c;

  in = HProcInObjImage(proc_handle, 1);
  if (in == NULL)
    return;
  if (in->kind == 0 || HtsImagePixelSize(in->kind) == 0)
    return;
  if (ow < 1 || oh < 1)
    return;
  out = HtsImageAlloc(in->kind, ow, oh);
  if (out == NULL)
    return;
  for (r = 0; r < oh; r++)
  {
    for (c = 0; c < ow; c++)
    {
      double v;

      if (bilinear)
      {
        double const sr = (r + 0.5) * (double)in->height / (double)oh - 0.5;
        double const sc = (c + 0.5) * (double)in->width / (double)ow - 0.5;

        v = HtsZoomSampleBilinear(in, sr, sc);
      }
      else
      {
        int const sr = (int)((double)r * (double)in->height / (double)oh);
        int const sc = (int)((double)c * (double)in->width / (double)ow);

        v = HtsImageGetPixel(in, sr, sc);
      }
      HtsImageSetPixel(out, r, c, HtsZoomStoreValue(out->kind, v));
    }
  }
  domain = HtsZoomFullDomain(ow, oh);
  if (domain == NULL)
  {
    HtsImageFree(out);
    return;
  }
  if (HProcSetOutObjImage(proc_handle, 1, out, domain) != H_MSG_OK)
  {
    HtsImageFree(out);
    free(domain);
  }
}

/* zoom_image_size @1619 -- same sampling, explicit output size.  Measured
   identical to zoom_image_factor at the matching factor (tests/hdev/zoom_size.hdev). */
void HtsOpZoomImageSize(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    wslot = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    hslot = HtsInCtrlSlotOf(ctx, 1);
  HProcParam*    islot = HtsInCtrlSlotOf(ctx, 2);
  char const*    interp;

  if (wslot == NULL || hslot == NULL || islot == NULL)
    return;
  interp = HtsElemString(islot, 0);
  if (interp == NULL)
    return;
  HtsZoomRun(proc_handle, (int)HtsElemDouble(wslot, 0),
             (int)HtsElemDouble(hslot, 0), strcmp(interp, "bilinear") == 0);
}

/* zoom_image_factor @1618 */
void HtsOpZoomImageFactor(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    wslot = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    hslot = HtsInCtrlSlotOf(ctx, 1);
  HProcParam*    islot = HtsInCtrlSlotOf(ctx, 2);
  Himage*        in;
  Himage*        out;
  Hrlregion*     domain;
  char const*    interp;
  double         fw;
  double         fh;
  int            ow;
  int            oh;
  int            r;
  int            c;
  int            bilinear;

  in = HProcInObjImage(proc_handle, 1);
  if (in == NULL || wslot == NULL || hslot == NULL || islot == NULL)
    return;
  if (in->kind == 0 || HtsImagePixelSize(in->kind) == 0)
    return;
  fw = HtsElemDouble(wslot, 0);
  fh = HtsElemDouble(hslot, 0);
  if (!(fw > 0.0) || !(fh > 0.0))
    return;
  interp = HtsElemString(islot, 0);
  if (interp == NULL)
    return;
  bilinear = (strcmp(interp, "bilinear") == 0);

  ow = (int)floor((double)in->width * fw + 0.5);
  oh = (int)floor((double)in->height * fh + 0.5);
  if (ow < 1)
    ow = 1;
  if (oh < 1)
    oh = 1;
  out = HtsImageAlloc(in->kind, ow, oh);
  if (out == NULL)
    return;

  for (r = 0; r < oh; r++)
  {
    for (c = 0; c < ow; c++)
    {
      double v;

      if (bilinear)
      {
        double const sr = (r + 0.5) * (double)in->height / (double)oh - 0.5;
        double const sc = (c + 0.5) * (double)in->width / (double)ow - 0.5;

        v = HtsZoomSampleBilinear(in, sr, sc);
      }
      else
      {
        int const sr = (int)((double)r * (double)in->height / (double)oh);
        int const sc = (int)((double)c * (double)in->width / (double)ow);

        v = HtsImageGetPixel(in, sr, sc);
      }
      HtsImageSetPixel(out, r, c, HtsZoomStoreValue(out->kind, v));
    }
  }

  domain = HtsZoomFullDomain(ow, oh);
  if (domain == NULL)
  {
    HtsImageFree(out);
    return;
  }
  if (HProcSetOutObjImage(proc_handle, 1, out, domain) != H_MSG_OK)
  {
    HtsImageFree(out);
    free(domain);
  }
}
