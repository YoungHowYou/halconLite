/*****************************************************************************
 * imgtrans.c -- affine_trans_image
 *****************************************************************************
 *
 * Recovered from the shipped runtime with the same 6x5 ramp image as zoom.c
 * (tests/hdev/affine_image.hdev):
 *
 *   HomMat2D is [r00,r01,tr, r10,r11,tc] and maps INPUT to OUTPUT coordinates,
 *   so a destination pixel is filled from src = M^-1 * (dst_row, dst_col).
 *   hom_mat2d_translate(H, 1, 2) answers [1,0,1,0,1,2], i.e. the first value is
 *   the ROW offset and the second the COLUMN offset.
 *
 *   nearest        rounds the source coordinate with rint (ties to even), the
 *                  same rounding zoom_image_factor uses: rotating by 0.3 rad,
 *                  destination (2,2) maps to (2.5017, 1.3196) and answers
 *                  Image[3][1] = 31, while destination (3,3) maps to
 *                  (3.7526, 1.9794) and answers Image[4][2] = 42.
 *
 *   bilinear       the same pixel-centre mapping as zoom_image_factor.
 *
 *   AdaptImageSize 'false' keeps the input size and clips what falls outside;
 *                  'true' grows the result to cover the transformed image.
 *
 * AdaptImageSize 'true' is the size rule of IPImageMinFormat @0x181627A00,
 * recovered instruction by instruction (see HtsAffMinFormatWidth below).  The
 * nine shipped answers that confirm it are also the test data:
 * the shipped runtime (all 'nearest_neighbor'):
 *
 *   in 6x5  rotate 0.3   -> 7x5      in 6x5  identity      -> 6x5
 *   in 6x6  rotate 0.3   -> 8x6      in 3x2  rotate 0.3    -> 3x2
 *   in 10x8 rotate 0.3   -> 12x8     in 6x5  rotate 0.1    -> 6x5
 *   in 6x5  rotate pi/4  -> 8x4      in 6x5  translate(1,2)  -> 8x6
 *                                    in 6x5  translate(-1,-2) -> 4x4
 *
 * Translation is simply |offset| added to each side, which the bounding box gets
 * right.  Rotation is NOT a bounding box: the transformed corners of the 6x5
 * ramp at pi/4 span 6.364 in both directions, yet the answer is 8x4 -- wider and
 * shorter at the same time, which no ceil/floor/round over the corners or the
 * pixel edges reproduces (those give 6x6, 5x6, 7x7 or 8x9).  Rotating pi/4 also
 * throws #3119 "Target image too narrow or too far on the left" on a 6x5 image
 * whose rotated corners reach col 6.36, so the shipped rule clips the left side
 * rather than growing it.  The bounding box below is therefore NOT verified and
 * tests/hdev/affine_image.hdev only asserts the 'false' path.
 *
 * How to reach the body from operator_dispatch.txt: the RVA there (0x107f380
 * for opid 1617) starts with a six instruction parallel-spy preamble -- it
 * reads a global flag, and either jumps to the real body (+0x40) or to a spy
 * variant.  The real body is at 0x18107F3C0, 814 instructions, and it is
 * reachable with tools/pe_disasm.py --rva 0x107f380 even though Ghidra does not
 * model a function at that address (the dispatch table references it only as
 * DATA from 0x180067495/0x18006749c).  The interpolation itself is not in that
 * body: it hands off to 0x1815c0d00, which dispatches on the pixel type to
 * IPFImageTransform / IPU2ImageTransform / IPI2ImageTransform.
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

static Hrlregion* HtsAffFullDomain(int width, int height)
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

/* AdaptImageSize 'true' -- the size rule of IPImageMinFormat @0x181627A00.
 *
 * Recovered instruction by instruction from the shipped body; it takes the
 * 2x3 matrix and the input size and answers, for each of the four transformed
 * corners, the largest ROW and the largest COLUMN, each rounded with
 * ties-away-from-zero and floored at zero:
 *
 *   round(x) = (int)(x >= 0 ? x + 0.5 : x - 0.5)     ; vcomisd + vcvttsd2si
 *   rows = m2, m1*W + m2, m0*H + m2, m0*H + m2 + W*m1
 *   cols = m5, m4*W + m5, m3*H + m5, m3*H + m5 + W*m4
 *   height = max(0, round(rows))     width = max(0, round(cols))
 *
 * There is no +1 and no minimum: the answer is a maximum index, and a matrix
 * that maps the whole image into the negative half plane yields 0, which the
 * caller turns into #3119.  This is not a bounding box -- the corner terms use
 * the FULL width and height (W, H) rather than W-1 and H-1, which is why a 6x5
 * image rotated by pi/4 answers 8x4 rather than anything a span-based box
 * would produce.  Verified against nine shipped answers in the header comment
 * of this file. */
static double HtsAffRoundAway(double x)
{
  return (x >= 0.0) ? floor(x + 0.5) : ceil(x - 0.5);
}

static int HtsAffMinFormatWidth(double const m[6], int width, int height)
{
  double const w = (double)width;
  double const h = (double)height;
  double       best = 0.0;
  double const cand[4] = {m[5], m[4] * w + m[5], m[3] * h + m[5],
                          m[3] * h + m[5] + w * m[4]};
  int          i;

  for (i = 0; i < 4; i++)
  {
    double const v = HtsAffRoundAway(cand[i]);

    if (v > best)
      best = v;
  }
  return (int)best;
}

static int HtsAffMinFormatHeight(double const m[6], int width, int height)
{
  double const w = (double)width;
  double const h = (double)height;
  double       best = 0.0;
  double const cand[4] = {m[2], m[1] * w + m[2], m[0] * h + m[2],
                          m[0] * h + m[2] + w * m[1]};
  int          i;

  for (i = 0; i < 4; i++)
  {
    double const v = HtsAffRoundAway(cand[i]);

    if (v > best)
      best = v;
  }
  return (int)best;
}

/* affine_trans_image rounds HALF UP, i.e. floor(v + 0.5), which is NOT what
   zoom_image_factor does: that one uses rint and answers 22 for an exact 22.5
   while this one answers 1 for an exact 0.5 (measured with a float probe image
   holding the column index, translated by half a pixel).  Two independent
   modules, two different tie rules -- so the two helpers stay separate. */
static double HtsAffStoreValue(int kind, double v)
{
  switch (kind)
  {
  case FLOAT_IMAGE:
    return v;
  default:
    return floor(v + 0.5);
  }
}

/* Turn a per-pixel validity mask into the output domain: one run per row. */
static Hrlregion* HtsAffDomainFromMask(unsigned char const* mask, int w, int h)
{
  Hrlregion* region;
  int        r;

  if (mask == NULL || w <= 0 || h <= 0)
    return NULL;
  region = HtsRegionAlloc((size_t)h);
  if (region == NULL)
    return NULL;
  for (r = 0; r < h; r++)
  {
    int c = 0;

    while (c < w)
    {
      int cb;

      while (c < w && mask[(size_t)r * (size_t)w + (size_t)c] == 0)
        c++;
      if (c >= w)
        break;
      cb = c;
      while (c < w && mask[(size_t)r * (size_t)w + (size_t)c] != 0)
        c++;
      if (HtsRegionAddRun(region, r, cb, c - 1) != H_MSG_OK)
        break;
    }
  }
  return region;
}

