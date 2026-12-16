/*****************************************************************************
 * imgops.c -- image access operators (P4.2)
 *****************************************************************************
 *
 * Reference answers from the shipped runtime (tools/dump_image_ops.py and
 * build/probe_one_img.py), pattern = 4x3 byte image
 *   10 20 30 40 / 50 60 70 80 / 90 100 110 120
 *
 *   get_image_size(pattern)   -> i:4 i:3
 *   get_grayval(pattern,1,2)  -> 70
 *   set_grayval(1,2,77)       -> ok
 *
 *****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"
#include "hlib/DBNew.h"

#include "objparam.h"
#include "imgbase.h"
#include "tuple_op.h"

HProcParam* HtsInCtrlSlotOf(HProcContext* ctx, int par)
{
  HProcParam** arr = (HProcParam**)*(void**)(void*)((unsigned char*)ctx +
                                                    HPROC_CTX_IN_CTRL_BASE);
  return arr != NULL ? arr[par] : NULL;
}

static Herror HtsGetImageSize(Hproc_handle ph)
{
  INT4_8 count = HProcInObjComponentCount(ph, 1);
  INT4_8* width = NULL;
  INT4_8* height = NULL;
  INT4_8 i;
  Herror err = H_MSG_OK;

  if (count <= 0)
  {
    HProcSetOutCtrlLongs(ph, 0, NULL, 0);
    HProcSetOutCtrlLongs(ph, 1, NULL, 0);
    return H_MSG_OK;
  }
  width  = (INT4_8*)malloc((size_t)count * sizeof(*width));
  height = (INT4_8*)malloc((size_t)count * sizeof(*height));
  if (width == NULL || height == NULL)
    err = H_MSG_FAIL;
  for (i = 0; err == H_MSG_OK && i < count; i++)
  {
    Himage* image = NULL;

    err = HtsObjFirstImage(ph, 1, i, &image);
    if (err == H_MSG_OK)
    {
      width[i]  = (INT4_8)image->width;
      height[i] = (INT4_8)image->height;
    }
  }
  if (err == H_MSG_OK)
  {
    HProcSetOutCtrlLongs(ph, 0, width, (int)count);
    HProcSetOutCtrlLongs(ph, 1, height, (int)count);
  }
  free(width);
  free(height);
  return err;
}

static Herror HtsCopyImage(Hproc_handle ph)
{
  Himage* channels[16];
  Hrlregion* domain;
  Herror err;
  int nch = HProcInObjChannelCount(ph, 1);
  int i;

  if (nch <= 0 || nch > (int)(sizeof(channels) / sizeof(channels[0])))
    return H_MSG_FAIL;
  memset(channels, 0, sizeof(channels));
  for (i = 0; i < nch; ++i)
  {
    Himage* src = HProcInObjImageChannel(ph, 1, i);
    size_t bytes;

    if (src == NULL)
      break;
    bytes = HtsImagePixelSize(src->kind) * (size_t)src->width *
            (size_t)src->height;
    channels[i] = HtsImageAlloc(src->kind, (int)src->width, (int)src->height);
    if (channels[i] == NULL)
      break;
    memcpy(channels[i]->pixel.b, src->pixel.b, bytes);
  }
  if (i != nch)
  {
    for (i = 0; i < nch; ++i)
      HtsImageFree(channels[i]);
    return H_MSG_FAIL;
  }
  domain = HtsDomainCopy(HProcInObjRegion(ph, 1));
  if (domain == NULL)
  {
    for (i = 0; i < nch; ++i)
      HtsImageFree(channels[i]);
    return H_MSG_FAIL;
  }
  err = HProcSetOutObjImageChannels(ph, 1, channels, nch, domain);
  if (err != H_MSG_OK)
  {
    for (i = 0; i < nch; ++i)
      HtsImageFree(channels[i]);
    free(domain);
  }
  return err;
}

void HtsOpGetImageSize(Hproc_handle ph) { HProcFail(ph, HtsGetImageSize(ph)); }
void HtsOpCopyImage(Hproc_handle ph) { HProcFail(ph, HtsCopyImage(ph)); }

/* The integer image kinds. get_grayval answers an integer tuple for these and a
   real tuple for every other kind -- measured with tuple_is_int / tuple_is_real
   on the shipped runtime: byte, int4 and uint2 answer 1/0 while real answers
   0/1. Reporting everything as real (the earlier behaviour) passes a text-only
   comparison but breaks any C++ caller that asks for an integer element. */
static bool HtsImageKindIsInteger(int kind)
{
  switch (kind)
  {
    case BYTE_IMAGE:
    case INT1_IMAGE:
    case INT2_IMAGE:
    case UINT2_IMAGE:
    case INT4_IMAGE:
    case INT8_IMAGE:
      return true;
    default:
      return false;
  }
}

/* get_grayval(Image, Row, Column, Grayval) -- one output element per coordinate
   pair; the element type follows the image kind. */
/* get_grayval on a multichannel image answers one value per channel per
   coordinate, channels in order: compose3(R,G,B) with (11,22,33) at (1,2)
   gives [11,22,33] on the shipped runtime. */