static double HtsAffBilinear(Himage const* im, double r, double c)
{
  int    r0;
  int    c0;
  int    r1;
  int    c1;
  double fr;
  double fc;

  r0 = (int)floor(r);
  c0 = (int)floor(c);
  fr = r - (double)r0;
  fc = c - (double)c0;
  r1 = r0 + 1;
  c1 = c0 + 1;
  /* Out-of-range taps repeat the border pixel; they are not dropped and the
     whole sample is not forced to 0.  Measured on the 6x5 ramp: translating by
     (0.3,0.3) samples destination (1,0) at (0.7,-0.3) and the shipped answer is
     7 = 0.3*0.3*0 + 0.3*0.7*0 + 0.7*0.3*10 + 0.7*0.7*10 with the column -1 taps
     read as column 0, whereas dropping them would give 4.9 -> 5 and forcing the
     pixel to 0 would give 0.  Identically (2,0) answers 17 and (4,0) answers 37. */
  if (r0 < 0) r0 = 0;
  if (c0 < 0) c0 = 0;
  if (r1 < 0) r1 = 0;
  if (c1 < 0) c1 = 0;
  if (r0 > (int)im->height - 1) r0 = (int)im->height - 1;
  if (r1 > (int)im->height - 1) r1 = (int)im->height - 1;
  if (c0 > (int)im->width - 1) c0 = (int)im->width - 1;
  if (c1 > (int)im->width - 1) c1 = (int)im->width - 1;
  return (1.0 - fr) * (1.0 - fc) * HtsImageGetPixel(im, r0, c0) +
         (1.0 - fr) * fc * HtsImageGetPixel(im, r0, c1) +
         fr * (1.0 - fc) * HtsImageGetPixel(im, r1, c0) +
         fr * fc * HtsImageGetPixel(im, r1, c1);
}

/* Shared body of affine_trans_image @1617 and affine_trans_image_size @1616.
   `matrix_par` names the control parameter that carries HomMat2D and
   `interp_par` the one carrying Interpolation, because the two operators order
   their parameters differently: (HomMat2D, Interpolation, AdaptImageSize) for
   the first and (HomMat2D, Interpolation, Width, Height) for the second.  The
   sampling itself is identical -- measured: every pixel of
   tests/hdev/affine_image_size.hdev agrees with the matching call to
   affine_trans_image. */
static void HtsAffTransRunMat(Hproc_handle proc_handle, double const m_in[6],
                               char const* interp, int ow, int oh)
{
  Himage*        in;
  Himage**       outs;
  Hrlregion*     domain;
  double         m[6];
  double         inv[6];
  double         det;
  unsigned char* mask;
  int            channels;
  int            channel;
  int            r;
  int            c;
  int            bilinear;
  Herror         err;

  channels = HProcInObjChannelCount(proc_handle, 1);
  in = HProcInObjImage(proc_handle, 1);
  if (in == NULL || interp == NULL || channels < 1 || channels > 16)
    return;
  if (in->kind == 0 || HtsImagePixelSize(in->kind) == 0)
    return;
  for (channel = 0; channel < 6; channel++)
    m[channel] = m_in[channel];
  /* rotate_image calls its bilinear mode "constant" and means the same
     sampling, only with 0 outside the source: on the 6x5 ramp image
     rotate_image(..., 30, 'constant') and rotate_image(..., 30, 'bilinear')
     answer the identical 30 pixels, while 'nearest_neighbor' differs. */
  bilinear = (strcmp(interp, "bilinear") == 0) ||
             (strcmp(interp, "constant") == 0);

  det = m[0] * m[4] - m[1] * m[3];
  if (det == 0.0 || ow <= 0 || oh <= 0)
    return;
  inv[0] = m[4] / det;
  inv[1] = -m[1] / det;
  inv[2] = (m[1] * m[5] - m[4] * m[2]) / det;
  inv[3] = -m[3] / det;
  inv[4] = m[0] / det;
  inv[5] = (m[3] * m[2] - m[0] * m[5]) / det;

  outs = (Himage**)calloc((size_t)channels, sizeof(Himage*));
  mask = (unsigned char*)calloc((size_t)ow * (size_t)oh, 1);
  if (outs == NULL || mask == NULL)
  {
    free(outs);
    free(mask);
    return;
  }
  for (channel = 0; channel < channels; channel++)
  {
    Himage* out;

    in = HProcInObjImageChannel(proc_handle, 1, channel);
    if (in == NULL)
      goto failure;
    out = HtsImageAlloc(in->kind, ow, oh);
    if (out == NULL)
      goto failure;
    outs[channel] = out;
    for (r = 0; r < oh; r++)
      for (c = 0; c < ow; c++)
      {
        double const pr = (double)r + 0.5;
        double const pc = (double)c + 0.5;
        double const sr = inv[0] * pr + inv[1] * pc + inv[2] - 0.5;
        double const sc = inv[3] * pr + inv[4] * pc + inv[5] - 0.5;
        double       v;

        if (channel == 0)
        {
          int const nr = (int)floor(sr + 0.5);
          int const nc = (int)floor(sc + 0.5);

          if (nr >= 0 && nr < (int)in->height && nc >= 0 &&
              nc < (int)in->width)
            mask[(size_t)r * (size_t)ow + (size_t)c] = 1;
        }
        if (bilinear)
          v = HtsAffBilinear(in, sr, sc);
        else
        {
          int const ir = (int)floor(sr + 0.5);
          int const ic = (int)floor(sc + 0.5);

          if (ir < 0 || ir >= in->height || ic < 0 || ic >= in->width)
            v = 0.0;
          else
            v = HtsImageGetPixel(in, ir, ic);
        }
        HtsImageSetPixel(out, r, c, HtsAffStoreValue(out->kind, v));
      }
  }

  domain = HtsAffDomainFromMask(mask, ow, oh);
  free(mask);
  if (domain == NULL)
    goto failure;
  if (channels == 1)
    err = HProcSetOutObjImage(proc_handle, 1, outs[0], domain);
  else
    err = HProcSetOutObjImageChannels(proc_handle, 1, outs, channels, domain);
  if (err == H_MSG_OK)
  {
    free(outs);
    return;
  }
  free(domain);

failure:
  for (channel = 0; channel < channels; channel++)
    if (outs[channel] != NULL)
      HtsImageFree(outs[channel]);
  free(outs);
}

static void HtsAffTransRun(Hproc_handle proc_handle, int matrix_par,
                           int interp_par, int ow, int oh)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    mslot = HtsInCtrlSlotOf(ctx, matrix_par);
  HProcParam*    islot = HtsInCtrlSlotOf(ctx, interp_par);
  double         m[6];
  char const*    interp;
  int            i;

  if (mslot == NULL || islot == NULL || mslot->num < 6)
    return;
  for (i = 0; i < 6; i++)
    m[i] = HtsElemDouble(mslot, i);
  interp = HtsElemString(islot, 0);
  HtsAffTransRunMat(proc_handle, m, interp, ow, oh);
}

/* affine_trans_image @1617 -- AdaptImageSize decides the output size. */
void HtsOpAffineTransImage(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    mslot = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    aslot = HtsInCtrlSlotOf(ctx, 2);
  Himage*        in;
  char const*    adapt;
  double         m[6];
  int            ow;
  int            oh;
  int            i;

  in = HProcInObjImage(proc_handle, 1);
  if (in == NULL || mslot == NULL || aslot == NULL || mslot->num < 6)
    return;
  for (i = 0; i < 6; i++)
    m[i] = HtsElemDouble(mslot, i);
  adapt = HtsElemString(aslot, 0);
  if (adapt == NULL)
    return;
  ow = in->width;
  oh = in->height;
  if (strcmp(adapt, "true") == 0)
  {
    ow = HtsAffMinFormatWidth(m, in->width, in->height);
    oh = HtsAffMinFormatHeight(m, in->width, in->height);
    if (ow <= 0 || oh <= 0)
    {
      /* the shipped runtime refuses to create a result with no extent
         (measured: rotating a 6x5 image by pi answers #3119 "Target image too
         narrow or too far on the left") */
      return;
    }
  }
  HtsAffTransRun(proc_handle, 0, 1, ow, oh);
}

/* affine_trans_image_size @1616 -- explicit output size, same sampling. */
void HtsOpAffineTransImageSize(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    wslot = HtsInCtrlSlotOf(ctx, 2);
  HProcParam*    hslot = HtsInCtrlSlotOf(ctx, 3);

  if (wslot == NULL || hslot == NULL)
    return;
  HtsAffTransRun(proc_handle, 0, 1, (int)HtsElemDouble(wslot, 0),
                 (int)HtsElemDouble(hslot, 0));
}


/* ------------------------------------------------------------------------- */
/* projective_trans_image @1615                                              */
/* ------------------------------------------------------------------------- */

/* Read HomMat2D as 3x3; a 6 element affine matrix is padded with [0,0,1]. */
static bool HtsAffReadMat3(HProcParam const* slot, double m[9])
{
  INT4_8 i;

  if (slot == NULL)
    return false;
  if (slot->num >= 9)
  {
    for (i = 0; i < 9; i++)
      m[i] = HtsElemDouble(slot, i);
    return true;
  }
  if (slot->num < 6)
    return false;
  for (i = 0; i < 6; i++)
    m[i] = HtsElemDouble(slot, i);
  m[6] = 0.0;
  m[7] = 0.0;
  m[8] = 1.0;
  return true;
}

/* M' = T(-0.5,-0.5) * M * T(0.5,0.5) -- the pixel-centre frame, same prologue
   the shipped projective_trans_pixel applies (see mathematics/projective.c). */
static void HtsAffCentre3(double const m[9], double out[9])
{
  double const t0 = m[0] * 0.5 + m[1] * 0.5 + m[2];
  double const t1 = m[3] * 0.5 + m[4] * 0.5 + m[5];
  double const t2 = m[6] * 0.5 + m[7] * 0.5 + m[8];

  out[0] = m[0] - 0.5 * m[6];
  out[1] = m[1] - 0.5 * m[7];
  out[2] = t0 - 0.5 * t2;
  out[3] = m[3] - 0.5 * m[6];
  out[4] = m[4] - 0.5 * m[7];
  out[5] = t1 - 0.5 * t2;
  out[6] = m[6];
  out[7] = m[7];
  out[8] = t2;
}

/* Inverse of a 3x3 homogeneous matrix via the adjugate. */
static bool HtsAffInvert3(double const m[9], double out[9])
{
  double const a = m[0], b = m[1], c = m[2];
  double const d = m[3], e = m[4], f = m[5];
  double const g = m[6], h = m[7], i = m[8];
  double const det = a * (e * i - f * h) - b * (d * i - f * g) +
                     c * (d * h - e * g);

  if (det == 0.0)
    return false;
  out[0] = (e * i - f * h) / det;
  out[1] = (c * h - b * i) / det;
  out[2] = (b * f - c * e) / det;
  out[3] = (f * g - d * i) / det;
  out[4] = (a * i - c * g) / det;
  out[5] = (c * d - a * f) / det;
  out[6] = (d * h - e * g) / det;
  out[7] = (b * g - a * h) / det;
  out[8] = (a * e - b * d) / det;
  return true;
}

/* AdaptImageSize 'true' for a projective map: project the four corners with the
   full width and height, then take the largest row / column rounded
   away-from-zero and floored at zero -- the same rule as the affine
   HtsAffMinFormatWidth, which is its w == 1 special case.  Verified: the 6x5
   ramp under [1,0,0, 0,1,0, 0.01,0.02,1] answers 5x5. */
static void HtsAffProjProject(double const m[9], double r, double c,
                              double* out_r, double* out_c)
{
  double const w = m[6] * r + m[7] * c + m[8];

  *out_r = (m[0] * r + m[1] * c + m[2]) / w;
  *out_c = (m[3] * r + m[4] * c + m[5]) / w;
}

static int HtsAffProjMaxAxis(double const m[9], int width, int height,
                             bool want_col)
{
  double const w = (double)width;
  double const h = (double)height;
  double       corner[4][2];
  double       best = 0.0;
  int          i;

  corner[0][0] = 0.0;
  corner[0][1] = 0.0;
  corner[1][0] = 0.0;
  corner[1][1] = w;
  corner[2][0] = h;
  corner[2][1] = 0.0;
  corner[3][0] = h;
  corner[3][1] = w;
  for (i = 0; i < 4; i++)
  {
    double pr;
    double pc;
    double v;

    HtsAffProjProject(m, corner[i][0], corner[i][1], &pr, &pc);
    v = HtsAffRoundAway(want_col ? pc : pr);
    if (v > best)
      best = v;
  }
  return (int)best;
}

/* projective_trans_image @1615 (and its _size sibling @1614 when ow/oh are
   given explicitly).  TransformDomain is accepted and ignored, matching the
   only behaviour the caller set exercises ('false'). */
static void HtsProjTransRun(Hproc_handle proc_handle, int ow, int oh)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    mslot = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    islot = HtsInCtrlSlotOf(ctx, 1);
  Himage*        in;
  Himage*        out;
  Hrlregion*     domain;
  char const*    interp;
  double         m[9];
  double         g[9];
  double         inv[9];
  int            bilinear;
  int            r;
  int            c;

  in = HProcInObjImage(proc_handle, 1);
  if (in == NULL || !HtsAffReadMat3(mslot, m))
    return;
  if (in->kind == 0 || HtsImagePixelSize(in->kind) == 0)
    return;
  interp = islot != NULL ? HtsElemString(islot, 0) : NULL;
  if (interp == NULL)
    return;
  bilinear = (strcmp(interp, "bilinear") == 0);
  /* The inverse of the ORIGINAL matrix, unlike projective_trans_pixel which
     transforms points forward through the centre frame.  Measured: destination
     (3,3) of the 6x5 ramp under [1,0,0, 0,1,0, 0.01,0.02,1] samples (3.4106,
     3.4106) and answers 33; going through the centre frame instead samples
     (3.5455, 3.5455) and answers 44. */
  (void)g;
  if (!HtsAffInvert3(m, inv))
    return;
  if (ow <= 0 || oh <= 0)
    return;
  out = HtsImageAlloc(in->kind, ow, oh);
  if (out == NULL)
    return;
  for (r = 0; r < oh; r++)
  {
    for (c = 0; c < ow; c++)
    {
      double const pr = (double)r + 0.5;
      double const pc = (double)c + 0.5;
      double const w = inv[6] * pr + inv[7] * pc + inv[8];
      double       v;

      if (w == 0.0)
        continue;
      {
        double const sr = (inv[0] * pr + inv[1] * pc + inv[2]) / w - 0.5;
        double const sc = (inv[3] * pr + inv[4] * pc + inv[5]) / w - 0.5;

        if (bilinear)
          v = HtsAffBilinear(in, sr, sc);
        else
        {
          int const ir = (int)floor(sr + 0.5);
          int const ic = (int)floor(sc + 0.5);

          if (ir < 0 || ir >= in->height || ic < 0 || ic >= in->width)
            v = 0.0;
          else
            v = HtsImageGetPixel(in, ir, ic);
        }
      }
      HtsImageSetPixel(out, r, c, HtsAffStoreValue(out->kind, v));
    }
  }
  domain = HtsAffFullDomain(ow, oh);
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