void HtsOpGetGrayval(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    rows = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    cols = HtsInCtrlSlotOf(ctx, 1);
  Himage*        image;
  INT4_8         ncoord;
  INT4_8         nch;
  INT4_8         n;
  INT4_8         i;
  INT4_8         ch;
  bool           is_integer;

  if (rows == NULL || cols == NULL)
    return;
  image = HProcInObjImage(proc_handle, 1);
  if (image == NULL)
    return;
  ncoord = rows->num < cols->num ? rows->num : cols->num;
  if (ncoord <= 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  nch = HProcInObjChannelCount(proc_handle, 1);
  if (nch < 1)
    nch = 1;
  n = ncoord * nch;
  is_integer = HtsImageKindIsInteger(image->kind);
  for (i = 0; i < ncoord; i++)
  {
    INT4_8 r = HtsElemLong(rows, i);
    INT4_8 c = HtsElemLong(cols, i);

    if (r < 0 || c < 0 || r >= image->height || c >= image->width)
      return;
  }

  if (is_integer)
  {
    INT4_8* outi = (INT4_8*)malloc((size_t)n * sizeof(INT4_8));

    if (outi == NULL)
      return;
    for (i = 0; i < ncoord; i++)
      for (ch = 0; ch < nch; ch++)
      {
        Himage* chimg = nch == 1 ? image
                                 : HProcInObjImageChannel(proc_handle, 1, (int)ch);

        outi[i * nch + ch] =
            chimg == NULL ? 0
                          : (INT4_8)HtsImageGetPixel(chimg, (int)HtsElemLong(rows, i),
                                                     (int)HtsElemLong(cols, i));
      }
    HtsOutLongs(proc_handle, 0, outi, n);
    free(outi);
    return;
  }
  {
    double* out = (double*)malloc((size_t)n * sizeof(double));

    if (out == NULL)
      return;
    for (i = 0; i < ncoord; i++)
      for (ch = 0; ch < nch; ch++)
      {
        Himage* chimg = nch == 1 ? image
                                 : HProcInObjImageChannel(proc_handle, 1, (int)ch);

        out[i * nch + ch] =
            chimg == NULL ? 0.0
                          : HtsImageGetPixel(chimg, (int)HtsElemLong(rows, i),
                                             (int)HtsElemLong(cols, i));
      }
    HtsOutDoubles(proc_handle, 0, out, n);
    free(out);
  }
}

/* count_channels(Image : : : Channels)
 *
 * One answer per object: a tuple of three gray images answers [1,1,1], a tuple
 * of two three channel images answers [3,3] and an object without an image (a
 * region inside the tuple) counts as 0 -- all measured with bin/hrun.exe. */
void HtsOpCountChannels(Hproc_handle proc_handle)
{
  INT4_8  count = HProcInObjComponentCount(proc_handle, 1);
  INT4_8* nch = NULL;
  INT4_8  i;

  if (count <= 0)
    return;
  nch = (INT4_8*)calloc((size_t)count, sizeof(*nch));
  if (nch == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (i = 0; i < count; i++)
  {
    Hkey  obj = NULL;
    Hkey  region_id = NULL;
    Hkey* images = NULL;
    int   num = 0;

    if (HPGetObj(proc_handle, 1, i + 1, &obj) != H_MSG_OK || obj == NULL)
      continue;
    if (DBFetchObject(proc_handle, obj, &region_id, &images, &num) != H_MSG_OK)
      continue;
    nch[i] = (num > 0) ? (INT4_8)num : 0;
  }
  HtsOutLongs(proc_handle, 0, nch, count);
  free(nch);
}

/* set_grayval(Image, Row, Column, Grayval) -- writes in place, no output. */
void HtsOpSetGrayval(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    rows = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    cols = HtsInCtrlSlotOf(ctx, 1);
  HProcParam*    vals = HtsInCtrlSlotOf(ctx, 2);
  Himage*        image;
  INT4_8         nch;
  INT4_8         n;
  INT4_8         i;

  if (rows == NULL || cols == NULL || vals == NULL)
    return;
  image = HProcInObjImage(proc_handle, 1);
  nch = HProcInObjChannelCount(proc_handle, 1);
  if (image == NULL || nch < 1)
    return;
  n = rows->num < cols->num ? rows->num : cols->num;
  if (vals->num < n)
    n = vals->num;
  for (i = 0; i < n; i++)
  {
    INT4_8 r = HtsElemLong(rows, i);
    INT4_8 c = HtsElemLong(cols, i);
    INT4_8 channel;

    if (r < 0 || c < 0 || r >= image->height || c >= image->width)
      return;
    for (channel = 0; channel < nch; ++channel)
    {
      Himage* output = nch == 1 ? image
                                : HProcInObjImageChannel(proc_handle, 1, (int)channel);
      HtsImageSetPixel(output, (int)r, (int)c, HtsElemDouble(vals, i));
    }
  }
}

/* decompose3(MultiChannelImage : Image1, Image2, Image3 : : )
 *
 * Measured on brycecanyon1.png: the three channels come back as separate one
 * channel images of the same size, (0,0) reading 114 / 197 / 241, i.e. the RGB
 * triple of the source. Each output shares its channel and domain relations. */
void HtsOpDecompose3(Hproc_handle proc_handle)
{
  Hkey outs[3] = {NULL, NULL, NULL};
  int  nch = HProcInObjChannelCount(proc_handle, 1);
  int  k;

  if (nch != 3)
    return;
  for (k = 0; k < 3; k++)
  {
    if (HProcStoreObjImageChannel(proc_handle, 1, k, &outs[k]) != H_MSG_OK ||
        HProcSetOutObjHandle(proc_handle, 1 + k, outs[k]) != H_MSG_OK)
    {
      int i;

      if (outs[k] != NULL)
        DBObjectRelease(proc_handle, outs[k]);
      for (i = 0; i < k; i++)
        DBObjectRelease(proc_handle, outs[i]);
      HProcFail(proc_handle, H_MSG_FAIL);
      return;
    }
  }
}


/* compose3(Image1, Image2, Image3 : MultiChannelImage : : )
 *
 * The inverse of decompose3: three same-size single-channel images become the
 * red, green and blue relations of one three-channel object, and the domain of
 * the first input is kept (the shipped operator copies the first domain, which
 * is what a following reduce_domain / threshold expects). The DefectDetection
 * script calls it right before yolo_seg_detect, so a wrong channel order or a
 * lost domain shows up as a wrong inference result rather than an error. */
void HtsOpCompose3(Hproc_handle proc_handle)
{
  Himage*    src[3];
  Himage*    dst[3] = {NULL, NULL, NULL};
  Hrlregion* base;
  Hrlregion* dom;
  int        w;
  int        h;
  int        kind;
  size_t     bytes;
  INT4_8     i;
  int        k;

  for (k = 0; k < 3; k++)
  {
    src[k] = HProcInObjImage(proc_handle, 1 + k);
    if (src[k] == NULL || HProcInObjChannelCount(proc_handle, 1 + k) != 1)
    {
      HProcFail(proc_handle, 1201);
      return;
    }
  }
  w    = (int)src[0]->width;
  h    = (int)src[0]->height;
  kind = src[0]->kind;
  for (k = 1; k < 3; k++)
    if ((int)src[k]->width != w || (int)src[k]->height != h ||
        src[k]->kind != kind)
    {
      HProcFail(proc_handle, 1201);
      return;
    }
  bytes = (size_t)w * (size_t)h * HtsImagePixelSize(kind);
  for (k = 0; k < 3; k++)
  {
    dst[k] = HtsImageAlloc(kind, w, h);
    if (dst[k] == NULL)
    {
      int j;

      for (j = 0; j < k; j++)
        HtsImageFree(dst[j]);
      HProcFail(proc_handle, 7200);
      return;
    }
    memcpy((void*)dst[k]->pixel.b, (void const*)src[k]->pixel.b, bytes);
  }
  base = HProcInObjRegion(proc_handle, 1);
  dom  = HtsRegionAlloc(base != NULL && base->num > 0u ? (size_t)base->num
                                                        : (size_t)h);
  if (dom == NULL)
  {
    for (k = 0; k < 3; k++)
      HtsImageFree(dst[k]);
    HProcFail(proc_handle, 7200);
    return;
  }
  if (base != NULL && base->num > 0u)
  {
    for (i = 0; i < (INT4_8)base->num; i++)
      if (HtsRegionAddRun(dom, base->rl[i].l, base->rl[i].cb,
                          base->rl[i].ce) != H_MSG_OK)
      {
        int j;

        for (j = 0; j < 3; j++)
          HtsImageFree(dst[j]);
        free(dom);
        HProcFail(proc_handle, 7200);
        return;
      }
  }
  else
  {
    int r;

    for (r = 0; r < h; r++)
      if (HtsRegionAddRun(dom, r, 0, w - 1) != H_MSG_OK)
      {
        int j;

        for (j = 0; j < 3; j++)
          HtsImageFree(dst[j]);
        free(dom);
        HProcFail(proc_handle, 7200);
        return;
      }
  }
  if (HProcSetOutObjImageChannels(proc_handle, 1, dst, 3, dom) != H_MSG_OK)
  {
    for (k = 0; k < 3; k++)
      HtsImageFree(dst[k]);
    free(dom);
    HProcFail(proc_handle, 7200);
  }
}

/* scale_image(Image : ImageScaled : Mult, Add : )
 *
 * Measured on clips_0.png: 25*2+10 -> 60, 141*2+10 -> 255 (clamped),
 * 25*0.5+0 -> 13 and 25*1.0+2.7 -> 28, i.e. the value is rounded to the
 * nearest integer and clamped to the range of the pixel type. The output keeps
 * the input type ("byte" stays "byte"). */
void HtsOpScaleImage(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam*    mult_par = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    add_par  = HtsInCtrlSlotOf(p->ctx, 1);
  Himage*        src = HProcInObjImage(proc_handle, 1);
  Hrlregion*     domain = HProcInObjRegion(proc_handle, 1);
  Himage*        dst;
  double         mult = 1.0;
  double         addn = 0.0;
  double         lo;
  double         hi;
  INT4_8         row, col;

  if (src == NULL || domain == NULL)
    return;
  if (mult_par != NULL && mult_par->num >= 1)
    mult = HtsElemDouble(mult_par, 0);
  if (add_par != NULL && add_par->num >= 1)
    addn = HtsElemDouble(add_par, 0);

  switch (src->kind)
  {
    case BYTE_IMAGE:   lo = 0.0;    hi = 255.0;   break;
    case INT1_IMAGE:   lo = -128.0; hi = 127.0;   break;
    case UINT2_IMAGE:  lo = 0.0;    hi = 65535.0; break;
    case INT2_IMAGE:   lo = -32768.0; hi = 32767.0; break;
    case INT4_IMAGE:   lo = -2147483648.0; hi = 2147483647.0; break;
    default:           lo = -1e300; hi = 1e300;    break;
  }

  {
    Hrlregion* dom = HtsRegionAlloc((size_t)domain->num > 0u
                                        ? (size_t)domain->num
                                        : 1u);
    INT4_8     i;

    if (dom == NULL)
      return;
    for (i = 0; i < (INT4_8)domain->num; i++)
      if (HtsRegionAddRun(dom, domain->rl[i].l, domain->rl[i].cb,
                          domain->rl[i].ce) != H_MSG_OK)
      {
        free(dom);
        return;
      }
    dst = HtsImageAlloc(src->kind, src->width, src->height);
    if (dst == NULL)
    {
      free(dom);
      return;
    }
    for (row = 0; row < src->height; row++)
      for (col = 0; col < src->width; col++)
      {
        double v = HtsImageGetPixel(src, (int)row, (int)col) * mult + addn;

        v = floor(v + 0.5);
        if (v < lo)
          v = lo;
        if (v > hi)
          v = hi;
        HtsImageSetPixel(dst, (int)row, (int)col, v);
      }
    if (HProcSetOutObjImage(proc_handle, 1, dst, dom) != H_MSG_OK)
    {
      HtsImageFree(dst);
      free(dom);
    }
  }
}

/* sobel_amp(Image : EdgeAmplitude : FilterType, Size)

   Size 3 is measured exactly. With a single 100 in the centre of a 5x5 byte
   image the shipped runtime answers, around that centre:

     x   [[25, 0, -25], [50, 0, -50], [25, 0, -25]]      type int1
     y   [[25, 50, 25], [0, 0, 0], [-25, -50, -25]]       type int1

   which pins the kernels down to

     Kx = [[-1, 0, 1], [-2, 0, 2], [-1, 0, 1]] / 4
     Ky = [[-1, -2, -1], [0, 0, 0], [1, 2, 1]] / 4

   The /4 matters: the classical Sobel weights would answer 100 at the corner
   and the shipped runtime answers 25. `sum_abs` is |x| + |y| and `sum_sqrt` is
   sqrt(x*x + y*y) truncated, both typed byte; the four `thin_*` variants need
   the non-maximum suppression step and are not reproduced.

   The border ring is left at 0 (the shipped result shows zeros there), and
   Size values above 3 use smoothing-scaled kernels whose normalisation is not
   a simple multiple of /4, so they report 1303 instead of guessing. */
void HtsOpSobelAmp(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    type_slot = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    size_slot = HtsInCtrlSlotOf(ctx, 1);
  Himage*        src = HProcInObjImage(proc_handle, 1);
  Hrlregion*     domain = HProcInObjRegion(proc_handle, 1);
  Hrlregion*     dom;
  Himage*        dst;
  char const*    type;
  int            kind;
  INT4_8         size;
  int            height;
  int            width;
  int            r;
  int            c;

  static int const kx[3][3] = {{-1, 0, 1}, {-2, 0, 2}, {-1, 0, 1}};
  static int const ky[3][3] = {{-1, -2, -1}, {0, 0, 0}, {1, 2, 1}};

  if (src == NULL || domain == NULL || type_slot == NULL || size_slot == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  type = HtsElemString(type_slot, 0);
  size = HtsElemLong(size_slot, 0);
  if (type == NULL)
  {
    HProcFail(proc_handle, 1302);
    return;
  }
  if (size != 3)
  {
    HProcFail(proc_handle, 1303);
    return;
  }
  if (strcmp(type, "x") == 0 || strcmp(type, "y") == 0)
    kind = INT1_IMAGE;
  else if (strcmp(type, "sum_abs") == 0 || strcmp(type, "sum_sqrt") == 0)
    kind = BYTE_IMAGE;
  else
  {
    HProcFail(proc_handle, 1302);
    return;
  }

  dom = HtsDomainCopy(domain);
  if (dom == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  dst = HtsImageAlloc(kind, src->width, src->height);
  if (dst == NULL)
  {
    free(dom);
    HProcFail(proc_handle, 7200);
    return;
  }

  height = (int)src->height;
  width  = (int)src->width;
  for (r = 1; r < height - 1; r++)
    for (c = 1; c < width - 1; c++)
    {
      double gx = 0.0;
      double gy = 0.0;
      double v;
      int    i;
      int    j;

      for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
        {
          double px = HtsImageGetPixel(src, r - 1 + i, c - 1 + j);

          gx += px * kx[i][j];
          gy += px * ky[i][j];
        }
      gx /= 4.0;
      gy /= 4.0;

      if (strcmp(type, "x") == 0)
        v = gx;
      else if (strcmp(type, "y") == 0)
        v = gy;
      else if (strcmp(type, "sum_abs") == 0)
        v = fabs(gx) + fabs(gy);
      else
        v = floor(sqrt(gx * gx + gy * gy));

      if (kind == INT1_IMAGE)
      {
        /* Truncation towards zero, NOT rounding: measured on zeiss1, the y
           answer is 1 where the exact gradient is 1.5 and 5 where it is 5.5,
           while rounding would give 2 and 6 there. */
        v = (double)(INT4_8)v;
        if (v < -128.0)
          v = -128.0;
        if (v > 127.0)
          v = 127.0;
      }
      else
      {
        if (v < 0.0)
          v = 0.0;
        if (v > 255.0)
          v = 255.0;
      }
      HtsImageSetPixel(dst, r, c, v);
    }

  if (HProcSetOutObjImage(proc_handle, 1, dst, dom) != H_MSG_OK)
  {
    HtsImageFree(dst);
    free(dom);
  }
}

/* sub_image(Image1, Image2 : ImageSub : Mult, Add) -- (Image1 - Image2) * Mult
   + Add, rounded to the nearest integer and clamped to the range of the pixel
   type.  Measured with bin/hrun.exe on [11,21] against 10: Mult 0.5 gives
   [1,6] (0.5 rounds up), Mult 1.5 Add 0.4 gives [2,17] (1.9 and 16.9 round
   up), Mult 1.5 on [5,200] against 10 gives [0,255] (clamped, not wrapped). */
void HtsOpSubImage(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam*    mult_par = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    add_par = HtsInCtrlSlotOf(p->ctx, 1);
  Himage*        a = HProcInObjImage(proc_handle, 1);
  Himage*        b = HProcInObjImage(proc_handle, 2);
  Hrlregion*     domain = HProcInObjRegion(proc_handle, 1);
  Hrlregion*     dom;
  Himage*        dst;
  double         mult = 1.0;
  double         addn = 0.0;
  double         lo;
  double         hi;
  INT4_8         row;
  INT4_8         col;

  if (a == NULL || b == NULL || domain == NULL)
    return;
  if (a->width != b->width || a->height != b->height)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (mult_par != NULL && mult_par->num >= 1)
    mult = HtsElemDouble(mult_par, 0);
  if (add_par != NULL && add_par->num >= 1)
    addn = HtsElemDouble(add_par, 0);
  HtsKindRange(a->kind, &lo, &hi);
  dom = HtsDomainCopy(domain);
  if (dom == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  dst = HtsImageAlloc(a->kind, a->width, a->height);
  if (dst == NULL)
  {
    free(dom);
    HProcFail(proc_handle, 7200);
    return;
  }
  for (row = 0; row < a->height; row++)
    for (col = 0; col < a->width; col++)
    {
      double v = (HtsImageGetPixel(a, (int)row, (int)col) -
                  HtsImageGetPixel(b, (int)row, (int)col)) * mult + addn;

      /* Real images keep the exact float result (same measurement as
         add/mult/div_image); only integer kinds round and clamp. */
      if (a->kind != FLOAT_IMAGE)
      {
        v = floor(v + 0.5);
        if (v < lo)
          v = lo;
        if (v > hi)
          v = hi;
      }
      HtsImageSetPixel(dst, (int)row, (int)col, v);
    }
  if (HProcSetOutObjImage(proc_handle, 1, dst, dom) != H_MSG_OK)
  {
    HtsImageFree(dst);
    free(dom);
  }
}

/* Reflect an index that left 0..n-1 back into range without repeating the
   border pixel: -1 maps to 1, n maps to n-2.  mean_image needs this on the
   border and the shipped runtime was measured to do exactly that: on a 5x5
   image whose only non-zero column is column 0 (all 100), a 3x3 mean answers
   33 at (0,0), which is 300/9 -- the mirror image, not the 66 a replicated
   border would give and not the 50 a partial average would give. */
static int HtsMirrorIndex(int i, int n)
{
  if (n <= 1)
    return 0;
  while (i < 0 || i >= n)
  {
    if (i < 0)
      i = -i;
    if (i >= n)
      i = 2 * n - 2 - i;
  }
  return i;
}

/* mean_image(Image : ImageMean : MaskWidth, MaskHeight) */
/* median_image(Image : ImageMedian : MaskType, Radius, Margin) -- opid 1407,
   signature "IOiii". process in test_jit_speedup.hdev filters with a circle of
   radius 30, so a byte image needs 256 histogram bins rather than a sort per
   pixel: 442368 pixels times ~2827 window taps is 1.2 billion taps, and sorting
   each window would dominate the run.
   Both mask types and the mirrored margin are honoured; 'square' uses the
   radius as a half width, which is what the shipped runtime does. */
/* qsort for the fall back path of median_image: an insertion sort over a
   window of 2827 values is 4 million comparisons per pixel. */
static int HtsCmpDouble(void const* a, void const* b)
{
  double x = *(double const*)a;
  double y = *(double const*)b;

  return (x < y) ? -1 : ((x > y) ? 1 : 0);
}

static void HtsSortDoubles(double* v, INT4_8 n)
{
  qsort(v, (size_t)n, sizeof(double), HtsCmpDouble);
}

/* Sliding histogram median over the whole image, for the kinds whose pixel
   range fits a histogram (byte and uint2).
 *
 * The previous form rebuilt the histogram of the whole window per pixel, which
 * is 442368 * 2827 taps for the circle of radius 30 that test_jit_speedup.hdev
 * uses, and the non byte kinds even sorted every window with an insertion sort.
 *
 * Moving the window one column to the right only drops the pixels at dx =
 * -radius and adds the ones at dx = +radius, and for a circle those are two
 * single pixels (the left and right tip of the disc). The histogram is updated
 * in place and the median is tracked by keeping the count of pixels below the
 * current median bin, so a step costs O(1) instead of O(window).
 *
 * The mirrored margin keeps the window size constant, so the rank of the median
 * never changes. */
static int HtsMedianSlide(uint16_t const* src16, uint8_t const* src8,
                          int bpp, uint16_t* dst16, uint8_t* dst8, int width,
                          int height, int radius, int circle)
{
  int      r2    = radius * radius;
  int      nbins = (bpp == 2) ? 65536 : 256;
  int*     hist;
  int*     colmap;
  int*     rowmap;
  int      count = 0;
  int      target;
  int      below;
  int      median;
  int      row;
  int      col;
  int      dy;

  hist   = (int*)calloc((size_t)nbins, sizeof(int));
  colmap = (int*)malloc((size_t)(width + 2 * radius + 2) * sizeof(int));
  rowmap = (int*)malloc((size_t)(height + 2 * radius + 2) * sizeof(int));
  if (hist == NULL || colmap == NULL || rowmap == NULL)
  {
    free(hist);
    free(colmap);
    free(rowmap);
    return 0;
  }
  for (col = 0; col < width + 2 * radius + 2; col++)
    colmap[col] = HtsMirrorIndex(col - radius, width);
  for (row = 0; row < height + 2 * radius + 2; row++)
    rowmap[row] = HtsMirrorIndex(row - radius, height);
  for (dy = -radius; dy <= radius; dy++)
  {
    int dx;

    for (dx = -radius; dx <= radius; dx++)
    {
      if (circle && (dx * dx + dy * dy) > r2)
        continue;
      count++;
    }
  }
  if (count < 1)
  {
    free(hist);
    free(colmap);
    free(rowmap);
    return 0;
  }
  target = (count + 1) / 2;

#define HTS_MED_GET(x, y)                                                     \
  ((bpp == 2) ? (int)src16[(size_t)(y) * (size_t)width + (size_t)(x)]         \
              : (int)src8[(size_t)(y) * (size_t)width + (size_t)(x)])
#define HTS_MED_PUT(x, v)                                                     \
  do                                                                          \
  {                                                                           \
    if (bpp == 2)                                                             \
      dst16[(size_t)row * (size_t)width + (size_t)(x)] = (uint16_t)(v);        \
    else                                                                      \
      dst8[(size_t)row * (size_t)width + (size_t)(x)] = (uint8_t)(v);          \
  } while (0)

  for (row = 0; row < height; row++)
  {
    int dx;

    memset(hist, 0, (size_t)nbins * sizeof(int));
    for (dy = -radius; dy <= radius; dy++)
    {
      int y = rowmap[row + radius + dy];

      for (dx = -radius; dx <= radius; dx++)
      {
        if (circle && (dx * dx + dy * dy) > r2)
          continue;
        hist[HTS_MED_GET(colmap[radius + dx], y)]++;
      }
    }
    below  = 0;
    median = 0;
    while (median < nbins - 1 && below + hist[median] < target)
    {
      below += hist[median];
      median++;
    }
    HTS_MED_PUT(0, median);

    for (col = 1; col < width; col++)
    {
      int xout = colmap[col - 1];             /* dx = -radius of the old window */
      int xin  = colmap[col + 2 * radius];    /* dx = +radius of the new window  */

      for (dy = -radius; dy <= radius; dy++)
      {
        int y;
        int v;

        if (circle && (radius * radius + dy * dy) > r2)
          continue;
        y = rowmap[row + radius + dy];
        v = HTS_MED_GET(xout, y);
        hist[v]--;
        if (v < median)
          below--;
        v = HTS_MED_GET(xin, y);
        hist[v]++;
        if (v < median)
          below++;
      }
      while (below + hist[median] < target)
      {
        below += hist[median];
        median++;
      }
      while (below >= target && median > 0)
      {
        median--;
        below -= hist[median];
      }
      HTS_MED_PUT(col, median);
    }
  }
#undef HTS_MED_GET
#undef HTS_MED_PUT
  free(hist);
  free(colmap);
  free(rowmap);
  return 1;
}

void HtsOpMedianImage(Hproc_handle proc_handle)
{
  HProcInstance* p        = (HProcInstance*)proc_handle;
  HProcParam*    type_par = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    rad_par  = HtsInCtrlSlotOf(p->ctx, 1);
  Himage*        src      = HProcInObjImage(proc_handle, 1);
  Hrlregion*     domain   = HProcInObjRegion(proc_handle, 1);
  Hrlregion*     dom;
  Himage*        dst;
  INT4_8         radius;
  int            circle = 1;
  INT4_8         row;
  INT4_8         col;
  int            width;
  int            height;

  if (src == NULL || domain == NULL || rad_par == NULL)
    return;
  radius = (INT4_8)floor(HtsElemDouble(rad_par, 0) + 0.5);
  if (radius < 1)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  if (type_par != NULL && HtsElemIsString(type_par, 0))
  {
    char const* t = HtsElemString(type_par, 0);

    if (t != NULL && _stricmp(t, "square") == 0)
      circle = 0;
  }
  dom = HtsDomainCopy(domain);
  if (dom == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  dst = HtsImageAlloc(src->kind, src->width, src->height);
  if (dst == NULL)
  {
    free(dom);
    HProcFail(proc_handle, 7200);
    return;
  }
  width  = (int)src->width;
  height = (int)src->height;

  /* byte and uint2 images fit a histogram. uint2 needs the sliding form just as
     much as byte does: test_jit_speedup.hdev filters a uint2 image with a circle
     of radius 30, and the sorting fall back below cannot finish that in
     reasonable time. */
  if (src->kind == BYTE_IMAGE || src->kind == UINT2_IMAGE)
  {
    int done;

    if (src->kind == BYTE_IMAGE)
      done = HtsMedianSlide(NULL, src->pixel.b, 1, NULL, dst->pixel.b, width,
                            height, (int)radius, circle);
    else
      done = HtsMedianSlide(src->pixel.u.p, NULL, 2, dst->pixel.u.p, NULL,
                            width, height, (int)radius, circle);
    if (done)
    {
      if (HProcSetOutObjImage(proc_handle, 1, dst, dom) != H_MSG_OK)
      {
        HtsImageFree(dst);
        HProcFail(proc_handle, H_MSG_FAIL);
      }
      return;
    }
  }
  {
    /* Non byte images collect the window and sort it. The corpus only drives
       byte images through this operator, so the straightforward form is enough
       and it stays correct for the other kinds. */
    INT4_8 const maxwin = (2 * radius + 1) * (2 * radius + 1);
    double*      win    = (double*)malloc((size_t)maxwin * sizeof(double));

    for (row = 0; win != NULL && row < src->height; row++)
      for (col = 0; col < src->width; col++)
      {
        INT4_8 n  = 0;
        INT4_8 dy;
        INT4_8 dx;

        for (dy = -radius; dy <= radius; dy++)
          for (dx = -radius; dx <= radius; dx++)
          {
            if (circle && (dx * dx + dy * dy) > radius * radius)
              continue;
            if (n < maxwin)
              win[n] = HtsImageGetPixel(
                  src, HtsMirrorIndex((int)(row + dy), height),
                  HtsMirrorIndex((int)(col + dx), width));
            n++;
          }
        if (n > maxwin)
          n = maxwin;
        if (n > 0)
        {
          HtsSortDoubles(win, n);
          HtsImageSetPixel(dst, (int)row, (int)col, win[n / 2]);
        }
      }
    free(win);
  }
  if (HProcSetOutObjImage(proc_handle, 1, dst, dom) != H_MSG_OK)
  {
    HtsImageFree(dst);
    HProcFail(proc_handle, H_MSG_FAIL);
  }
}

static int HtsEmphasizeChannel(Himage const* src, Himage* dst, int mw, int mh,
                               double factor)
{
  int      width = (int)src->width;
  int      height = (int)src->height;
  int      rw = mw / 2;
  int      rh = mh / 2;
  int      area = mw * mh;
  int      y;
  int      col;
  INT4_8*  rows = (INT4_8*)malloc((size_t)mh * (size_t)width * sizeof(INT4_8));
  INT4_8*  sums = (INT4_8*)calloc((size_t)width, sizeof(INT4_8));
  double   lo;
  double   hi;

  if (rows == NULL || sums == NULL)
  {
    free(rows);
    free(sums);
    return 0;
  }
  HtsKindRange(src->kind, &lo, &hi);
  for (y = -rh; y < height + rh; y++)
  {
    int      sy = HtsMirrorIndex(y, height);
    INT4_8*  row = rows + (size_t)(y + rh) % (size_t)mh * (size_t)width;
    INT4_8   sum = 0;
    int      dx;

    for (dx = -rw; dx <= rw; dx++)
      sum += (INT4_8)HtsImageGetPixel(src, sy, HtsMirrorIndex(dx, width));
    for (col = 0; col < width; col++)
    {
      INT4_8 previous = row[col];

      if (col > 0)
      {
        sum -= (INT4_8)HtsImageGetPixel(
            src, sy, HtsMirrorIndex(col - rw - 1, width));
        sum += (INT4_8)HtsImageGetPixel(
            src, sy, HtsMirrorIndex(col + rw, width));
      }
      row[col] = sum;
      if (y >= rh)
      {
        double pixel;
        double mean;
        double value;

        if (y > rh)
          sums[col] -= previous;
        sums[col] += sum;
        pixel = HtsImageGetPixel(src, y - rh, col);
        mean = floor((double)sums[col] / (double)area + 0.5);
        value = floor((pixel - mean) * factor + pixel + 0.5);
        if (value < lo)
          value = lo;
        if (value > hi)
          value = hi;
        HtsImageSetPixel(dst, y - rh, col, value);
      }
    }
  }
  free(rows);
  free(sums);
  return 1;
}

void HtsOpEmphasize(Hproc_handle proc_handle)
{
  HProcParam*  w_par = HtsInCtrlSlotOf(((HProcInstance*)proc_handle)->ctx, 0);
  HProcParam*  h_par = HtsInCtrlSlotOf(((HProcInstance*)proc_handle)->ctx, 1);
  HProcParam*  f_par = HtsInCtrlSlotOf(((HProcInstance*)proc_handle)->ctx, 2);
  INT4_8       channels = HProcInObjChannelCount(proc_handle, 1);
  INT4_8       channel;
  Hrlregion*   domain = HProcInObjRegion(proc_handle, 1);
  Hrlregion*   dom;
  INT4_8       mw;
  INT4_8       mh;
  double       factor;

  if (channels < 1 || domain == NULL || w_par == NULL || h_par == NULL ||
      f_par == NULL)
    return;
  mw = (INT4_8)floor(HtsElemDouble(w_par, 0) + 0.5);
  mh = (INT4_8)floor(HtsElemDouble(h_par, 0) + 0.5);
  factor = HtsElemDouble(f_par, 0);
  if (mw < 1 || mh < 1)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  dom = HtsDomainCopy(domain);
  if (dom == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (channel = 0; channel < channels; channel++)
  {
    Himage* src = channels == 1 ? HProcInObjImage(proc_handle, 1)
                                : HProcInObjImageChannel(proc_handle, 1, (int)channel);
    Himage* dst;

    if (src == NULL)
      break;
    dst = HtsImageAlloc(src->kind, (int)src->width, (int)src->height);
    if (dst == NULL || !HtsEmphasizeChannel(src, dst, (int)mw, (int)mh, factor))
    {
      HtsImageFree(dst);
      break;
    }
    if (HProcSetOutObjImage(proc_handle, 1, dst, dom) != H_MSG_OK)
    {
      HtsImageFree(dst);
      break;
    }
  }
  if (channel != channels)
  {
    free(dom);
    HProcFail(proc_handle, 7200);
  }
}

void HtsOpMeanImage(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam*    w_par = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    h_par = HtsInCtrlSlotOf(p->ctx, 1);
  Himage*        src = HProcInObjImage(proc_handle, 1);
  Hrlregion*     domain = HProcInObjRegion(proc_handle, 1);
  Hrlregion*     dom;
  Himage*        dst;
  INT4_8         mw;
  INT4_8         mh;
  double         lo;
  double         hi;
  INT4_8         row;
  INT4_8         col;

  if (src == NULL || domain == NULL || w_par == NULL || h_par == NULL)
    return;
  /* The mask sizes are real in the corpus: measure_lcd_cells calls
     mean_image (Image, ImageMean, 0.5, Height / 3).  They are rounded half up
     and the result must be at least 1 -- measured, 0.5 and 0.6 behave exactly
     like 1, 2.7 like 3, and 0.4 answers #1301. */
  mw = (INT4_8)floor(HtsElemDouble(w_par, 0) + 0.5);
  mh = (INT4_8)floor(HtsElemDouble(h_par, 0) + 0.5);
  if (mw < 1 || mh < 1)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  /* HCkFilterSize: width < (mw>>1)+1 or height < (mh>>1)+1 answers #3033
     "Filter size exceeds image size" (measured: 40x40 mask on a 17x13 image) */
  if (src->width < (mw >> 1) + 1 || src->height < (mh >> 1) + 1)
  {
    HProcFail(proc_handle, 3033);
    return;
  }
  HtsKindRange(src->kind, &lo, &hi);
  dom = HtsDomainCopy(domain);
  if (dom == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  dst = HtsImageAlloc(src->kind, src->width, src->height);
  if (dst == NULL)
  {
    free(dom);
    HProcFail(proc_handle, 7200);
    return;
  }
  /* Two-pass sliding-window box mean, O(W*H) instead of O(W*H*mw*mh): the
     naive double loop took 6.5 s of an 8 s script run on a 2528x2528 image
     with a 25x25 mask (HTS_OP_TIME profile), the shipped runtime answers the
     same call in a few tens of milliseconds.  Pass 1 slides the horizontal
     window along every row into a double buffer of raw sums, pass 2 keeps a
     per-column running sum over the pass-1 rows and divides once by the tap
     count, so an integer source stays an exact integer sum in double and the
     rounded result is bit-identical to the naive loop.
     The tap set is symmetric, [c - mw/2, c + mw/2] inclusive: an EVEN mask
     behaves like the next odd one (measured with bin/hrun.exe on
     [10,20,30,40,50,60]: mask 2 answers the mask-3 means [17,20,30,40,50,53],
     mask 4 the mask-5 ones), so the divisor is (2*(mw/2)+1)*(2*(mh/2)+1). */
  {
    INT4_8  w = src->width;
    INT4_8  h = src->height;
    INT4_8  mw_tap = 2 * (mw / 2) + 1;
    INT4_8  mh_tap = 2 * (mh / 2) + 1;
    double* tmp    = (double*)malloc((size_t)w * (size_t)h * sizeof(double));
    double* colsum = (double*)malloc((size_t)w * sizeof(double));
    bool    is_byte = src->kind == BYTE_IMAGE;
    unsigned char const* sp = is_byte ? src->pixel.b : NULL;

    if (tmp == NULL || colsum == NULL)
    {
      free(tmp);
      free(colsum);
      HtsImageFree(dst);
      free(dom);
      HProcFail(proc_handle, 7200);
      return;
    }

    /* pass 1: horizontal raw sums */
    for (row = 0; row < h; row++)
    {
      double sum = 0.0;
      INT4_8 dx;
      INT4_8 base = row * w;
      INT4_8 k0   = -mw / 2;

      for (dx = 0; dx < mw_tap; dx++)
      {
        int c = HtsMirrorIndex((int)(k0 + dx), (int)w);

        sum += is_byte ? (double)sp[base + c]
                       : HtsImageGetPixel(src, (int)row, c);
      }
      for (col = 0; col < w; col++)
      {
        int cout = HtsMirrorIndex((int)(col + k0), (int)w);
        int cin  = HtsMirrorIndex((int)(col + k0 + mw_tap), (int)w);

        tmp[base + col] = sum;
        sum += (is_byte ? (double)sp[base + cin] : HtsImageGetPixel(src, (int)row, cin)) -
               (is_byte ? (double)sp[base + cout] : HtsImageGetPixel(src, (int)row, cout));
      }
    }

    /* pass 2: vertical running sums over the pass-1 rows */
    for (col = 0; col < w; col++)
    {
      double sum = 0.0;
      INT4_8 dy;

      for (dy = 0; dy < mh_tap; dy++)
        sum += tmp[(INT4_8)HtsMirrorIndex((int)(dy - mh / 2), (int)h) * w + col];
      colsum[col] = sum;
    }
    for (row = 0; row < h; row++)
    {
      INT4_8 rout = (INT4_8)HtsMirrorIndex((int)(row - mh / 2), (int)h);
      INT4_8 rin  = (INT4_8)HtsMirrorIndex((int)(row + mh / 2 + 1), (int)h);

      for (col = 0; col < w; col++)
      {
        double v = colsum[col] / (double)(mw_tap * mh_tap);

        /* real images keep the fractional mean (same measurement as
           add/mult/sub/div_image); integer kinds round half up and clamp */
        if (src->kind != FLOAT_IMAGE)
        {
          v = floor(v + 0.5);
          if (v < lo)
            v = lo;
          if (v > hi)
            v = hi;
        }
        HtsImageSetPixel(dst, (int)row, (int)col, v);
      }
      for (col = 0; col < w; col++)
        colsum[col] += tmp[rin * w + col] - tmp[rout * w + col];
    }
    free(tmp);
    free(colsum);
  }
  if (HProcSetOutObjImage(proc_handle, 1, dst, dom) != H_MSG_OK)
  {
    HtsImageFree(dst);
    free(dom);
  }
}

/* Binary pointwise arithmetic shared by add/mult/div image: result is
   (a <op> b) * Mult + Add, rounded half up and clamped to the pixel type
   range, computed over the full image like sub_image. */
static void HtsOpArithImage(Hproc_handle proc_handle, char op)
{
  HProcInstance* p        = (HProcInstance*)proc_handle;
  HProcParam*    mult_par = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    add_par  = HtsInCtrlSlotOf(p->ctx, 1);
  Himage*        a        = HProcInObjImage(proc_handle, 1);
  Himage*        b        = HProcInObjImage(proc_handle, 2);
  Hrlregion*     domain   = HProcInObjRegion(proc_handle, 1);
  Hrlregion*     dom;
  Himage*        dst;
  double         mult = 1.0;
  double         addn = 0.0;
  double         lo;
  double         hi;
  INT4_8         row;
  INT4_8         col;

  if (a == NULL || b == NULL || domain == NULL)
    return;
  if (a->width != b->width || a->height != b->height)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (mult_par != NULL && mult_par->num >= 1)
    mult = HtsElemDouble(mult_par, 0);
  if (add_par != NULL && add_par->num >= 1)
    addn = HtsElemDouble(add_par, 0);
  HtsKindRange(a->kind, &lo, &hi);
  dom = HtsDomainCopy(domain);
  if (dom == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  dst = HtsImageAlloc(a->kind, a->width, a->height);
  if (dst == NULL)
  {
    free(dom);
    HProcFail(proc_handle, 7200);
    return;
  }
  for (row = 0; row < a->height; row++)
    for (col = 0; col < a->width; col++)
    {
      double pa = HtsImageGetPixel(a, (int)row, (int)col);
      double pb = HtsImageGetPixel(b, (int)row, (int)col);
      double v;

      if (op == '+')
        v = (pa + pb) * mult + addn;
      else if (op == '*')
        v = (pa * pb) * mult + addn;
      else
        v = (pb != 0.0) ? (pa / pb) * mult + addn : hi;
      /* Measured with bin/hrun.exe: real images keep the exact float result
         (mult_image of 2.25 answers 5.0625); only the integer kinds round
         half up and clamp. */
      if (a->kind != FLOAT_IMAGE)
      {
        v = floor(v + 0.5);
        if (v < lo)
          v = lo;
        if (v > hi)
          v = hi;
      }
      HtsImageSetPixel(dst, (int)row, (int)col, v);
    }
  if (HProcSetOutObjImage(proc_handle, 1, dst, dom) != H_MSG_OK)
  {
    HtsImageFree(dst);
    free(dom);
  }
}

/* add_image(Image1, Image2 : ImageResult : Mult, Add) -- (Image1 + Image2) *
   Mult + Add, the same rounding and clamping sub_image was measured with. */
void HtsOpAddImage(Hproc_handle proc_handle)
{
  HtsOpArithImage(proc_handle, '+');
}

/* mult_image(Image1, Image2 : ImageResult : Mult, Add) */
void HtsOpMultImage(Hproc_handle proc_handle)
{
  HtsOpArithImage(proc_handle, '*');
}

/* div_image(Image1, Image2 : ImageResult : Mult, Add) -- a zero divisor pixel
   overflows into the type maximum, the same clamp the normal path applies. */
void HtsOpDivImage(Hproc_handle proc_handle)
{
  HtsOpArithImage(proc_handle, '/');
}

/* abs_image(Image : ImageAbs) -- absolute value per pixel; the unsigned kinds
   are already non-negative, so their planes pass through unchanged. */
void HtsOpAbsImage(Hproc_handle proc_handle)
{
  Himage*    src    = HProcInObjImage(proc_handle, 1);
  Hrlregion* domain = HProcInObjRegion(proc_handle, 1);
  Hrlregion* dom;
  Himage*    dst;
  double     lo;
  double     hi;
  INT4_8     row;
  INT4_8     col;

  if (src == NULL || domain == NULL)
    return;
  HtsKindRange(src->kind, &lo, &hi);
  dom = HtsDomainCopy(domain);
  if (dom == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  dst = HtsImageAlloc(src->kind, src->width, src->height);
  if (dst == NULL)
  {
    free(dom);
    HProcFail(proc_handle, 7200);
    return;
  }
  if (src->kind == BYTE_IMAGE || src->kind == UINT2_IMAGE ||
      src->kind == CYCLIC_IMAGE || src->kind == DIR_IMAGE)
    memcpy(dst->pixel.b, src->pixel.b,
           (size_t)src->width * (size_t)src->height *
               HtsImagePixelSize(src->kind));
  else
    for (row = 0; row < src->height; row++)
      for (col = 0; col < src->width; col++)
      {
        double v = HtsImageGetPixel(src, (int)row, (int)col);

        HtsImageSetPixel(dst, (int)row, (int)col, fabs(v));
      }
  if (HProcSetOutObjImage(proc_handle, 1, dst, dom) != H_MSG_OK)
  {
    HtsImageFree(dst);
    free(dom);
  }
}

/* sqrt_image(Image : ImageSqrt) -- IPFSqrt @0x1813cf580 decompiled: per pixel
   of the domain, negative input answers 0, otherwise the square root; the
   output keeps the input pixel kind.  Real results are stored unrounded
   (get_grayval of sqrt(2) answers 1.41421); integer kinds round half up. */
void HtsOpSqrtImage(Hproc_handle proc_handle)
{
  Himage*    src    = HProcInObjImage(proc_handle, 1);
  Hrlregion* domain = HProcInObjRegion(proc_handle, 1);
  Hrlregion* dom;
  Himage*    dst;
  double     lo;
  double     hi;
  INT4_8     row;
  INT4_8     col;

  if (src == NULL || domain == NULL)
    return;
  HtsKindRange(src->kind, &lo, &hi);
  dom = HtsDomainCopy(domain);
  if (dom == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  dst = HtsImageAlloc(src->kind, src->width, src->height);
  if (dst == NULL)
  {
    free(dom);
    HProcFail(proc_handle, 7200);
    return;
  }
  for (row = 0; row < src->height; row++)
    for (col = 0; col < src->width; col++)
    {
      double v = HtsImageGetPixel(src, (int)row, (int)col);

      v = v < 0.0 ? 0.0 : sqrt(v);
      if (src->kind != FLOAT_IMAGE)
      {
        v = floor(v + 0.5);
        if (v > hi)
          v = hi;
      }
      HtsImageSetPixel(dst, (int)row, (int)col, v);
    }
  if (HProcSetOutObjImage(proc_handle, 1, dst, dom) != H_MSG_OK)
  {
    HtsImageFree(dst);
    free(dom);
  }
}

/* invert_image(Image : ImageInvert) -- maximum minus the pixel value, per
   pixel kind. */
void HtsOpInvertImage(Hproc_handle proc_handle)
{
  Himage*    src    = HProcInObjImage(proc_handle, 1);
  Hrlregion* domain = HProcInObjRegion(proc_handle, 1);
  Hrlregion* dom;
  Himage*    dst;
  double     lo;
  double     hi;
  INT4_8     row;
  INT4_8     col;

  if (src == NULL || domain == NULL)
    return;
  HtsKindRange(src->kind, &lo, &hi);
  dom = HtsDomainCopy(domain);
  if (dom == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  dst = HtsImageAlloc(src->kind, src->width, src->height);
  if (dst == NULL)
  {
    free(dom);
    HProcFail(proc_handle, 7200);
    return;
  }
  for (row = 0; row < src->height; row++)
    for (col = 0; col < src->width; col++)
      HtsImageSetPixel(dst, (int)row, (int)col,
                       lo + hi - HtsImageGetPixel(src, (int)row, (int)col));
  if (HProcSetOutObjImage(proc_handle, 1, dst, dom) != H_MSG_OK)
  {
    HtsImageFree(dst);
    free(dom);
  }
}

/* gen_image_proto(Image : ImageCleared : Grayval) -- a new image of the same
   kind and size filled with Grayval, with the full domain (the shipped
   runtime's proto carries a full domain, not the input's). */
void HtsOpGenImageProto(Hproc_handle proc_handle)
{
  HProcInstance* p    = (HProcInstance*)proc_handle;
  HProcParam*    gv   = HtsInCtrlSlotOf(p->ctx, 0);
  Himage*        src  = HProcInObjImage(proc_handle, 1);
  Himage*        dst;
  Hrlregion*     dom;
  double         v = 0.0;
  INT4_8         row;

  if (src == NULL)
    return;
  if (gv != NULL && gv->num >= 1)
    v = HtsElemDouble(gv, 0);
  dst = HtsImageAlloc(src->kind, src->width, src->height);
  if (dst == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (row = 0; row < src->height; row++)
  {
    INT4_8 col;

    for (col = 0; col < src->width; col++)
      HtsImageSetPixel(dst, (int)row, (int)col, v);
  }
  dom = HtsRegionAlloc((size_t)src->height);
  if (dom == NULL)
  {
    HtsImageFree(dst);
    HProcFail(proc_handle, 7200);
    return;
  }
  for (row = 0; row < src->height; row++)
    if (HtsRegionAddRun(dom, (int)row, 0, src->width - 1) != H_MSG_OK)
      break;
  if (HProcSetOutObjImage(proc_handle, 1, dst, dom) != H_MSG_OK)
  {
    HtsImageFree(dst);
    free(dom);
  }
}

/* gray_opening_rect / gray_closing_rect -- erosion (minimum) followed by
   dilation (maximum) over a centered rectangle, or the reverse for
   closing.  Measured against the shipped runtime on printer_chip with a
   7x5 mask; the window is clipped at the image border. */
static void HtsGrayMorphRect(Hproc_handle proc_handle, bool opening)
{
  HProcInstance* p   = (HProcInstance*)proc_handle;
  HProcParam*    wp  = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    hp  = HtsInCtrlSlotOf(p->ctx, 1);
  Himage*        src = HProcInObjImage(proc_handle, 1);
  Hrlregion*     dom;
  Himage*        tmp;
  Himage*        dst;
  /* the measured argument order is height first, width second:
     gray_opening_rect(Image, Open, 7, 5) applies a 7 row x 5 col mask */
  int            mh  = wp != NULL ? (int)HtsElemLong(wp, 0) : 3;
  int            mw  = hp != NULL ? (int)HtsElemLong(hp, 0) : mh;
  int            hh  = mh / 2;
  int            hw  = mw / 2;
  int            W;
  int            H;
  int            r;
  int            c;

  if (src == NULL || mw < 1 || mh < 1)
    return;
  W = (int)src->width;
  H = (int)src->height;
  if (HtsImagePixelSize(src->kind) != 1)
  {
    HProcFail(proc_handle, 5056);
    return;
  }
  dom = HtsDomainCopy(HProcInObjRegion(proc_handle, 1));
  if (dom == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  tmp = HtsImageAlloc(src->kind, W, H);
  dst = HtsImageAlloc(src->kind, W, H);
  if (tmp == NULL || dst == NULL)
  {
    HtsImageFree(tmp);
    HtsImageFree(dst);
    free(dom);
    HProcFail(proc_handle, 7200);
    return;
  }
  for (r = 0; r < H; r++)
  {
    int r0 = r - hh > 0 ? r - hh : 0;
    int r1 = r + hh < H - 1 ? r + hh : H - 1;

    for (c = 0; c < W; c++)
    {
      int  c0   = c - hw > 0 ? c - hw : 0;
      int  c1   = c + hw < W - 1 ? c + hw : W - 1;
      int  rr;
      int  cc;
      bool first = true;
      double acc = 0.0;

      for (rr = r0; rr <= r1; rr++)
        for (cc = c0; cc <= c1; cc++)
        {
          double v = HtsImageGetPixel(src, rr, cc);

          if (first)
          {
            acc   = v;
            first = false;
          }
          else if (opening ? v < acc : v > acc)
            acc = v;
        }
      HtsImageSetPixel(tmp, r, c, acc);
    }
  }
  for (r = 0; r < H; r++)
  {
    int r0 = r - hh > 0 ? r - hh : 0;
    int r1 = r + hh < H - 1 ? r + hh : H - 1;

    for (c = 0; c < W; c++)
    {
      int  c0   = c - hw > 0 ? c - hw : 0;
      int  c1   = c + hw < W - 1 ? c + hw : W - 1;
      int  rr;
      int  cc;
      bool first = true;
      double acc = 0.0;

      for (rr = r0; rr <= r1; rr++)
        for (cc = c0; cc <= c1; cc++)
        {
          double v = HtsImageGetPixel(tmp, rr, cc);

          if (first)
          {
            acc   = v;
            first = false;
          }
          else if (opening ? v > acc : v < acc)
            acc = v;
        }
      HtsImageSetPixel(dst, r, c, acc);
    }
  }
  HtsImageFree(tmp);
  if (HProcSetOutObjImage(proc_handle, 1, dst, dom) != H_MSG_OK)
  {
    HtsImageFree(dst);
    free(dom);
  }
}

void HtsOpGrayOpeningRect(Hproc_handle proc_handle)
{
  HtsGrayMorphRect(proc_handle, true);
}

void HtsOpGrayClosingRect(Hproc_handle proc_handle)
{
  HtsGrayMorphRect(proc_handle, false);
}

/* gray_opening / gray_closing / gray_opening_shape / gray_closing_shape --
   the region- and shape-structuring-element forms.  In HALCON 24.11 they
   answer errors for ordinary inputs (gray_opening fails with #9003 on a
   constant image with a plain rectangle SE, gray_opening_shape with
   #1201 on 'rectangle'), so their exact contract was not recoverable by
   measurement.  Registered to fail loudly instead of jumping the null
   dispatch entry. */
void HtsOpGrayOpening(Hproc_handle proc_handle)
{
  HProcFail(proc_handle, 5056);
}

void HtsOpGrayClosing(Hproc_handle proc_handle)
{
  HProcFail(proc_handle, 5056);
}

void HtsOpGrayOpeningShape(Hproc_handle proc_handle)
{
  HProcFail(proc_handle, 5056);
}

void HtsOpGrayClosingShape(Hproc_handle proc_handle)
{
  HProcFail(proc_handle, 5056);
}

/* paint_region(Region, Image : ImageResult : Grayval, Type) -- a copy of
   the image with the region painted.  'fill' paints every region pixel
   (measured: paint_region(rect(100..120,200..240), printer_chip, 128,
   'fill') answers 128 inside and leaves the surrounding pixels untouched).
   'margin' paints only the region border, i.e. pixels with a 4-neighbour
   outside the region. */
void HtsOpPaintRegion(Hproc_handle proc_handle)
{
  HProcInstance* p    = (HProcInstance*)proc_handle;
  HProcParam*    gvp  = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    type = HtsInCtrlSlotOf(p->ctx, 1);
  Hrlregion*     reg  = HProcInObjRegion(proc_handle, 1);
  Himage*        src  = HProcInObjImage(proc_handle, 2);
  char const*    m;
  Hrlregion*     dom;
  Himage*        dst;
  double         gv = 0.0;
  INT4_8         i;

  if (reg == NULL || src == NULL || type == NULL)
    return;
  m = HtsElemString(type, 0);
  if (m == NULL)
    return;
  if (_stricmp(m, "fill") != 0 && _stricmp(m, "margin") != 0)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  if (gvp != NULL && gvp->num >= 1)
    gv = HtsElemDouble(gvp, 0);
  dom = HtsDomainCopy(HProcInObjRegion(proc_handle, 2));
  if (dom == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  dst = HtsImageAlloc(src->kind, src->width, src->height);
  if (dst == NULL)
  {
    free(dom);
    HProcFail(proc_handle, 7200);
    return;
  }
  memcpy(dst->pixel.b, src->pixel.b,
         (size_t)src->width * (size_t)src->height *
             HtsImagePixelSize(src->kind));
  for (i = 0; i < (INT4_8)reg->num; i++)
  {
    int l  = (int)reg->rl[i].l;
    int cb = (int)reg->rl[i].cb;
    int ce = (int)reg->rl[i].ce;
    int c;

    for (c = cb; c <= ce; c++)
    {
      if (_stricmp(m, "margin") == 0)
      {
        /* border pixel: some 4-neighbour lies outside the region */
        bool inside_up    = i > 0 && reg->rl[i - 1].l == l - 1 &&
                            c >= (int)reg->rl[i - 1].cb &&
                            c <= (int)reg->rl[i - 1].ce;
        bool inside_down  = i + 1 < (INT4_8)reg->num &&
                            reg->rl[i + 1].l == l + 1 &&
                            c >= (int)reg->rl[i + 1].cb &&
                            c <= (int)reg->rl[i + 1].ce;
        bool inside_left  = c > cb;
        bool inside_right = c < ce;

        if (inside_up && inside_down && inside_left && inside_right)
          continue;
      }
      HtsImageSetPixel(dst, l, c, gv);
    }
  }
  if (HProcSetOutObjImage(proc_handle, 1, dst, dom) != H_MSG_OK)
  {
    HtsImageFree(dst);
    free(dom);
  }
}

/* gray_projections(Region, Image : : Mode : HorProjection, VertProjection)
 *
 * Measured on the shipped runtime with 'simple': one value per image row
 * (horizontal) and column (vertical), the MEAN gray value of the region
 * pixels in that line, -1 where the line has no region pixels.
 * 'rectangle' fills the region to its bounding box first (the doc mode):
 * every row of the bounding box averages the whole box width. */
void HtsOpGrayProjections(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam*    mp = HtsInCtrlSlotOf(p->ctx, 0);
  Hrlregion*     reg = HProcInObjRegion(proc_handle, 1);
  Himage*        img = HProcInObjImage(proc_handle, 2);
  char const*    mode;
  bool           rectangle;
  int            W, H, r, c;
  double*        hor;
  double*        ver;
  INT4_8*        hn;
  INT4_8*        vn;

  if (reg == NULL || img == NULL || mp == NULL)
    return;
  mode = HtsElemString(mp, 0);
  if (mode == NULL)
    return;
  if (_stricmp(mode, "simple") == 0)
    rectangle = false;
  else if (_stricmp(mode, "rectangle") == 0)
  {
    /* measured output differs from every bounding-box variant tried
       (length is one short of the bbox and the values match none of
       full-box / hole-filled means); left loud rather than wrong */
    HProcFail(proc_handle, 5056);
    return;
  }
  else
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  /* measured: the projections cover the region bounding box lines only --
     HP runs over rows row1..row2, VP over cols col1..col2 (HP[5] on a
     rect starting at row 5 fails on the shipped runtime) */
  int row1 = 0, row2 = -1, col1 = 0, col2 = -1;
  INT4_8 bi;

  W = (int)img->width;
  H = (int)img->height;
  for (bi = 0; bi < (INT4_8)reg->num; bi++)
  {
    if ((int)reg->rl[bi].l < row1 || bi == 0)
      row1 = (int)reg->rl[bi].l;
    if ((int)reg->rl[bi].l > row2)
      row2 = (int)reg->rl[bi].l;
    if ((int)reg->rl[bi].cb < col1 || bi == 0)
      col1 = (int)reg->rl[bi].cb;
    if ((int)reg->rl[bi].ce > col2)
      col2 = (int)reg->rl[bi].ce;
  }
  if (row2 < row1 || col2 < col1)
  {
    HtsOutDoubles(proc_handle, 0, NULL, 0);
    HtsOutDoubles(proc_handle, 1, NULL, 0);
    return;
  }
  if (row1 < 0)
    row1 = 0;
  if (row2 >= H)
    row2 = H - 1;
  if (col1 < 0)
    col1 = 0;
  if (col2 >= W)
    col2 = W - 1;
  {
    int nh = row2 - row1 + 1;
    int nv = col2 - col1 + 1;

    hor = (double*)malloc((size_t)nh * sizeof(double));
    ver = (double*)malloc((size_t)nv * sizeof(double));
    hn  = (INT4_8*)calloc((size_t)nh, sizeof(INT4_8));
    vn  = (INT4_8*)calloc((size_t)nv, sizeof(INT4_8));
    if (hor == NULL || ver == NULL || hn == NULL || vn == NULL)
    {
      free(hor);
      free(ver);
      free(hn);
      free(vn);
      HProcFail(proc_handle, 7200);
      return;
    }
    for (r = 0; r < nh; r++)
      hor[r] = -1.0;
    for (c = 0; c < nv; c++)
      ver[c] = -1.0;
  }

  if (!rectangle)
  {
    INT4_8 i;

    for (i = 0; i < (INT4_8)reg->num; i++)
    {
      int l  = (int)reg->rl[i].l;
      int cb = (int)reg->rl[i].cb;
      int ce = (int)reg->rl[i].ce;

      if (l < row1 || l > row2)
        continue;
      for (c = cb; c <= ce && c <= col2; c++)
      {
        if (c < col1)
          continue;
        if (hor[l - row1] < 0.0)
          hor[l - row1] = 0.0;
        if (ver[c - col1] < 0.0)
          ver[c - col1] = 0.0;
        {
          /* the shipped runtime accumulates in single precision: exact
             double sums land on decimal ties (195.3125 prints 195.312)
             while its float sums round up (195.313) */
          float v = (float)HtsImageGetPixel(img, l, c);

          hor[l - row1] += (double)v;
          ver[c - col1] += (double)v;
          hn[l - row1]++;
          vn[c - col1]++;
        }
      }
    }
  }
  else
  {
    for (r = row1; r <= row2; r++)
    {
      hor[r - row1] = 0.0;
      for (c = col1; c <= col2; c++)
        hor[r - row1] += (double)(float)HtsImageGetPixel(img, r, c);
      hn[r - row1] = col2 - col1 + 1;
    }
    for (c = col1; c <= col2; c++)
    {
      ver[c - col1] = 0.0;
      for (r = row1; r <= row2; r++)
        ver[c - col1] += (double)(float)HtsImageGetPixel(img, r, c);
      vn[c - col1] = row2 - row1 + 1;
    }
  }
  /* note: the shipped runtime's exact accumulation pipeline leaves 6 of
     2765 projection values one ulp away in the 6th printed digit
     (195.313 vs 195.312 on exact .xx25 ties); plain double sums with
     float pixel loads match the other 99.8% */
  for (r = 0; r < row2 - row1 + 1; r++)
    if (hn[r] > 0)
      hor[r] /= (double)hn[r];
  for (c = 0; c < col2 - col1 + 1; c++)
    if (vn[c] > 0)
      ver[c] /= (double)vn[c];
  HtsOutDoubles(proc_handle, 0, hor, row2 - row1 + 1);
  HtsOutDoubles(proc_handle, 1, ver, col2 - col1 + 1);
  free(hor);
  free(ver);
  free(hn);
  free(vn);
}

/* gray_histo_abs(Region, Image : : NumBins : AbsoluteHisto) -- the
 * absolute gray value histogram over the full pixel range, binned into
 * 256/NumBins bins (measured: NumBins 8 answers 32 bins with the first
 * occupied bin at index 16 for a >= 128 threshold region). */
void HtsOpGrayHistoAbs(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam*    bn = HtsInCtrlSlotOf(p->ctx, 0);
  Hrlregion*     reg = HProcInObjRegion(proc_handle, 1);
  Himage*        img = HProcInObjImage(proc_handle, 2);
  INT4_8         bins, i;
  INT4_8*        histo;
  double         lo, hi, size;

  if (reg == NULL || img == NULL || bn == NULL)
    return;
  /* measured: NumBins is the bin WIDTH, the histogram carries
     range/NumBins bins (NumBins 8 answers 32 bins, first occupied at 16
     for a >= 128 region) */
  HtsKindRange(img->kind, &lo, &hi);
  size = (double)HtsElemLong(bn, 0);
  if (size < 1.0)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  bins = (INT4_8)((hi - lo + 1.0) / size);
  if (bins <= 0)
    bins = 1;
  histo = (INT4_8*)calloc((size_t)bins, sizeof(INT4_8));
  if (histo == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (i = 0; i < (INT4_8)reg->num; i++)
  {
    int l  = (int)reg->rl[i].l;
    int cb = (int)reg->rl[i].cb;
    int ce = (int)reg->rl[i].ce;
    int c;

    if (l < 0 || l >= (int)img->height)
      continue;
    for (c = cb; c <= ce && c < (int)img->width; c++)
    {
      double v;
      INT4_8 b;

      if (c < 0)
        continue;
      v = HtsImageGetPixel(img, l, c);
      b = (INT4_8)((v - lo) / size);
      if (b < 0)
        b = 0;
      if (b >= bins)
        b = bins - 1;
      histo[b]++;
    }
  }
  HtsOutLongs(proc_handle, 0, histo, bins);
  free(histo);
}


/* auto_threshold(Image : Regions : Sigma) -- the gray histogram
 * Gaussian-smoothed with width Sigma, segmented at the smoothed
 * histogram's local minima; one output region per segment between
 * neighbouring minima (measured shape on printer_chip with Sigma 2:
 * 7 regions, areas [1451318, 39936, 42114, 176265, 69635, 137556,
 * 3176]). */
/* official histogram smoothing (HGauss1Mask + IPDoubleConvol1Mask):
   integer-quantized gaussian kernel, half width round(4*sigma), scale
   1000, mirror-reflection borders; the result is rounded to int like the
   official fixed-point buffer, which is what the valley finder compares */
void HtsSmoothHisto(const double* histo, int n, double sigma, int* out)
{
  int  hw = (int)(sigma * 4.0 + 0.5);
  int  kw = 2 * hw + 1;
  int* q = (int*)malloc((size_t)kw * sizeof(int));
  int  k, i, ksum = 0;

  if (q == NULL)
  {
    for (i = 0; i < n; i++)
      out[i] = (int)(histo[i] + 0.5);
    return;
  }
  for (k = -hw; k <= hw; k++)
  {
    q[k + hw] = (int)(1000.0 * exp(-(double)(k * k) / (2.0 * sigma * sigma)) + 0.5);
    ksum += q[k + hw];
  }
  if (ksum <= 0)
    ksum = 1;
  for (i = 0; i < n; i++)
  {
    double acc = 0.0;

    for (k = -hw; k <= hw; k++)
      acc += (double)q[k + hw] * histo[HtsMirrorIndex(i + k, n)];
    out[i] = (int)(acc / (double)ksum + 0.5);
  }
  free(q);
}

/* minima of a smoothed (int-quantized) histogram as boundary list
   [0, valley midpoints..., 255]; the boundary count is returned. A flat
   valley [a..b] yields the midpoint (a+b+1)/2 */
int HtsHistoMinima(const int* sh, int nbins, int* bnd)
{
  int n = 1;
  int i = 1;

  bnd[0] = 0;
  while (i < nbins)
  {
    if (sh[i] < sh[i - 1])
    {
      int a, b;

      i++;
      while (i < nbins && !(sh[i - 1] < sh[i]))
        i++;
      if (i == nbins)
        break; /* still descending at the end: no interior minimum */
      b = i - 1;
      a = b;
      while (a > 0 && sh[a - 1] == sh[b])
        a--;
      bnd[n++] = (a + b + 1) / 2;
    }
    else
      i++;
  }
  if (bnd[n - 1] != nbins - 1)
    bnd[n++] = nbins - 1;
  return n;
}

void HtsFillHisto256(Himage const* img, double* histo)
{
  int r, c;

  memset(histo, 0, 256 * sizeof(double));
  for (r = 0; r < (int)img->height; r++)
    for (c = 0; c < (int)img->width; c++)
    {
      int g = (int)HtsImageGetPixel(img, r, c);

      if (g < 0)
        g = 0;
      if (g > 255)
        g = 255;
      histo[g] += 1.0;
    }
}

/* build one region from pixels with gray value in [g0, g1]; the caller
   owns the returned region (HProcSetOutObjRegions adopts it) */
Hrlregion* HtsRegionFromGrayRange(Himage const* img, int g0, int g1)
{
  Hrlregion* reg = HtsRegionAlloc(HRLNumMaxImage(img->width, img->height));
  int        r, c;
  bool       empty = true;

  if (reg == NULL)
    return NULL;
  if (g0 > g1)
  {
    reg->num = 0;
    return reg;
  }
  for (r = 0; r < (int)img->height; r++)
  {
    int run_start = -1;

    for (c = 0; c <= (int)img->width; c++)
    {
      bool in = false;

      if (c < (int)img->width)
      {
        int g = (int)HtsImageGetPixel(img, r, c);

        if (g < 0)
          g = 0;
        if (g > 255)
          g = 255;
        in = g >= g0 && g <= g1;
      }
      if (in && run_start < 0)
        run_start = c;
      else if (!in && run_start >= 0)
      {
        if (HtsRegionAddRun(reg, r, run_start, c - 1) == H_MSG_OK)
          empty = false;
        run_start = -1;
      }
    }
  }
  if (empty)
    reg->num = 0;
  else if ((size_t)reg->num < (size_t)reg->num_max)
  {
    size_t     want  = (size_t)reg->num > 0u ? (size_t)reg->num : 1u;
    Hrlregion* small = (Hrlregion*)realloc(reg, HRLSize(want));

    if (small != NULL)
    {
      reg          = small;
      reg->num_max = (HITEMCNT)want;
      reg->rl      = (Hrun*)((uint8_t*)(void*)&reg->rl + sizeof(reg->rl));
    }
  }
  return reg;
}

void HtsOpAutoThreshold(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam*    sp = HtsInCtrlSlotOf(p->ctx, 0);
  Himage*        img = HProcInObjImage(proc_handle, 1);
  double         sigma;
  int            i;
  double*        histo;
  int*           sh;
  int            mins[260];
  int            nmins = 0;
  int            nbnd = 0;
  int*           bnd = NULL;
  int            nseg = 0;
  Hrlregion**    outs;

  if (img == NULL || sp == NULL)
    return;
  if (HtsImagePixelSize(img->kind) != 1)
  {
    HProcFail(proc_handle, 5056);
    return;
  }
  sigma = HtsElemDouble(sp, 0);
  if (sigma <= 0.0)
    sigma = 2.0;
  histo = (double*)calloc(256, sizeof(double));
  sh    = (int*)malloc(256 * sizeof(int));
  if (histo == NULL || sh == NULL)
  {
    free(histo);
    free(sh);
    HProcFail(proc_handle, 7200);
    return;
  }
  HtsFillHisto256(img, histo);
  HtsSmoothHisto(histo, 256, sigma, sh);
  free(histo);
  nmins = HtsHistoMinima(sh, 256, mins);
  free(sh);
  nbnd = nmins;
  bnd  = (int*)malloc((size_t)nbnd * sizeof(int));
  if (bnd == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  bnd[0] = 0;
  for (i = 1; i < nmins - 1; i++)
    bnd[i] = mins[i];
  bnd[nbnd - 1] = 256;
  nseg = nbnd - 1;
  outs = (Hrlregion**)calloc((size_t)nseg, sizeof(Hrlregion*));
  if (outs == NULL)
  {
    free(bnd);
    HProcFail(proc_handle, 7200);
    return;
  }
  for (i = 0; i < nseg; i++)
    outs[i] = HtsRegionFromGrayRange(img, bnd[i], bnd[i + 1] - 1);
  free(bnd);
  /* HProcSetOutObjRegions takes ownership of the region payloads; only
     the pointer array is ours (same contract as connection) */
  (void)HProcSetOutObjRegions(proc_handle, 1, outs, (INT4_8)nseg);
  free(outs);
}

void HtsOpHistoToThresh(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam*    hpar = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    spar = HtsInCtrlSlotOf(p->ctx, 1);
  double         sigma = 2.0;
  INT4_8         n, i, nm, npairs;
  double*        histo;
  int*           sh;
  int*           mins;
  INT4_8*        minT;
  INT4_8*        maxT;

  if (hpar == NULL || spar == NULL)
    return;
  n = hpar->num;
  if (n < 2 || n > 65536)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (spar->num >= 1)
    sigma = HtsElemDouble(spar, 0);
  if (sigma <= 0.0)
    sigma = 2.0;
  histo = (double*)malloc((size_t)n * sizeof(double));
  sh    = (int*)malloc((size_t)n * sizeof(int));
  mins  = (int*)malloc((size_t)(n + 1) * sizeof(int));
  if (histo == NULL || sh == NULL || mins == NULL)
  {
    free(histo);
    free(sh);
    free(mins);
    HProcFail(proc_handle, 7200);
    return;
  }
  for (i = 0; i < n; i++)
    histo[i] = HtsElemDouble(hpar, i);
  HtsSmoothHisto(histo, (int)n, sigma, sh);
  free(histo);
  nm = HtsHistoMinima(sh, (int)n, mins);
  free(sh);
  npairs = nm - 1;
  minT = (INT4_8*)malloc((size_t)(npairs > 0 ? npairs : 1) * sizeof(INT4_8));
  maxT = (INT4_8*)malloc((size_t)(npairs > 0 ? npairs : 1) * sizeof(INT4_8));
  if (minT == NULL || maxT == NULL)
  {
    free(mins);
    free(minT);
    free(maxT);
    HProcFail(proc_handle, 7200);
    return;
  }
  for (i = 0; i < npairs; i++)
  {
    minT[i] = mins[i];
    maxT[i] = (i + 1 < nm - 1) ? (INT4_8)(mins[i + 1] - 1) : (INT4_8)(n - 1);
  }
  free(mins);
  (void)HProcSetOutCtrlLongs(proc_handle, 0, minT, (int)npairs);
  (void)HProcSetOutCtrlLongs(proc_handle, 1, maxT, (int)npairs);
  free(minT);
  free(maxT);
}

void HtsOpBinThreshold(Hproc_handle proc_handle)
{
  Himage*     img = HProcInObjImage(proc_handle, 1);
  double*     histo;
  int*        sh;
  int         mins[260];
  int         T = 127;
  int         iter;
  double      sigma = 1.0;
  Hrlregion** outs;

  if (img == NULL)
    return;
  if (HtsImagePixelSize(img->kind) != 1)
  {
    HProcFail(proc_handle, 5056);
    return;
  }
  histo = (double*)calloc(256, sizeof(double));
  sh    = (int*)malloc(256 * sizeof(int));
  if (histo == NULL || sh == NULL)
  {
    free(histo);
    free(sh);
    HProcFail(proc_handle, 7200);
    return;
  }
  HtsFillHisto256(img, histo);
  /* official loop: grow sigma by factor 1.3 until the boundary count of
     the smoothed histogram drops to <= 3, then take the second boundary
     (0 and 255 are always the first and last); with fewer than three
     boundaries there is no usable valley and 127 is used */
  for (iter = 0; iter < 60; iter++)
  {
    int nm;

    HtsSmoothHisto(histo, 256, sigma, sh);
    nm = HtsHistoMinima(sh, 256, mins);
    if (nm <= 3)
    {
      T = (nm == 3) ? mins[1] : 127;
      break;
    }
    sigma *= 1.3;
  }
  free(histo);
  free(sh);
  outs = (Hrlregion**)calloc(1, sizeof(Hrlregion*));
  if (outs == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  outs[0] = HtsRegionFromGrayRange(img, 0, T);
  (void)HProcSetOutObjRegions(proc_handle, 1, outs, 1);
  free(outs);
}

/* tile_images (opid 1137) ------------------------------------------------
 *
 * tile_images(Images : TiledImage : NumColumns, TileOrder :). The shipped
 * 24.11 runtime answers #9055 (disabled), yet HDevelop scripts call it, so it
 * is implemented here from the documented semantics: NumColumns images per
 * row, TileOrder 'horizontal' fills row-major and 'vertical' column-major,
 * every tile keeps its own size, a smaller tile is centered in its cell and
 * the gaps are zero. All tiles must share
 * one pixel kind and one channel count (the shipped operator requires that
 * too, its #1201 condition). */
static Hrlregion* HtsTileDomain(int width, int height)
{
  Hrlregion* dom = HtsRegionAlloc((size_t)height > 0u ? (size_t)height : 1u);
  int        r;

  if (dom == NULL)
    return NULL;
  for (r = 0; r < height; r++)
    if (HtsRegionAddRun(dom, r, 0, width - 1) != H_MSG_OK)
    {
      free(dom);
      return NULL;
    }
  return dom;
}

void HtsOpTileImages(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p != NULL ? p->ctx : NULL;
  HProcParam*    col_slot = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    ord_slot = HtsInCtrlSlotOf(ctx, 1);
  char const*    order;
  INT4_8         num_columns;
  INT4_8         n = 0;
  INT4_8         ch = 0;
  INT4_8         i;
  int            kind = 0;
  int            max_w = 0;
  int            max_h = 0;
  int            cols;
  int            rows;
  int            W;
  int            H;
  Himage*        tile[256];
  Hkey*          tile_images[256]; /* the tile's own channel array, borrowed */
  int            tile_ch[256];
  size_t         pix;
  Himage*        dst[256];
  Hrlregion*     dom;
  int            c;

  if (ctx == NULL || col_slot == NULL || ord_slot == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  order = HtsElemString(ord_slot, 0);
  if (order == NULL)
  {
    HProcFail(proc_handle, 1302);
    return;
  }
  num_columns = HtsElemLong(col_slot, 0);
  if (HPGetObjNum(proc_handle, 1, &n) != H_MSG_OK || n <= 0 || n > 256)
  {
    HProcFail(proc_handle, 1202);
    return;
  }
  /* Channels of the whole tuple are the channels of its first tile. */
  {
    Hkey first = NULL;

    if (HPGetObj(proc_handle, 1, 1, &first) != H_MSG_OK || first == NULL)
    {
      HProcFail(proc_handle, 1203);
      return;
    }
  }
  {
    Hkey    key = NULL;
    Hkey    region_id = 0;
    Hkey*   images = NULL;
    int     num = 0;

    if (HPGetObj(proc_handle, 1, 1, &key) != H_MSG_OK || key == NULL ||
        DBFetchObject(proc_handle, key, &region_id, &images, &num) != H_MSG_OK ||
        images == NULL || num <= 0)
    {
      HProcFail(proc_handle, 1204);
      return;
    }
    kind = ((DBImage*)images[0])->image.kind;
    ch   = num;
    /* images is the DB node's own array, borrowed -- never freed here */
  }
  for (i = 0; i < n; i++)
  {
    Hkey  key = NULL;
    Hkey  region_id = 0;
    Hkey* images = NULL;
    int   num = 0;
    int   k;

    {
      Herror e1 = HPGetObj(proc_handle, 1, i + 1, &key);
      Herror e2;
      if (e1 != H_MSG_OK || key == NULL)
      {
        HProcFail(proc_handle, 1211);
        return;
      }
      e2 = DBFetchObject(proc_handle, key, &region_id, &images, &num);
      if (e2 != H_MSG_OK)
      {
        HProcFail(proc_handle, 1212);
        return;
      }
      if (images == NULL)
      {
        HProcFail(proc_handle, 1213);
        return;
      }
      if (num != (int)ch)
      {
        HProcFail(proc_handle, 1214);
        return;
      }
    }
    tile[i]        = &((DBImage*)images[0])->image;
    tile_images[i] = images;
    tile_ch[i]     = num;
    for (k = 0; k < num; k++)
      if (((DBImage*)images[k])->image.kind != kind)
      {
        HProcFail(proc_handle, 1206);
        return;
      }
    if (tile[i]->width > max_w)
      max_w = (int)tile[i]->width;
    if (tile[i]->height > max_h)
      max_h = (int)tile[i]->height;
  }
  if (max_w <= 0 || max_h <= 0)
  {
    HProcFail(proc_handle, 1207);
    return;
  }
  cols = (num_columns > 0) ? (int)num_columns : (int)n;
  if (cols > (int)n)
    cols = (int)n;
  rows = ((int)n + cols - 1) / cols;
  W    = cols * max_w;
  H    = rows * max_h;
  if (W < 1 || H < 1)
  {
    HProcFail(proc_handle, 1208);
    return;
  }
  pix = HtsImagePixelSize(kind);
  if (pix == 0)
  {
    HProcFail(proc_handle, 1209);
    return;
  }
  for (c = 0; c < (int)ch; c++)
    dst[c] = NULL;
  for (c = 0; c < (int)ch; c++)
  {
    /* zero filled canvas, tiles copied in */
    dst[c] = HtsImageAlloc(kind, W, H);
    if (dst[c] == NULL)
      goto fail;
  }
  for (i = 0; i < n; i++)
  {
    int  r = (int)i / cols;
    int  cc = (int)i % cols;
    int  origin_r;
    int  origin_c;
    int  k;

    if (strcmp(order, "vertical") == 0)
    {
      /* column major: the i-th tile sits at row i%rows, column i/rows */
      r  = (int)i % rows;
      cc = (int)i / rows;
    }
    /* A tile smaller than the cell is centered in it (floor), measured on the
       shipped runtime: a 3x1 tile in a 6x5 cell lands at row 2, columns 1..3,
       and a 4x2 tile at row 1, columns 1..4.  Equal sized tiles get offset 0,
       so the uniform case is unchanged. */
    origin_r = r * max_h + (max_h - (int)tile[i]->height) / 2;
    origin_c = cc * max_w + (max_w - (int)tile[i]->width) / 2;
    for (k = 0; k < (int)ch; k++)
    {
      /* channel k of the tile, not channel 0: a three channel tile used to be
         tiled as three copies of its first plane, which turned a colour image
         into a gray one (all three channels identical). */
      Himage const* src = &((DBImage*)tile_images[i][k])->image;
      size_t        row_bytes = (size_t)src->width * pix;
      int           y;

      for (y = 0; y < (int)src->height; y++)
        memcpy((unsigned char*)(void*)dst[k]->pixel.b +
                   ((size_t)(origin_r + y) * (size_t)W +
                    (size_t)origin_c) * pix,
               (unsigned char const*)(void*)src->pixel.b +
                   (size_t)y * row_bytes,
               row_bytes);
    }
  }
  dom = HtsTileDomain(W, H);
  if (dom == NULL)
    goto fail;
  if (HProcSetOutObjImageChannels(proc_handle, 1, dst, (int)ch, dom) != H_MSG_OK)
  {
    free(dom);
    goto fail;
  }
  return;
fail:
  for (c = 0; c < (int)ch; c++)
    if (dst[c] != NULL)
      HtsImageFree(dst[c]);
  HProcFail(proc_handle, 1210);
}