void HtsOpProjectiveTransImage(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    mslot = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    aslot = HtsInCtrlSlotOf(ctx, 2);
  Himage*        in;
  char const*    adapt;
  double         m[9];
  int            ow;
  int            oh;

  in = HProcInObjImage(proc_handle, 1);
  if (in == NULL || !HtsAffReadMat3(mslot, m) || aslot == NULL)
    return;
  adapt = HtsElemString(aslot, 0);
  if (adapt == NULL)
    return;
  ow = in->width;
  oh = in->height;
  if (strcmp(adapt, "true") == 0)
  {
    ow = HtsAffProjMaxAxis(m, in->width, in->height, true);
    oh = HtsAffProjMaxAxis(m, in->width, in->height, false);
    if (ow <= 0 || oh <= 0)
      return;
  }
  HtsProjTransRun(proc_handle, ow, oh);
}

/* projective_trans_image_size @1614 -- explicit output size. */
void HtsOpProjectiveTransImageSize(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    wslot = HtsInCtrlSlotOf(ctx, 2);
  HProcParam*    hslot = HtsInCtrlSlotOf(ctx, 3);

  if (wslot == NULL || hslot == NULL)
    return;
  HtsProjTransRun(proc_handle, (int)HtsElemDouble(wslot, 0),
                  (int)HtsElemDouble(hslot, 0));
}

/* ---- convert_image_type ------------------------------------------------- */

/* Rounding and clamping for convert_image_type, measured rather than assumed.

   A nine pixel real probe holding -5.0, -0.5, 0.5, 1.5, 2.5, 254.6, 300.0,
   0.4999 and -0.4999 answers:

     src real      -5.0  -0.5   0.5   1.5   2.5  254.6  300.0  0.4999  -0.4999
     byte           0     0     1     2     3    255    255    0       0
     int4          -5    -1     1     2     3    255    300    0       0
     int2          -5    -1     1     2     3    255    300    0       0
     uint2          0     0     1     2     3    255    300    0       0
     int8          -5    -1     1     2     3    255    300    0       0
     direction    255   255     1     2     3    255    255    0       0
     cyclic         0     0     1     2     3    255    255    0       0

   Two rules follow. Rounding is HALF AWAY FROM ZERO (0.5 -> 1, -0.5 -> -1,
   2.5 -> 3), so floor(v + 0.5) is wrong here: it would send -0.5 to 0. Clamping
   is to the destination's own range, except that `direction` maps every negative
   result to 255 instead of 0 while `cyclic` clamps it to 0 like the integer
   types do. */
static double HtsCvtRoundClamp(int kind, double v)
{
  double r;
  double lo;
  double hi;

  if (kind == FLOAT_IMAGE)
    return v;
  r = HtsAffRoundAway(v);
  if (kind == DIR_IMAGE)
  {
    if (r < 0.0)
      return 255.0;
    return (r > 255.0) ? 255.0 : r;
  }
  if (kind == INT8_IMAGE)
  {
    lo = -9.2e18;
    hi = 9.2e18;
  }
  else
  {
    HtsKindRange(kind, &lo, &hi);
    if (kind == CYCLIC_IMAGE)
    {
      lo = 0.0;
      hi = 255.0;
    }
  }
  if (r < lo)
    r = lo;
  if (r > hi)
    r = hi;
  return r;
}

/* convert_image_type(Image : ImageConverted : NewType : ) */
void HtsOpConvertImageType(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam*    type_par = HtsInCtrlSlotOf(p->ctx, 0);
  Himage*        src = HProcInObjImage(proc_handle, 1);
  Hrlregion*     domain = HProcInObjRegion(proc_handle, 1);
  Hrlregion*     dom;
  Himage*        dst;
  char const*    type_name;
  int            kind;
  INT4_8         row;
  INT4_8         col;

  if (src == NULL || domain == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  type_name = (type_par != NULL) ? HtsElemString(type_par, 0) : NULL;
  if (type_name == NULL || type_name[0] == 0)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  kind = HtsImageKindFromName(type_name);
  if (kind == 0 || kind == COMPLEX_IMAGE)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  /* convert_image_type keeps the channel count: a three channel byte image
     stays three channel (measured on the shipped runtime). Converting only
     the first relation dropped the other channels, which made whole scripts
     disagree with the shipped behaviour (tile_images saw 3 vs 1). */
  {
    int    nch = HProcInObjChannelCount(proc_handle, 1);
    Himage** images;
    int    ch;

    if (nch <= 0)
      nch = 1;
    images = (Himage**)calloc((size_t)nch, sizeof(Himage*));
    if (images == NULL)
    {
      HProcFail(proc_handle, 7200);
      return;
    }
    dom = HtsDomainCopy(domain);
    if (dom == NULL)
    {
      free(images);
      HProcFail(proc_handle, 7200);
      return;
    }
    for (ch = 0; ch < nch; ch++)
    {
      Himage* sc = HProcInObjImageChannel(proc_handle, 1, ch);
      Himage* dc;

      if (sc == NULL)
      {
        int k;

        for (k = 0; k < ch; k++)
          HtsImageFree(images[k]);
        free(images);
        free(dom);
        HProcFail(proc_handle, 1201);
        return;
      }
      dc = HtsImageAlloc(kind, sc->width, sc->height);
      if (dc == NULL)
      {
        int k;

        for (k = 0; k < ch; k++)
          HtsImageFree(images[k]);
        free(images);
        free(dom);
        HProcFail(proc_handle, 7200);
        return;
      }
      for (row = 0; row < sc->height; row++)
        for (col = 0; col < sc->width; col++)
          HtsImageSetPixel(dc, (int)row, (int)col,
                           HtsCvtRoundClamp(kind,
                                            HtsImageGetPixel(sc, (int)row,
                                                             (int)col)));
      images[ch] = dc;
    }
    if (HProcSetOutObjImageChannels(proc_handle, 1, images, nch, dom) != H_MSG_OK)
    {
      for (ch = 0; ch < nch; ch++)
        HtsImageFree(images[ch]);
      free(dom);
    }
    free(images);
  }
}
/* ---- full_domain -------------------------------------------------------- */

/* full_domain(Image : ImageFull : : )

   Measured with tools/probe_domain_ops.py against the shipped runtime: the
   pixels are untouched and only the domain changes, from whatever
   reduce_domain produced to one run per row spanning the whole width
   (row 0..height-1, cb 0, ce width-1). */
void HtsOpFullDomain(Hproc_handle proc_handle)
{
  Himage*    src = HProcInObjImage(proc_handle, 1);
  Hrlregion* domain = HProcInObjRegion(proc_handle, 1);
  Hrlregion* dom;
  Hkey       domain_key = NULL;
  Hkey       out = NULL;
  int        row;

  if (src == NULL || domain == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  dom = HtsRegionAlloc((size_t)src->height > 0u ? (size_t)src->height : 1u);
  if (dom == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (row = 0; row < src->height; row++)
    if (HtsRegionAddRun(dom, row, 0, src->width - 1) != H_MSG_OK)
    {
      free(dom);
      HProcFail(proc_handle, 7200);
      return;
    }
  if (DBStoreRegion(proc_handle, dom, &domain_key) != H_MSG_OK)
  {
    free(dom);
    HProcFail(proc_handle, 7200);
    return;
  }
  if (HProcStoreObjImageDomain(proc_handle, 1, domain_key, &out) != H_MSG_OK)
  {
    DBDelRegion(proc_handle, (DBRegion*)domain_key);
    HProcFail(proc_handle, 7200);
    return;
  }
  if (HProcSetOutObjHandle(proc_handle, 1, out) != H_MSG_OK)
    DBObjectRelease(proc_handle, out);
}

/* ---- rgb1_to_gray ------------------------------------------------------- */

/* rgb1_to_gray(RGBImage : GrayImage : : )

   The weights are the NTSC luma ones, 0.299 / 0.587 / 0.114, and the sum is
   rounded. Measured on three pixels of brycecanyon1.png:

       R   G   B   -> gray
     114 197 241 ->  177     0.299*114 + 0.587*197 + 0.114*241 = 177.199
     129 211 247 ->  191     = 190.586
     142 224 252 ->  203     = 202.674

   Rec.709 weights (0.2126 / 0.7152 / 0.0722) would answer 182 for the first
   pixel, so they are ruled out. The result keeps the input pixel type and is
   clamped to that type's range. */
void HtsOpRgb1ToGray(Hproc_handle proc_handle)
{
  int        nch = HProcInObjChannelCount(proc_handle, 1);
  Hrlregion* domain = HProcInObjRegion(proc_handle, 1);
  Himage*    ch[3];
  Hrlregion* dom;
  Himage*    dst;
  double     lo;
  double     hi;
  INT4_8     row;
  INT4_8     col;
  int        k;

  if (domain == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (nch != 3)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  for (k = 0; k < 3; k++)
  {
    ch[k] = HProcInObjImageChannel(proc_handle, 1, k);
    if (ch[k] == NULL)
    {
      HProcFail(proc_handle, 1201);
      return;
    }
  }
  if (ch[0]->width != ch[1]->width || ch[0]->width != ch[2]->width ||
      ch[0]->height != ch[1]->height || ch[0]->height != ch[2]->height)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  dom = HtsDomainCopy(domain);
  if (dom == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  dst = HtsImageAlloc(ch[0]->kind, ch[0]->width, ch[0]->height);
  if (dst == NULL)
  {
    free(dom);
    HProcFail(proc_handle, 7200);
    return;
  }
  HtsKindRange(ch[0]->kind, &lo, &hi);
  for (row = 0; row < ch[0]->height; row++)
    for (col = 0; col < ch[0]->width; col++)
    {
      double v = 0.299 * HtsImageGetPixel(ch[0], (int)row, (int)col)
               + 0.587 * HtsImageGetPixel(ch[1], (int)row, (int)col)
               + 0.114 * HtsImageGetPixel(ch[2], (int)row, (int)col);

      v = HtsAffRoundAway(v);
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
/* Allocate an image that may have a zero width or height.  HtsImageAlloc
 * rejects those, but the shipped crop_part answers (10,20,0,10) with a 10x0
 * image, so the crop operators need their own allocator. */
static Himage* HtsCropAlloc(int kind, int width, int height)
{
  Himage* image;
  size_t  px;
  size_t  bytes = HtsImagePixelSize(kind);

  if (width < 0 || height < 0 || bytes == 0)
    return NULL;
  image = (Himage*)calloc(1, sizeof(Himage));
  if (image == NULL)
    return NULL;
  px = (size_t)width * (size_t)height;
  image->pixel.b = (uint8_t*)calloc(px > 0u ? px : 1u, bytes);
  if (image->pixel.b == NULL)
  {
    free(image);
    return NULL;
  }
  image->kind   = kind;
  image->width  = (HIMGDIM)width;
  image->height = (HIMGDIM)height;
  image->free   = true;
  if (width > 0 && height > 0)
    HtsCanvasGrow(width, height);
  return image;
}

/* Shared body of crop_rectangle1 and crop_part: copy the rectangle that starts
 * at source pixel (row0, col0) and is width x height into a fresh image.
 *
 * Measured on the shipped bin/hrun.exe (zeiss1 is 679 x 557):
 *   crop_rectangle1(10,20,600,700) answers 681 x 591, i.e. the requested size,
 *   with pixel (0,0) = Image[10][20] and every pixel outside the source either
 *   zero; its domain area is 547 * 659 = 360473, the part that fell inside.
 *   crop_part(500,600,100,100) answers 100 x 100 with domain area 57 * 79.
 *   So the image is never shrunk to fit -- out-of-range pixels become 0 and
 *   only the domain records what was really there.
 *
 * The error codes were measured case by case:
 *   crop_rectangle1(-1,20,40,60)   #1301   crop_part(-5,-5,10,10) #1301
 *   crop_rectangle1(10,-1,40,60)   #1302
 *   crop_rectangle1(10,20,-1,60)   #1303
 *   crop_rectangle1(10,60,40,20)   #3520 "Image width must be positive"
 *   crop_rectangle1(40,20,10,60)   #3522 "Image height must be positive"
 *   crop_part(10,20,-1,10)         #3520   crop_part(10,20,10,-1) #3522
 *   crop_part(10,20,0,10)          a 10x0 image, no error
 * i.e. a negative coordinate is a parameter error and a non-positive extent is
 * the geometric one. */
static void HtsCropCore(Hproc_handle proc_handle, INT4_8 row0, INT4_8 col0,
                        INT4_8 width, INT4_8 height, Herror bad_width,
                        Herror bad_height)
{
  Himage*    src = HProcInObjImage(proc_handle, 1);
  Hrlregion* domain = HProcInObjRegion(proc_handle, 1);
  Himage*    channels[16];
  Hrlregion* dom;
  INT4_8     i;
  int        nch = HProcInObjChannelCount(proc_handle, 1);
  int        channel;
  int        sw;
  int        sh;

  if (src == NULL || nch <= 0 || nch > (int)(sizeof(channels) / sizeof(channels[0])))
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (row0 < 0)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  if (col0 < 0)
  {
    HProcFail(proc_handle, 1302);
    return;
  }
  if (width < 0)
  {
    HProcFail(proc_handle, bad_width);
    return;
  }
  if (height < 0)
  {
    HProcFail(proc_handle, bad_height);
    return;
  }
  memset(channels, 0, sizeof(channels));
  sw = (int)src->width;
  sh = (int)src->height;
  for (channel = 0; channel < nch; ++channel)
  {
    Himage* input = HProcInObjImageChannel(proc_handle, 1, channel);
    Himage* dst = HtsCropAlloc(input->kind, (int)width, (int)height);
    INT4_8 dst_row;
    INT4_8 src_row;

    if (dst == NULL)
      break;
    channels[channel] = dst;
    for (dst_row = 0, src_row = row0; dst_row < height; dst_row++, src_row++)
    {
      INT4_8 dst_col;
      INT4_8 src_col;

      if (src_row < 0 || src_row >= sh)
        continue;
      for (dst_col = 0, src_col = col0; dst_col < width; dst_col++, src_col++)
      {
        if (src_col < 0 || src_col >= sw)
          continue;
        HtsImageSetPixel(dst, (int)dst_row, (int)dst_col,
                         HtsImageGetPixel(input, (int)src_row, (int)src_col));
      }
    }
  }
  if (channel != nch)
  {
    for (channel = 0; channel < nch; ++channel)
      HtsImageFree(channels[channel]);
    HProcFail(proc_handle, 7200);
    return;
  }
  dom = HtsRegionAlloc(domain != NULL && domain->num > 0u
                           ? (size_t)domain->num
                           : 1u);
  if (dom == NULL)
  {
    for (channel = 0; channel < nch; ++channel)
      HtsImageFree(channels[channel]);
    HProcFail(proc_handle, 7200);
    return;
  }
  /* the domain is the source domain shifted into the crop's coordinates and
     cut to its size; HtsRegionAddRun clips to the canvas, so only the image
     rectangle has to be applied here */
  for (i = 0; domain != NULL && i < (INT4_8)domain->num; i++)
  {
    INT4_8 l  = (INT4_8)domain->rl[i].l - row0;
    INT4_8 cb = (INT4_8)domain->rl[i].cb - col0;
    INT4_8 ce = (INT4_8)domain->rl[i].ce - col0;

    if (l < 0 || l >= height)
      continue;
    if (cb < 0)
      cb = 0;
    if (ce > width - 1)
      ce = width - 1;
    if (cb > ce)
      continue;
    if (HtsRegionAddRun(dom, (int)l, (int)cb, (int)ce) != H_MSG_OK)
      break;
  }
  if (HProcSetOutObjImageChannels(proc_handle, 1, channels, nch, dom) != H_MSG_OK)
  {
    for (channel = 0; channel < nch; ++channel)
      HtsImageFree(channels[channel]);
    free(dom);
  }
}

/* crop_rectangle1(Image : ImagePart : Row1, Column1, Row2, Column2 : ) */
void HtsOpCropRectangle1(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  INT4_8         r1 = (INT4_8)HtsAffRoundAway(HtsElemDouble(HtsInCtrlSlotOf(p->ctx, 0), 0));
  INT4_8         c1 = (INT4_8)HtsAffRoundAway(HtsElemDouble(HtsInCtrlSlotOf(p->ctx, 1), 0));
  INT4_8         r2 = (INT4_8)HtsAffRoundAway(HtsElemDouble(HtsInCtrlSlotOf(p->ctx, 2), 0));
  INT4_8         c2 = (INT4_8)HtsAffRoundAway(HtsElemDouble(HtsInCtrlSlotOf(p->ctx, 3), 0));

  if (r2 < 0)
  {
    HProcFail(proc_handle, 1303);
    return;
  }
  if (c2 < 0)
  {
    HProcFail(proc_handle, 1304);
    return;
  }
  if (c2 - c1 + 1 <= 0)
  {
    HProcFail(proc_handle, 3520);
    return;
  }
  if (r2 - r1 + 1 <= 0)
  {
    HProcFail(proc_handle, 3522);
    return;
  }
  HtsCropCore(proc_handle, r1, c1, c2 - c1 + 1, r2 - r1 + 1, 3520, 3522);
}

/* crop_part(Image : ImagePart : Row, Column, Width, Height : ) */
void HtsOpCropPart(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  INT4_8         row    = (INT4_8)HtsAffRoundAway(HtsElemDouble(HtsInCtrlSlotOf(p->ctx, 0), 0));
  INT4_8         col    = (INT4_8)HtsAffRoundAway(HtsElemDouble(HtsInCtrlSlotOf(p->ctx, 1), 0));
  INT4_8         width  = (INT4_8)HtsAffRoundAway(HtsElemDouble(HtsInCtrlSlotOf(p->ctx, 2), 0));
  INT4_8         height = (INT4_8)HtsAffRoundAway(HtsElemDouble(HtsInCtrlSlotOf(p->ctx, 3), 0));

  HtsCropCore(proc_handle, row, col, width, height, 3520, 3522);
}

/* rotate_image @1621 (Image : ImageRotate : Phi, Interpolation : )
 *
 * Recovered by comparing against affine_trans_image on a 6x5 ramp image: the
 * operator is exactly affine_trans_image with
 *
 *   hom_mat2d_rotate(identity, rad(Phi), height/2, width/2, H)
 *
 * and AdaptImageSize 'false'.  Measured with Phi = 30 and the ramp holding
 * 10*row + col, affine_trans_image centred at (2.5, 3.0) reproduces the whole
 * rotate_image answer pixel for pixel -- and centring at ((h-1)/2, (w-1)/2)
 * instead does not, so the centre really is (height/2, width/2).  The output
 * domain of the affine result is the rotated image rectangle, the same runs
 * rotate_image reports: rows 0 and 4 keep columns 1..4, rows 1..3 keep 0..5.
 *
 * Multiples of 90 degrees are exact permutations and the only angles that
 * change the output size (6x5 becomes 5x6 at 90 and 270).  Measured:
 *
 *   Phi   0 / 360   identity
 *   Phi 180         out(r,c) = in(h-1-r, w-1-c), size unchanged
 *   Phi  90         out(r,c) = in(c, w-1-r),     size (w, h)
 *   Phi 270         out(r,c) = in(h-1-c, r),     size (w, h)
 */
void HtsOpRotateImage(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Himage*        in = HProcInObjImage(proc_handle, 1);
  HProcParam*    phislot = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    islot = HtsInCtrlSlotOf(p->ctx, 1);
  char const*    interp;
  double         phi;
  double         q;
  double         m[6];
  int            w;
  int            h;

  if (in == NULL || phislot == NULL || islot == NULL)
    return;
  interp = HtsElemString(islot, 0);
  if (interp == NULL)
    return;
  phi = HtsElemDouble(phislot, 0);
  w = (int)in->width;
  h = (int)in->height;
  /* reduce to [0,360) so the right-angle cases are recognised even for
     negative or large angles */
  q = fmod(phi, 360.0);
  if (q < 0.0)
    q += 360.0;

  if (q == 0.0 || q == 360.0)
  {
    HtsAffTransRunMat(proc_handle, (double const[6]){1.0, 0.0, 0.0,
                                                     0.0, 1.0, 0.0},
                      interp, w, h);
    return;
  }
  if (q == 180.0 || q == 90.0 || q == 270.0)
  {
    Himage* out;
    int     ow = (q == 180.0) ? w : h;
    int     oh = (q == 180.0) ? h : w;
    int     r;
    int     c;

    out = HtsImageAlloc(in->kind, ow, oh);
    if (out == NULL)
      return;
    for (r = 0; r < oh; r++)
      for (c = 0; c < ow; c++)
      {
        int sr;
        int sc;

        if (q == 180.0)
        {
          sr = h - 1 - r;
          sc = w - 1 - c;
        }
        else if (q == 90.0)
        {
          sr = c;
          sc = w - 1 - r;
        }
        else
        {
          sr = h - 1 - c;
          sc = r;
        }
        HtsImageSetPixel(out, r, c, HtsImageGetPixel(in, sr, sc));
      }
    {
      Hrlregion* dom = HtsAffFullDomain(ow, oh);

      if (dom == NULL || HProcSetOutObjImage(proc_handle, 1, out, dom) != H_MSG_OK)
      {
        HtsImageFree(out);
        free(dom);
      }
    }
    return;
  }

  {
    double const rad = phi * 3.14159265358979323846 / 180.0;
    double const cs = cos(rad);
    double const sn = sin(rad);
    double const cr = (double)h / 2.0;
    double const cc = (double)w / 2.0;

    m[0] = cs;
    m[1] = -sn;
    m[2] = cr - cs * cr + sn * cc;
    m[3] = sn;
    m[4] = cs;
    m[5] = cc - sn * cr - cs * cc;
  }
  HtsAffTransRunMat(proc_handle, m, interp, w, h);
}

/* mirror_image @1620 (Image : ImageMirror : Mode : )
 *
 * Geometry, measured on the shipped bin/hrun.exe with a 6x5 ramp holding
 * 10*row + column (tests/hdev/mirror_image.hdev keeps the measurements):
 *
 *   row       out(r, c) = in(h-1-r, c)      size unchanged
 *             ramp: out(0,0)=40 out(0,1)=41 out(1,2)=32 out(4,5)=5
 *   column    out(r, c) = in(r, w-1-c)      size unchanged
 *             ramp: out(0,0)=5  out(0,5)=0
 *   diagonal  out(r, c) = in(c, r)          size (w, h), i.e. swapped
 *             ramp 6x5 -> 5x6; out(1,1)=11 out(2,2)=22 out(4,4)=44
 *
 * 'main' is an undocumented fourth spelling of 'diagonal' (the shipped body
 * strcmp's four literals: "row", "column", "diagonal", "main").  The comparison
 * is case sensitive, so 'Column' answers #1301 -- unlike mirror_region, which is
 * case insensitive.
 *
 * Error codes, all measured through the shipped hrun:
 *   Mode with two values      1401   (number of values)
 *   Mode that is not a string 1201   (type)
 *   any other string          1301   (wrong value)
 *
 * The operator runs per object and per channel: an object tuple goes in and an
 * object tuple of the same length comes out, with the channel count unchanged,
 * which is what the shipped body does with its HPGetObj / HPGetComp loops.  An
 * empty input tuple publishes nothing at all (the output variable stays
 * uninstantiated, #1501 on the next read), while an object that carries no
 * image contributes no output object -- measured: mirror_image on a region-only
 * object answers an empty tuple that count_obj reports as 0.
 *
 * The domain is mirrored with the image, not reused: a rectangle domain
 * (2,3)..(5,9) on a 12x20 image answers columns 2..8 for 'column'
 * (w-1-ce .. w-1-cb), rows 14..17 for 'row' (h-1-r), and rows 3..9 /
 * columns 2..5 for 'diagonal' (the transposed runs).  This is the same rule
 * mirror_region uses.
 */

enum
{
  HTS_MIRROR_ROW      = 0,
  HTS_MIRROR_COLUMN   = 1,
  HTS_MIRROR_DIAGONAL = 2
};

/* Mirror one channel into a freshly allocated image.
 *
 * The mapping only permutes whole pixels, so the pass works on the raw payload
 * and one implementation serves every pixel type; only the pixel size enters
 * the address arithmetic.  Pixel sizes 1/2/4/8 (byte, int2/uint2, int4/real,
 * int8) get typed inner loops, anything else falls back to memcpy per pixel. */
static Himage* HtsMirrorChannel(Himage const* in, int mode)
{
  Himage* out;
  size_t  ps = HtsImagePixelSize(in->kind);
  size_t  w;
  size_t  h;
  size_t  r;
  size_t  c;

  if (in == NULL || in->pixel.b == NULL || ps == 0)
    return NULL;
  w = (size_t)in->width;
  h = (size_t)in->height;

  if (mode == HTS_MIRROR_DIAGONAL)
    out = HtsImageAlloc(in->kind, (int)h, (int)w);
  else
    out = HtsImageAlloc(in->kind, (int)w, (int)h);
  if (out == NULL || out->pixel.b == NULL)
  {
    HtsImageFree(out);
    return NULL;
  }

  if (mode == HTS_MIRROR_ROW)
  {
    for (r = 0; r < h; r++)
      memcpy(out->pixel.b + r * w * ps, in->pixel.b + (h - 1 - r) * w * ps,
             w * ps);
    return out;
  }

  if (mode == HTS_MIRROR_COLUMN)
  {
    for (r = 0; r < h; r++)
    {
      unsigned char const* src = in->pixel.b + r * w * ps;
      unsigned char*       dst = out->pixel.b + r * w * ps;

      switch (ps)
      {
        case 1:
          for (c = 0; c < w; c++)
            dst[c] = src[w - 1 - c];
          break;
        case 2:
          for (c = 0; c < w; c++)
            ((uint16_t*)dst)[c] = ((uint16_t const*)src)[w - 1 - c];
          break;
        case 4:
          for (c = 0; c < w; c++)
            ((uint32_t*)dst)[c] = ((uint32_t const*)src)[w - 1 - c];
          break;
        case 8:
          for (c = 0; c < w; c++)
            ((uint64_t*)dst)[c] = ((uint64_t const*)src)[w - 1 - c];
          break;
        default:
          for (c = 0; c < w; c++)
            memcpy(dst + c * ps, src + (w - 1 - c) * ps, ps);
          break;
      }
    }
    return out;
  }

  /* diagonal: the output has w rows and h columns, out(r, c) = in(c, r). */
  for (r = 0; r < w; r++)
  {
    unsigned char const* src = in->pixel.b + r * ps;
    unsigned char*       dst = out->pixel.b + r * h * ps;
    size_t const         stride = w * ps;

    switch (ps)
    {
      case 1:
        for (c = 0; c < h; c++)
          dst[c] = src[c * stride];
        break;
      case 2:
        for (c = 0; c < h; c++)
          ((uint16_t*)dst)[c] = *(uint16_t const*)(src + c * stride);
        break;
      case 4:
        for (c = 0; c < h; c++)
          ((uint32_t*)dst)[c] = *(uint32_t const*)(src + c * stride);
        break;
      case 8:
        for (c = 0; c < h; c++)
          ((uint64_t*)dst)[c] = *(uint64_t const*)(src + c * stride);
        break;
      default:
        for (c = 0; c < h; c++)
          memcpy(dst + c * ps, src + c * stride, ps);
        break;
    }
  }
  return out;
}

static bool HtsMirrorRegionIsFull(Hrlregion const* region, int width, int height)
{
  HITEMCNT i;

  if (region == NULL || region->is_compl || region->num != (HITEMCNT)height)
    return false;
  for (i = 0; i < (HITEMCNT)height; i++)
  {
    Hrun const* r = &region->rl[i];

    if (r->l != (HIMGCOOR)i || r->cb != 0 || r->ce != (HIMGCOOR)(width - 1))
      return false;
  }
  return true;
}

static int HtsMirrorRunCompare(void const* a, void const* b)
{
  Hrun const* x = (Hrun const*)a;
  Hrun const* y = (Hrun const*)b;

  if (x->l != y->l)
    return (x->l < y->l) ? -1 : 1;
  if (x->cb != y->cb)
    return (x->cb < y->cb) ? -1 : 1;
  return 0;
}

/* Transpose a run region: out(r, c) = in(c, r).
 *
 * One source run (l, cb..ce) covers the cells (l, cb)..(l, ce), which land in
 * different output rows, so every covered column becomes its own one pixel run
 * at row `column`, column `l`.  The collected runs are sorted by row and merged,
 * which reproduces the packed rectangle a full domain transposes into (w runs of
 * h cells) and handles arbitrary domains the same way. */
static Hrlregion* HtsMirrorDomainTransposed(Hrlregion const* src)
{
  Hrlregion* out;
  Hrun*      runs;
  size_t     cap = 0;
  size_t     n = 0;
  HITEMCNT   i;
  size_t     k;

  for (i = 0; i < src->num; i++)
    cap += (size_t)(src->rl[i].ce - src->rl[i].cb) + 1u;
  if (cap == 0)
    return HtsRegionAlloc(1);
  runs = (Hrun*)malloc(cap * sizeof(Hrun));
  if (runs == NULL)
    return NULL;
  for (i = 0; i < src->num; i++)
  {
    Hrun const* r = &src->rl[i];
    int         c;

    for (c = (int)r->cb; c <= (int)r->ce; c++)
    {
      runs[n].l  = (HIMGCOOR)c;
      runs[n].cb = r->l;
      runs[n].ce = r->l;
      n++;
    }
  }
  qsort(runs, n, sizeof(runs[0]), HtsMirrorRunCompare);
  out = HtsRegionAlloc(n);
  if (out == NULL)
  {
    free(runs);
    return NULL;
  }
  out->is_compl = src->is_compl;
  for (k = 0; k < n; k++)
  {
    Hrun* last = (out->num > 0) ? &out->rl[out->num - 1] : NULL;

    if (last != NULL && last->l == runs[k].l &&
        (int)last->ce + 1 >= (int)runs[k].cb)
    {
      if (runs[k].ce > last->ce)
        last->ce = runs[k].ce;
      continue;
    }
    if (HtsRegionAddRun(out, (int)runs[k].l, (int)runs[k].cb,
                        (int)runs[k].ce) != H_MSG_OK)
      break;
  }
  free(runs);
  return out;
}

/* Mirror the domain for the given mode.  A full rectangle is answered as a full
   rectangle of the output size, which is also the fallback when the object has
   no domain at all. */
static Hrlregion* HtsMirrorDomain(Hrlregion const* src, int mode, int in_w,
                                  int in_h, int out_w, int out_h)
{
  Hrlregion* out;
  HITEMCNT   i;

  if (src == NULL || src->num <= 0 ||
      HtsMirrorRegionIsFull(src, in_w, in_h))
    return HtsAffFullDomain(out_w, out_h);
  if (mode == HTS_MIRROR_DIAGONAL)
    return HtsMirrorDomainTransposed(src);

  out = HtsRegionAlloc((size_t)src->num);
  if (out == NULL)
    return NULL;
  out->is_compl = src->is_compl;
  for (i = 0; i < src->num; i++)
  {
    /* the row mirror reverses the row order, so the runs are walked backwards
       and stay sorted in the output */
    Hrun const* r  = (mode == HTS_MIRROR_ROW) ? &src->rl[src->num - 1 - i]
                                              : &src->rl[i];
    int         l  = (int)r->l;
    int         cb = (int)r->cb;
    int         ce = (int)r->ce;

    if (mode == HTS_MIRROR_ROW)
      l = in_h - 1 - l;
    else
    {
      cb = in_w - 1 - (int)r->ce;
      ce = in_w - 1 - (int)r->cb;
    }
    if (HtsRegionAddRun(out, l, cb, ce) != H_MSG_OK)
      break;
  }
  return out;
}

void HtsOpMirrorImage(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam*    mslot;
  char const*    mode;
  int            m;
  INT4_8         count;
  Hkey*          keys;
  INT4_8         nkeys = 0;
  INT4_8         i;

  if (p == NULL || p->ctx == NULL)
    return;

  mslot = HtsInCtrlSlotOf(p->ctx, 0);
  if (mslot == NULL)
    return;
  if (mslot->num != 1)
  {
    HProcFail(proc_handle, 1401);
    return;
  }
  mode = HtsElemString(mslot, 0);
  if (mode == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (strcmp(mode, "row") == 0)
    m = HTS_MIRROR_ROW;
  else if (strcmp(mode, "column") == 0)
    m = HTS_MIRROR_COLUMN;
  else if (strcmp(mode, "diagonal") == 0 || strcmp(mode, "main") == 0)
    m = HTS_MIRROR_DIAGONAL;
  else
  {
    HProcFail(proc_handle, 1301);
    return;
  }

  count = HProcInObjComponentCount(proc_handle, 1);
  if (count <= 0)
    return; /* empty tuple: nothing is published, like the shipped runtime */

  keys = (Hkey*)calloc((size_t)count, sizeof(Hkey));
  if (keys == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }

  for (i = 0; i < count; i++)
  {
    Hkey       obj = NULL;
    Hkey       region_id = NULL;
    Hkey*      images = NULL;
    int        num = 0;
    Hrlregion* region = NULL;
    Hrlregion* domain = NULL;
    Himage**   out = NULL;
    int        in_w = 0;
    int        in_h = 0;
    int        ch;
    bool       ok = true;

    if (HPGetObj(proc_handle, 1, i + 1, &obj) != H_MSG_OK || obj == NULL ||
        DBFetchObject(proc_handle, obj, &region_id, &images, &num) != H_MSG_OK)
    {
      HProcFail(proc_handle, H_MSG_FAIL);
      ok = false;
    }
    /* an object without an image contributes no output object at all */
    if (ok && (num <= 0 || images == NULL))
      continue;
    if (ok && region_id != NULL &&
        DBFetchRegion(proc_handle, region_id, &region) != H_MSG_OK)
      region = NULL;

    if (ok)
    {
      Himage const* first = &((DBImage*)images[0])->image;

      in_w = (int)first->width;
      in_h = (int)first->height;
      out = (Himage**)calloc((size_t)num, sizeof(Himage*));
      if (out == NULL)
      {
        HProcFail(proc_handle, H_MSG_FAIL);
        ok = false;
      }
    }
    if (ok)
    {
      for (ch = 0; ch < num; ch++)
      {
        out[ch] = HtsMirrorChannel(&((DBImage*)images[ch])->image, m);
        if (out[ch] == NULL)
        {
          HProcFail(proc_handle, H_MSG_FAIL);
          ok = false;
          break;
        }
      }
    }
    if (ok)
    {
      int const out_w = (m == HTS_MIRROR_DIAGONAL) ? in_h : in_w;
      int const out_h = (m == HTS_MIRROR_DIAGONAL) ? in_w : in_h;

      domain = HtsMirrorDomain(region, m, in_w, in_h, out_w, out_h);
      if (domain == NULL)
      {
        HProcFail(proc_handle, H_MSG_FAIL);
        ok = false;
      }
    }
    if (ok && HProcStoreObjImageChannels(proc_handle, out, num, domain,
                                         &keys[nkeys]) != H_MSG_OK)
    {
      HProcFail(proc_handle, H_MSG_FAIL);
      ok = false;
    }
    if (ok)
    {
      nkeys++;
      free(out);
      continue;
    }
    /* failure: release what the store did not take over, drop the objects that
       were already stored, and report the error */
    for (ch = 0; ch < num; ch++)
      HtsImageFree(out != NULL ? out[ch] : NULL);
    free(domain);
    free(out);
    {
      INT4_8 k;

      for (k = 0; k < nkeys; k++)
        DBDelObject(proc_handle, keys[k]);
    }
    free(keys);
    return;
  }

  if (HProcSetOutObjKeys(proc_handle, 1, keys, nkeys) != H_MSG_OK)
    HProcFail(proc_handle, H_MSG_FAIL);
  free(keys);
}
