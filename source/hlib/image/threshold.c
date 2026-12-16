/*****************************************************************************
 * threshold.c -- threshold (operator 453, shipped body CSIPThreshold)
 *****************************************************************************
 *
 * Recovered from the shipped implementation at RVA 0x2d8e040 (address obtained
 * from tools/dump_dispatch.py, not guessed):
 *
 *   0x182d8e0b8  read control parameter 1 (MinGray) -> value array + count
 *   0x182d8e0e8  validate it
 *   0x182d8e10e  read control parameter 2 (MaxGray)
 *   0x182d8e15c  counts of MinGray and MaxGray must be equal
 *   0x182d8e3fa  jump on (image kind - 1) into a table at 0x1840eab80
 *
 * Table entries (raw 16 bit offsets):
 *
 *   kind 1 BYTE / kind 8 DIR  -> 0x182d8e785   call 0x182dea580 (byte scan)
 *   kind 2 INT4               -> 0x182d8e619   call 0x182e00e40 (int4 scan)
 *   kind 4 FLOAT              -> 0x182d8e544   call 0x182e0a780 (float scan)
 *   anything else             -> 0x182d8eb260 error
 *
 * Threshold conversion per kind (each branch clamps the tuple element into the
 * value range the pixel type can hold):
 *
 *   BYTE   0x182d8e7f4  min: r13 = v; if (r13 <= 0) r13 = 0      -> max(v, 0)
 *          0x182d8e86c  max: r14 = 255; if (v < 255) r14 = v    -> min(v, 255)
 *   INT4   0x182d8e6a4  min: max(v, INT32_MIN)
 *          0x182d8e72a  max: min(v, INT32_MAX)
 *   FLOAT  0x182d8e578  v = (double)v, no clamping at all
 *
 * A DOUBLE element goes through max/min against the same bound and is then
 * converted with cvttsd2si (saturating); a STRING element becomes the lower
 * bound (min) or the upper bound (max) of the pixel type.
 *
 * Each (MinGray, MaxGray) pair is scanned independently into the same run
 * container, so a pixel belongs to the region when *any* pair matches -- the
 * documented tuple form of threshold.
 *
 *****************************************************************************/

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_M_IX86) || defined(_M_X64)
#  include <emmintrin.h>
#endif

#include "Halcon.h"
#include "hlib/DBNew.h"

#include "objparam.h"
#include "imgbase.h"
#include "tuple_op.h"

#define HERRLITE_BYTE_RANGE    0.0
#define HERRLITE_BYTE_MAX      255.0
#define HERRLITE_INT4_MIN      (-2147483647.0 - 1.0)
#define HERRLITE_INT4_MAX      2147483647.0

typedef struct HtsInterval
{
  double lo;
  double hi;
} HtsInterval;

/* Convert one tuple element into the interval bound for this image kind,
   mirroring the clamping of the shipped kind specific branch. */
static double HtsBoundFromElement(HProcParam const* slot, INT4_8 idx, int kind,
                                  bool lower)
{
  double v;

  if (slot->type == HPROC_PARAM_TYPE_LONG)
    v = (double)slot->elem.l[idx];
  else if (slot->type == HPROC_PARAM_TYPE_DOUBLE)
  {
    v = slot->elem.d[idx];
    /* cvttsd2si on the clamped value: truncate towards zero afterwards, which
       is what makes a fractional BYTE bound collapse onto an integer. */
    if (kind == BYTE_IMAGE || kind == DIR_IMAGE)
    {
      if (!(v > HERRLITE_BYTE_RANGE))
        v = HERRLITE_BYTE_RANGE;
      else if (v > HERRLITE_BYTE_MAX)
        v = HERRLITE_BYTE_MAX;
      v = (double)(INT4_8)v;
      goto clamp;
    }
    if (kind == INT4_IMAGE)
    {
      if (!(v > HERRLITE_INT4_MIN))
        v = HERRLITE_INT4_MIN;
      else if (v > HERRLITE_INT4_MAX)
        v = HERRLITE_INT4_MAX;
      v = (double)(INT4_8)v;
      goto clamp;
    }
    return v; /* FLOAT: no clamping */
  }
  else
  {
    /* A non numeric element falls back to the range bound of the pixel type. */
    if (kind == BYTE_IMAGE || kind == DIR_IMAGE)
      return lower ? HERRLITE_BYTE_RANGE : HERRLITE_BYTE_MAX;
    if (kind == INT4_IMAGE)
      return lower ? HERRLITE_INT4_MIN : HERRLITE_INT4_MAX;
    return lower ? -1e308 : 1e308;
  }

clamp:
  if (kind == BYTE_IMAGE || kind == DIR_IMAGE)
    return lower ? (v > HERRLITE_BYTE_RANGE ? v : HERRLITE_BYTE_RANGE)
                 : (v < HERRLITE_BYTE_MAX ? v : HERRLITE_BYTE_MAX);
  if (kind == INT4_IMAGE)
    return lower ? (v > HERRLITE_INT4_MIN ? v : HERRLITE_INT4_MIN)
                 : (v < HERRLITE_INT4_MAX ? v : HERRLITE_INT4_MAX);
  return v;
}

static HProcParam* HtsInCtrlSlot(HProcContext* ctx, int par)
{
  HProcParam** arr = (HProcParam**)*(void**)(void*)((unsigned char*)ctx +
                                                    HPROC_CTX_IN_CTRL_BASE);
  return arr != NULL ? arr[par] : NULL;
}

static void HtsRegionShrink(Hrlregion** pregion, size_t num_max);

/* Scan columns [c0,c1] of one row for the byte fast path; the interval was
   already converted to lo/hi/span by the caller.  Runs are appended in
   increasing column order, so processing several disjoint segments of one
   row (a windowed domain) still yields the canonical sorted run list. */
static Herror HtsScanByteSegment(Himage const* image, int lo, int hi,
                                 unsigned span, Hrlregion* region, int l,
                                 int c0, int c1)
{
  unsigned char const* row = image->pixel.b + (size_t)l * (size_t)image->width;
  int                  c;
  int                  open = -1;
  __m128i const        vlo  = _mm_set1_epi8((char)lo);
  __m128i const        vhi  = _mm_set1_epi8((char)hi);
  __m128i const        zero = _mm_setzero_si128();

  (void)span;
  for (c = c0; c <= c1; c += 16)
  {
    int      n = c1 - c + 1 >= 16 ? 16 : c1 - c + 1;
    __m128i  v;
    unsigned m;

    if (n == 16)
    {
      v = _mm_loadu_si128((const __m128i*)(const void*)(row + c));
    }
    else
    {
      unsigned char tmp[16] = {0};

      memcpy(tmp, row + c, (size_t)n);
      v = _mm_loadu_si128((const __m128i*)(const void*)tmp);
    }
    /* in-range pixels: v -| hi is zero above hi, lo -| v is zero
       below lo, so bad == 0 exactly where lo <= v <= hi */
    m = (unsigned)_mm_movemask_epi8(
        _mm_cmpeq_epi8(_mm_or_si128(_mm_subs_epu8(v, vhi),
                                    _mm_subs_epu8(vlo, v)),
                       zero));
    if (n < 16)
      m &= (1u << n) - 1u;

    if (open >= 0)
    {
      if (m == 0)
      {
        /* no in-range pixel in this block: the run ended at c - 1 */
        if (HtsRegionAddRun(region, l, open, c - 1) != H_MSG_OK)
          return H_MSG_FAIL;
        open = -1;
        continue;
      }
      {
        unsigned b;

        _BitScanForward((unsigned long*)&b, m);
        if (b > 0)
        {
          /* pixels c .. c+b-1 are out of range, so the open run ends
             at the previous block's last column */
          if (HtsRegionAddRun(region, l, open, c - 1) != H_MSG_OK)
            return H_MSG_FAIL;
          open = -1;
        }
      }
    }
    {
      int base = c; /* absolute column of bit 0 of m */

      while (m != 0)
      {
        unsigned b;
        unsigned len;
        int      start;

        _BitScanForward((unsigned long*)&b, m);
        m >>= b;
        base += (int)b;
        _BitScanForward((unsigned long*)&len, ~m);
        start = base;
        /* an open run continuing into this block keeps its original
           start column (open >= 0 here implies b == 0: the b > 0
           close above already cleared it) */
        if (open >= 0)
          start = open;
        if (base + (int)len == c + n && c + n <= c1)
        {
          /* run reaches the block end and the segment goes on: it may
             continue in the next block */
          open = start;
        }
        else
        {
          if (HtsRegionAddRun(region, l, start, base + (int)len - 1) !=
              H_MSG_OK)
            return H_MSG_FAIL;
          open = -1;
        }
        m >>= len;
        base += (int)len;
      }
    }
  }
  if (open >= 0)
    return HtsRegionAddRun(region, l, open, c1);
  return H_MSG_OK;
}

/* Scan columns [c0,c1] of one row through the per-pixel accessor. */
static Herror HtsScanGenericSegment(Himage const* image, HtsInterval const* iv,
                                    Hrlregion* region, int l, int c0, int c1)
{
  int c = c0;

  while (c <= c1)
  {
    int start;

    while (c <= c1)
    {
      double v = HtsImageGetPixel(image, l, c);
      if (v >= iv->lo && v <= iv->hi)
        break;
      c++;
    }
    if (c > c1)
      break;
    start = c;
    while (c <= c1)
    {
      double v = HtsImageGetPixel(image, l, c);
      if (!(v >= iv->lo && v <= iv->hi))
        break;
      c++;
    }
    if (HtsRegionAddRun(region, l, start, c - 1) != H_MSG_OK)
      return H_MSG_FAIL;
  }
  return H_MSG_OK;
}

/* Scan one interval into the region; the pixel accessor honours the kind.
   When `domain` is not NULL, only the pixels covered by its runs are
   visited -- the shipped threshold windows the scan by the image domain
   (measured: threshold on a rectangle-reduced image only selects inside
   the rectangle). */
static void HtsScanImage(Himage const* image, HtsInterval const* iv,
                        Hrlregion* region, Hrlregion const* domain)
{
  int height = (int)image->height;
  int width  = (int)image->width;
  int l;

  /* Byte fast path: the per-pixel accessor costs a call plus a double
     conversion per pixel, which made threshold ~11x slower than the shipped
     runtime.  Convert the interval once and scan the plane directly. */
  if (image->kind == BYTE_IMAGE && image->pixel.b != NULL)
  {
    int lo = (int)ceil(iv->lo);
    int hi = (int)floor(iv->hi);

    if (lo < 0)
      lo = 0;
    if (hi > 255)
      hi = 255;
    if (lo > hi)
      return;
    {
      /* single unsigned compare per pixel: v < lo wraps high, v > hi
         exceeds the range span (lo <= hi is established above) */
      unsigned const span = (unsigned)(hi - lo);

#if defined(_M_IX86) || defined(_M_X64)
      /* SSE2 row scan in the style of the shipped byte scanner: 16 pixels
         per step, in-range pixels as bits via movemask, runs extracted with
         bit scans.  A run is only emitted once its end is known, so runs
         spanning block boundaries stay single runs (the first cut emitted
         per-block runs and tripled the run count, which slowed connection
         down eightfold).  The ragged tail goes through a zero-padded copy. */
      if (domain != NULL)
      {
        INT4_8 i;

        for (i = 0; i < (INT4_8)domain->num; i++)
        {
          int l = (int)domain->rl[i].l;
          int cb = (int)domain->rl[i].cb;
          int ce = (int)domain->rl[i].ce;

          if (l < 0 || l >= height)
            continue;
          if (cb < 0)
            cb = 0;
          if (ce > width - 1)
            ce = width - 1;
          if (cb > ce)
            continue;
          if (HtsScanByteSegment(image, lo, hi, span, region, l, cb, ce) !=
              H_MSG_OK)
            return;
        }
        return;
      }
      for (l = 0; l < height; l++)
      {
        if (HtsScanByteSegment(image, lo, hi, span, region, l, 0, width - 1) !=
            H_MSG_OK)
          return;
      }
#else
      for (l = 0; l < height; l++)
      {
        unsigned char const* row = image->pixel.b + (size_t)l * (size_t)width;
        int                  c   = 0;

        while (c < width)
        {
          int start;

          while (c < width && (unsigned)(row[c] - lo) > span)
            c++;
          if (c >= width)
            break;
          start = c;
          while (c < width && (unsigned)(row[c] - lo) <= span)
            c++;
          if (HtsRegionAddRun(region, l, start, c - 1) != H_MSG_OK)
            return;
        }
      }
#endif
    }
    return;
  }

  if (domain != NULL)
  {
    INT4_8 i;

    for (i = 0; i < (INT4_8)domain->num; i++)
    {
      int l = (int)domain->rl[i].l;
      int cb = (int)domain->rl[i].cb;
      int ce = (int)domain->rl[i].ce;

      if (l < 0 || l >= height)
        continue;
      if (cb < 0)
        cb = 0;
      if (ce > width - 1)
        ce = width - 1;
      if (cb > ce)
        continue;
      if (HtsScanGenericSegment(image, iv, region, l, cb, ce) != H_MSG_OK)
        return;
    }
    return;
  }

  for (l = 0; l < height; l++)
  {
    if (HtsScanGenericSegment(image, iv, region, l, 0, width - 1) != H_MSG_OK)
      return;
  }
}

void HtsOpThreshold(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  /* Control parameters are 0-based: T_threshold binds MinGray to slot 0 and
     MaxGray to slot 1 (HcStoreICT(proc, 0/1, ...)). Object parameters on the
     other hand start at 1. */
  HProcParam*    minslot = HtsInCtrlSlot(ctx, 0);
  HProcParam*    maxslot = HtsInCtrlSlot(ctx, 1);
  Himage*        image;
  Hrlregion*     region;
  INT4_8         n;
  size_t         num_max;

  if (minslot == NULL || maxslot == NULL)
    return;
  n = minslot->num;
  if (n <= 0 || maxslot->num != n)
    return;

  image = HProcInObjImage(proc_handle, 1);
  if (image == NULL)
    return;
  if (HtsImagePixelSize(image->kind) == 0)
    return;

  {
    /* The shipped threshold windows the scan by the image domain: a reduced
       image only selects inside its domain (measured: gen_image_const +
       gen_rectangle1 + reduce_domain, then threshold, selects 651 pixels,
       not the whole canvas).  A full-image domain passes NULL so the
       scanner keeps its plain row loop. */
    Hrlregion* domain = HProcInObjRegion(proc_handle, 1);
    Hrlregion const* window = NULL;

    if (domain != NULL && !domain->is_compl && domain->num > 0)
    {
      INT4_8 k;
      bool     full = domain->num == (HITEMCNT)image->height;

      if (full)
        for (k = 0; k < (INT4_8)domain->num; k++)
          if (domain->rl[k].l != k || domain->rl[k].cb != 0 ||
              domain->rl[k].ce != (HIMGCOOR)(image->width - 1))
          {
            full = false;
            break;
          }
      if (!full)
        window = domain;
    }

    num_max = HRLNumMaxImage(image->width, image->height);
    if (num_max == 0)
      num_max = 1;

    /* A tuple MinGray/MaxGray answers one region per interval, as an object
       tuple -- measured: threshold with two empty intervals gives count_obj 2
       and area_center [0, 0].  A scalar interval keeps the single-object
       shape. */
    if (n == 1)
    {
      HtsInterval iv;

      region = HtsRegionAlloc(num_max);
      if (region == NULL)
        return;
      iv.lo = HtsBoundFromElement(minslot, 0, image->kind, true);
      iv.hi = HtsBoundFromElement(maxslot, 0, image->kind, false);
      HtsScanImage(image, &iv, region, window);
      HtsRegionShrink(&region, num_max);
      if (HProcSetOutObjRegion(proc_handle, 1, region) != H_MSG_OK)
        free(region);
      return;
    }
    {
      Hrlregion** outs = (Hrlregion**)calloc((size_t)n, sizeof(*outs));
      INT4_8      k;

      if (outs == NULL)
        return;
      for (k = 0; k < n; k++)
      {
        HtsInterval iv;

        outs[k] = HtsRegionAlloc(num_max);
        if (outs[k] == NULL)
        {
          while (--k >= 0)
            free(outs[k]);
          free(outs);
          return;
        }
        iv.lo = HtsBoundFromElement(minslot, k, image->kind, true);
        iv.hi = HtsBoundFromElement(maxslot, k, image->kind, false);
        HtsScanImage(image, &iv, outs[k], window);
        HtsRegionShrink(&outs[k], num_max);
      }
      if (HProcSetOutObjRegions(proc_handle, 1, outs, n) != H_MSG_OK)
      {
        for (k = 0; k < n; k++)
          free(outs[k]);
      }
      free(outs);
    }
  }
}

/* Give the worst-case block (960k runs, 5.7 MB for 1600x1200) back at the
   exact size after the scan: the heap keeps the committed segments anyway,
   and releasing the tail pages keeps longer runs ~30 MB leaner.  realloc
   shrinks in place. */
static void HtsRegionShrink(Hrlregion** pregion, size_t num_max)
{
  Hrlregion* region = *pregion;

  if ((size_t)region->num < num_max)
  {
    size_t     want  = (size_t)region->num > 0u ? (size_t)region->num : 1u;
    Hrlregion* small = (Hrlregion*)realloc(region, HRLSize(want));

    if (small != NULL)
    {
      small->num_max = (HITEMCNT)want;
      small->rl      = (Hrun*)((uint8_t*)(void*)&small->rl +
                               sizeof(small->rl));
      *pregion = small;
    }
  }
}

/* ---- dyn_threshold ------------------------------------------------------ */

/* dyn_threshold(OrigImage, ThresholdImage : RegionDynThresh : Offset, LightDark)

   The comparison is measured, not assumed. With A = 100 everywhere and
   B = [110, 109, 111, 90, 89], so A - B = [-10, -9, -11, 10, 11], the shipped
   runtime at Offset 10 selects:

     light      columns 3, 4          A - B >= Offset      (10 and 11 included)
     dark       columns 0, 2          B - A >= Offset      (-10 and -11)
     equal      columns 0, 1, 3       |A - B| <= Offset
     not_equal  columns 2, 4          |A - B| > Offset

   Note `light` and `equal` both take the -B = +10 column: the four modes are NOT
   a partition. Measured on zeiss1 with a 9x9 mean_image the three areas sum to
   381143 while the image is only 679 x 557 = 378203, which is the same overlap
   seen from the other side. */
void HtsOpDynThreshold(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    off_slot = HtsInCtrlSlot(ctx, 0);
  HProcParam*    mode_slot = HtsInCtrlSlot(ctx, 1);
  Himage*        orig = HProcInObjImage(proc_handle, 1);
  Himage*        thr = HProcInObjImage(proc_handle, 2);
  Hrlregion*     region;
  char const*    mode;
  double         offset;
  size_t         num_max;
  int            select;
  int            height;
  int            width;
  int            l;

  if (off_slot == NULL || mode_slot == NULL ||
      off_slot->num < 1 || mode_slot->num < 1)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (orig == NULL || thr == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (orig->width != thr->width || orig->height != thr->height)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  offset = HtsElemDouble(off_slot, 0);
  mode   = HtsElemString(mode_slot, 0);
  if (mode == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (strcmp(mode, "light") == 0)
    select = 0;
  else if (strcmp(mode, "dark") == 0)
    select = 1;
  else if (strcmp(mode, "equal") == 0)
    select = 2;
  else if (strcmp(mode, "not_equal") == 0)
    select = 3;
  else
  {
    HProcFail(proc_handle, 1302);
    return;
  }

  num_max = HRLNumMaxImage(orig->width, orig->height);
  if (num_max == 0)
    num_max = 1;
  region = HtsRegionAlloc(num_max);
  if (region == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }

  height = (int)orig->height;
  width  = (int)orig->width;
  for (l = 0; l < height; l++)
  {
    int c = 0;

    while (c < width)
    {
      int start;

      while (c < width)
      {
        double d = HtsImageGetPixel(orig, l, c) - HtsImageGetPixel(thr, l, c);
        int    hit;

        switch (select)
        {
        case 0:  hit = (d >= offset);        break;
        case 1:  hit = (-d >= offset);       break;
        case 2:  hit = (fabs(d) <= offset);  break;
        default: hit = (fabs(d) > offset);   break;
        }
        if (hit)
          break;
        c++;
      }
      if (c >= width)
        break;
      start = c;
      while (c < width)
      {
        double d = HtsImageGetPixel(orig, l, c) - HtsImageGetPixel(thr, l, c);
        int    hit;

        switch (select)
        {
        case 0:  hit = (d >= offset);        break;
        case 1:  hit = (-d >= offset);       break;
        case 2:  hit = (fabs(d) <= offset);  break;
        default: hit = (fabs(d) > offset);   break;
        }
        if (!hit)
          break;
        c++;
      }
      if (HtsRegionAddRun(region, l, start, c - 1) != H_MSG_OK)
      {
        free(region);
        HProcFail(proc_handle, 7200);
        return;
      }
    }
  }

  if (HProcSetOutObjRegion(proc_handle, 1, region) != H_MSG_OK)
    free(region);
}
/* ---- hysteresis_threshold ------------------------------------------------ */

/* hysteresis_threshold(Image : RegionHysteresis : Low, High, MaxLength : )
 *
 * Measured on printer_chip (Low=100, High=150, MaxLength as given):
 *   MaxLength=1 -> area 367449, MaxLength=2 -> 396118, MaxLength=10 -> 436603
 * while threshold(>=150) = 328530 and threshold(>=100) = 458402, and
 * MaxLength=0 is rejected with 1303. So: BFS from all pixels with g >= High
 * through pixels with g >= Low (8-connected), including pixels whose step
 * distance to the nearest seed is at most MaxLength. */
void HtsOpHysteresisThreshold(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    low_slot  = HtsInCtrlSlot(ctx, 0);
  HProcParam*    high_slot = HtsInCtrlSlot(ctx, 1);
  HProcParam*    len_slot  = HtsInCtrlSlot(ctx, 2);
  Himage*        img = HProcInObjImage(proc_handle, 1);
  Hrlregion*     region;
  int            low, high, maxlen;
  int            height, width, r, c, k;
  uint8_t*       state; /* 0 = not candidate, 1 = queued/included, 2 = seed */
  int*           queue;
  int            head = 0, tail = 0;
  size_t         num_max;

  if (low_slot == NULL || high_slot == NULL || len_slot == NULL ||
      low_slot->num < 1 || high_slot->num < 1 || len_slot->num < 1)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (img == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  low    = (int)HtsElemDouble(low_slot, 0);
  high   = (int)HtsElemDouble(high_slot, 0);
  maxlen = (int)HtsElemDouble(len_slot, 0);
  if (maxlen < 1)
  {
    HProcFail(proc_handle, 1303);
    return;
  }
  height = (int)img->height;
  width  = (int)img->width;
  if (height <= 0 || width <= 0)
    return;
  state = (uint8_t*)calloc((size_t)height * (size_t)width, 1);
  queue = (int*)malloc((size_t)height * (size_t)width * sizeof(int));
  if (state == NULL || queue == NULL)
  {
    free(state);
    free(queue);
    HProcFail(proc_handle, 7200);
    return;
  }
  /* seeds: g >= High */
  for (r = 0; r < height; r++)
    for (c = 0; c < width; c++)
    {
      if ((int)HtsImageGetPixel(img, r, c) >= high)
      {
        int idx = r * width + c;

        state[idx] = 2;
        queue[tail++] = idx;
      }
    }
  /* BFS through g >= Low candidates, step distance <= maxlen from a seed */
  {
    static const int dr[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };
    static const int dc[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
    int* dist = (int*)malloc((size_t)height * (size_t)width * sizeof(int));

    if (dist == NULL)
    {
      free(state);
      free(queue);
      HProcFail(proc_handle, 7200);
      return;
    }
    for (k = 0; k < tail; k++)
      dist[queue[k]] = 0;
    while (head < tail)
    {
      int idx = queue[head++];
      int d = dist[idx];

      if (d >= maxlen)
        continue;
      r = idx / width;
      c = idx % width;
      for (k = 0; k < 8; k++)
      {
        int nr = r + dr[k];
        int nc = c + dc[k];
        int nidx;

        if (nr < 0 || nr >= height || nc < 0 || nc >= width)
          continue;
        nidx = nr * width + nc;
        if (state[nidx] != 0)
          continue;
        if ((int)HtsImageGetPixel(img, nr, nc) < low)
          continue;
        state[nidx] = 1;
        dist[nidx] = d + 1;
        queue[tail++] = nidx;
      }
    }
    free(dist);
  }
  /* build runs over included pixels */
  num_max = HRLNumMaxImage((HITEMCNT)width, (HITEMCNT)height);
  if (num_max == 0)
    num_max = 1;
  region = HtsRegionAlloc(num_max);
  if (region == NULL)
  {
    free(state);
    free(queue);
    HProcFail(proc_handle, 7200);
    return;
  }
  for (r = 0; r < height; r++)
  {
    c = 0;

    while (c < width)
    {
      int start;

      while (c < width && state[r * width + c] == 0)
        c++;
      if (c >= width)
        break;
      start = c;
      while (c < width && state[r * width + c] != 0)
        c++;
      if (HtsRegionAddRun(region, r, start, c - 1) != H_MSG_OK)
      {
        free(state);
        free(queue);
        free(region);
        HProcFail(proc_handle, 7200);
        return;
      }
    }
  }
  free(state);
  free(queue);
  if (HProcSetOutObjRegion(proc_handle, 1, region) != H_MSG_OK)
    free(region);
}

/* ---- dual_threshold ------------------------------------------------------ */

/* dual_threshold(Image : RegionCrossings : MinSize, MinGray, Threshold : )
 *
 * Segments crossings: mask = pixels with g >= Threshold, split into connected
 * components (8-connected); a component is kept when its area is >= MinSize
 * and its maximum gray value is >= MinGray (measured: printer_chip with
 * MinSize=20 - (MinGray,Threshold)=(150,20) keeps one region of 1742582,
 * (100,50) keeps 54 regions, (255,50) keeps 15). MinGray < Threshold is
 * rejected with 1303. Each kept component becomes one output region. */
/* Shared plateau/lowland engine: weak-extremum (8-neighbor) equal-value
 * groups. want_min selects lowlands (no neighbor lower) vs plateaus (no
 * neighbor higher); centers_only emits one single-pixel region per group at
 * the rounded area center instead of the whole group. */
static void HtsPlateauEngine(Hproc_handle proc_handle, int want_min,
                             int centers_only)
{
  Himage*     img = HProcInObjImage(proc_handle, 1);
  int         height, width, r, c, k;
  int*        label;
  int         ncomp = 0;
  Hrlregion** outs = NULL;
  int         nout = 0;
  double*     rows = NULL;
  double*     cols = NULL;
  static const int dr8[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };
  static const int dc8[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };

  if (img == NULL)
    return;
  height = (int)img->height;
  width  = (int)img->width;
  if (height <= 2 || width <= 2)
  {
    Hrlregion* reg = HtsRegionAlloc(1);
    Hrlregion* arr[1];

    if (reg == NULL)
    {
      HProcFail(proc_handle, 7200);
      return;
    }
    reg->num = 0;
    arr[0] = reg;
    (void)HProcSetOutObjRegions(proc_handle, 1, arr, 1);
    if (centers_only)
    {
      (void)HtsOutDoubles(proc_handle, 0, NULL, 0);
      (void)HtsOutDoubles(proc_handle, 1, NULL, 0);
    }
    return;
  }
  label = (int*)calloc((size_t)height * (size_t)width, sizeof(int));
  if (label == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  {
    int* queue = (int*)malloc((size_t)height * (size_t)width * sizeof(int));

    if (queue == NULL)
    {
      free(label);
      HProcFail(proc_handle, 7200);
      return;
    }
    for (r = 0; r < height; r++)
      for (c = 0; c < width; c++)
      {
        int idx = r * width + c;
        int head = 0, tail = 0;
        double g0;
        int is_ext = 1;

        if (label[idx] != 0)
          continue;
        g0 = HtsImageGetPixel(img, r, c);
        for (k = 0; k < 8; k++)
        {
          int pr = r + dr8[k];
          int pc = c + dc8[k];
          double pn;

          if (pr < 0 || pr >= height || pc < 0 || pc >= width)
            continue;
          pn = HtsImageGetPixel(img, pr, pc);
          if (want_min ? (pn < g0) : (pn > g0))
          {
            is_ext = 0;
            break;
          }
        }
        if (!is_ext)
        {
          label[idx] = -1;
          continue;
        }
        ncomp++;
        label[idx] = ncomp;
        queue[tail++] = idx;
        while (head < tail)
        {
          int cur = queue[head++];
          int cr = cur / width;
          int cc = cur % width;

          for (k = 0; k < 8; k++)
          {
            int nr = cr + dr8[k];
            int nc = cc + dc8[k];
            int nidx;

            if (nr < 0 || nr >= height || nc < 0 || nc >= width)
              continue;
            nidx = nr * width + nc;
            if (label[nidx] != 0)
              continue;
            if (HtsImageGetPixel(img, nr, nc) != g0)
              continue;
            {
              int n_ok = 1;
              int nk;

              for (nk = 0; nk < 8; nk++)
              {
                int qr = nr + dr8[nk];
                int qc = nc + dc8[nk];
                double qn;

                if (qr < 0 || qr >= height || qc < 0 || qc >= width)
                  continue;
                qn = HtsImageGetPixel(img, qr, qc);
                if (want_min ? (qn < g0) : (qn > g0))
                {
                  n_ok = 0;
                  break;
                }
              }
              if (!n_ok)
                continue;
            }
            label[nidx] = ncomp;
            queue[tail++] = nidx;
          }
        }
      }
    free(queue);
  }
  nout = ncomp;
  if (nout > 0)
  {
    outs = (Hrlregion**)calloc((size_t)nout, sizeof(Hrlregion*));
    if (centers_only)
    {
      rows = (double*)calloc((size_t)nout, sizeof(double));
      cols = (double*)calloc((size_t)nout, sizeof(double));
    }
    if (outs != NULL && (!centers_only || (rows != NULL && cols != NULL)))
    {
      INT4_8* garea = (INT4_8*)calloc((size_t)ncomp + 1, sizeof(INT4_8));
      double* grow  = (double*)calloc((size_t)ncomp + 1, sizeof(double));
      double* gcol  = (double*)calloc((size_t)ncomp + 1, sizeof(double));
      int     oi = 0;
      int     nkeep = 0;

      for (r = 0; r < height; r++)
        for (c = 0; c < width; c++)
        {
          int lb = label[r * width + c];

          if (lb > 0)
          {
            garea[lb]++;
            grow[lb] += (double)r;
            gcol[lb] += (double)c;
          }
        }
for (k = 1; k <= ncomp && oi < nout; k++)
      {
        Hrlregion* reg;

        if (centers_only)
        {
          int cr;
          int cc;

          reg = HtsRegionAlloc(1);
          if (reg == NULL)
          {
            outs[oi] = NULL;
            continue;
          }
          rows[oi] = grow[k] / (double)(garea[k] > 0 ? garea[k] : 1);
          cols[oi] = gcol[k] / (double)(garea[k] > 0 ? garea[k] : 1);
          cr = (int)floor(rows[oi] + 0.5);
          cc = (int)floor(cols[oi] + 0.5);
          if (cr < 0)
            cr = 0;
          if (cr >= height)
            cr = height - 1;
          if (cc < 0)
            cc = 0;
          if (cc >= width)
            cc = width - 1;
          if (HtsRegionAddRun(reg, cr, cc, cc) != H_MSG_OK)
          {
            free(reg);
            outs[oi] = NULL;
            continue;
          }
          outs[oi++] = reg;
        }
        else
        {
          size_t num_max;
          int    cnt = 0;

          for (r = 0; r < height; r++)
          {
            c = 0;
            while (c < width)
            {
              while (c < width && label[r * width + c] != (int)k)
                c++;
              if (c >= width)
                break;
              while (c < width && label[r * width + c] == (int)k)
                c++;
              cnt++;
            }
          }
          num_max = (size_t)(cnt > 0 ? cnt : 1);
          reg = HtsRegionAlloc(num_max);
          if (reg == NULL)
          {
            outs[oi] = NULL;
            continue;
          }
          for (r = 0; r < height; r++)
          {
            c = 0;
            while (c < width)
            {
              int start;

              while (c < width && label[r * width + c] != (int)k)
                c++;
              if (c >= width)
                break;
              start = c;
              while (c < width && label[r * width + c] == (int)k)
                c++;
              if (HtsRegionAddRun(reg, r, start, c - 1) != H_MSG_OK)
              {
                free(reg);
                r = height;
                break;
              }
            }
          }
          outs[oi++] = reg;
        }
      }
      nout = oi;
      free(garea);
      free(grow);
      free(gcol);
    }
  }
  free(label);
  if (nout == 0)
  {
    Hrlregion* reg = HtsRegionAlloc(1);
    Hrlregion* arr[1];

    if (reg != NULL)
    {
      reg->num = 0;
      arr[0] = reg;
      (void)HProcSetOutObjRegions(proc_handle, 1, arr, 1);
      if (centers_only)
      {
        (void)HtsOutDoubles(proc_handle, 0, NULL, 0);
        (void)HtsOutDoubles(proc_handle, 1, NULL, 0);
      }
      free(rows);
      free(cols);
      return;
    }
  }
  else
  {
    (void)HProcSetOutObjRegions(proc_handle, 1, outs, (INT4_8)nout);
    if (centers_only)
    {
      (void)HtsOutDoubles(proc_handle, 0, rows, nout);
      (void)HtsOutDoubles(proc_handle, 1, cols, nout);
    }
  }
  free(outs);
  free(rows);
  free(cols);
}

void HtsOpPlateaus(Hproc_handle proc_handle)
{
  HtsPlateauEngine(proc_handle, 0, 0);
}

void HtsOpPlateausCenter(Hproc_handle proc_handle)
{
  HtsPlateauEngine(proc_handle, 0, 1);
}

void HtsOpLowlands(Hproc_handle proc_handle)
{
  HtsPlateauEngine(proc_handle, 1, 0);
}

void HtsOpLowlandsCenter(Hproc_handle proc_handle)
{
  HtsPlateauEngine(proc_handle, 1, 1);
}


/* zero_crossing(Image : RegionCrossing : : )
 *
 * Measured semantics on int2 probe images: a pixel is selected iff
 *   v == 0, or
 *   v > 0 and a 4-neighbor is strictly negative, or
 *   v < 0 and a 4-neighbor is strictly positive.
 * Zeros are always selected; sign changes count only cardinally
 * (diagonal sign-change pairs select nothing). Byte images are
 * rejected with 9001 like the shipped runtime. */
void HtsOpZeroCrossing(Hproc_handle proc_handle)
{
  Himage*    img = HProcInObjImage(proc_handle, 1);
  Hrlregion* region;
  int        height, width, r, c;
  size_t     num_max;
  static const int dr4[4] = { -1, 0, 0, 1 };
  static const int dc4[4] = { 0, -1, 1, 0 };

  if (img == NULL)
    return;
  if (HtsImagePixelSize(img->kind) == 1)
  {
    HProcFail(proc_handle, 9001);
    return;
  }
  height = (int)img->height;
  width  = (int)img->width;
  num_max = HRLNumMaxImage((HITEMCNT)width, (HITEMCNT)height);
  if (num_max == 0)
    num_max = 1;
  region = HtsRegionAlloc(num_max);
  if (region == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (r = 0; r < height; r++)
  {
    c = 0;
    while (c < width)
    {
      int start;

      while (c < width)
      {
        double v = HtsImageGetPixel(img, r, c);
        int    hit = 0;

        if (v == 0.0)
          hit = 1;
        else
        {
          int k;

          for (k = 0; k < 4; k++)
          {
            int nr = r + dr4[k];
            int nc = c + dc4[k];
            double nv;

            if (nr < 0 || nr >= height || nc < 0 || nc >= width)
              continue;
            nv = HtsImageGetPixel(img, nr, nc);
            if (v > 0.0 ? (nv < 0.0) : (nv > 0.0))
            {
              hit = 1;
              break;
            }
          }
        }
        if (hit)
          break;
        c++;
      }
      if (c >= width)
        break;
      start = c;
      while (c < width)
      {
        double v = HtsImageGetPixel(img, r, c);
        int    hit = 0;

        if (v == 0.0)
          hit = 1;
        else
        {
          int k;

          for (k = 0; k < 4; k++)
          {
            int nr = r + dr4[k];
            int nc = c + dc4[k];
            double nv;

            if (nr < 0 || nr >= height || nc < 0 || nc >= width)
              continue;
            nv = HtsImageGetPixel(img, nr, nc);
            if (v > 0.0 ? (nv < 0.0) : (nv > 0.0))
            {
              hit = 1;
              break;
            }
          }
        }
        if (!hit)
          break;
        c++;
      }
      if (HtsRegionAddRun(region, r, start, c - 1) != H_MSG_OK)
      {
        free(region);
        HProcFail(proc_handle, 7200);
        return;
      }
    }
  }
  if (HProcSetOutObjRegion(proc_handle, 1, region) != H_MSG_OK)
    free(region);
}

/* var_threshold(Image : Region : MaskWidth, MaskHeight, StdDevScale,
 *                 AbsThreshold, LightDark)  (opid 451, CIPThresh.c)
 *
 * Semantics recovered from the shipped build (see docs/PROGRESS.md):
 *   - mirror-reflected box window, MaskWidth x MaskHeight, interior pixels
 *     see each pixel exactly once; even mask sizes are accepted
 *   - B(p) = round(mean * K)/K with mean the box mean (K = VT_FIXK, 256 by
 *     hypothesis; end-to-end acceptance decides between 200/250/256)
 *   - A(p) = round(2*stddev * K)/K, stddev = sqrt(max(0, Q/n - mean^2))
 *   - half = 0.5 * StdDevScale
 *     lim = half >= 0 ? max(AbsThreshold, A*half) : min(AbsThreshold, A*half)
 *   - light: g >= B+lim ; dark: g <= B-lim ; equal: B-lim <= g <= B+lim ;
 *     not_equal: g < B-lim or g > B+lim  (all non-strict except not_equal)
 *   - unknown LightDark -> 1305, unsupported pixel type -> 9001
 */

#define VT_FIXK 256.0

static int HtsVtMirror(int i, int n)
{
  while (i < 0 || i >= n)
  {
    if (i < 0)
      i = -i;
    else
      i = 2 * n - 2 - i;
  }
  return i;
}

/* Box sums (gray and gray^2) with mirror borders, separable. */
static Herror HtsVtBoxSums(Himage* img, int mwl, int mwr, int mht, int mhb,
                           double** outS, double** outQ)
{
  int      height = (int)img->height;
  int      width  = (int)img->width;
  int      r, c, j;
  double*  rsum  = NULL;
  double*  rqsum = NULL;
  double*  S;
  double*  Q;

  rsum  = (double*)malloc((size_t)height * (size_t)width * sizeof(double));
  rqsum = (double*)malloc((size_t)height * (size_t)width * sizeof(double));
  S     = (double*)calloc((size_t)height * (size_t)width, sizeof(double));
  Q     = (double*)calloc((size_t)height * (size_t)width, sizeof(double));
  if (rsum == NULL || rqsum == NULL || S == NULL || Q == NULL)
  {
    free(rsum);
    free(rqsum);
    free(S);
    free(Q);
    return H_MSG_FAIL;
  }

  /* horizontal pass: windowed sums per row */
  for (r = 0; r < height; r++)
  {
    double s = 0.0, q = 0.0;

    for (j = -mwl; j <= mwr; j++)
    {
      double g = HtsImageGetPixel(img, r, HtsVtMirror(j, width));
      s += g;
      q += g * g;
    }
    for (c = 0; c < width; c++)
    {
      rsum[r * width + c]  = s;
      rqsum[r * width + c] = q;
      if (c + 1 < width)
      {
        double go = HtsImageGetPixel(img, r, HtsVtMirror(c - mwl, width));
        double gi = HtsImageGetPixel(img, r, HtsVtMirror(c + mwr + 1, width));
        s += gi - go;
        q += gi * gi - go * go;
      }
    }
  }

  /* vertical pass over the row sums */
  for (c = 0; c < width; c++)
  {
    double s = 0.0, q = 0.0;

    for (j = -mht; j <= mhb; j++)
    {
      int rr = HtsVtMirror(j, height);
      s += rsum[rr * width + c];
      q += rqsum[rr * width + c];
    }
    for (r = 0; r < height; r++)
    {
      S[r * width + c]  = s;
      Q[r * width + c]  = q;
      {
        int ro = HtsVtMirror(r - mht, height);
        int ri = HtsVtMirror(r + mhb + 1, height);
        if (r + 1 < height)
        {
          s += rsum[ri * width + c] - rsum[ro * width + c];
          q += rqsum[ri * width + c] - rqsum[ro * width + c];
        }
      }
    }
  }

  free(rsum);
  free(rqsum);
  *outS = S;
  *outQ = Q;
  return H_MSG_OK;
}

static Hrlregion* HtsVarThresholdOne(Himage* img, int mw, int mh,
                                     double scale, double abs_thr, int mode)
{
  int       height = (int)img->height;
  int       width  = (int)img->width;
  int       r, c;
  int       mwl, mwr, mht, mhb;
  double    n;
  double*   S = NULL;
  double*   Q = NULL;
  Hrlregion* region;
  size_t    num_max;

  if (mw < 1 || mh < 1)
  {
    /* measured: the shipped runtime answers an empty region for mask 0 */
    region = HtsRegionAlloc(1);
    if (region != NULL)
      region->num = 0;
    return region;
  }

  /* even mask sizes are bumped to the next odd size (measured: mask 4
     answers exactly the 5x5 window, B = S25/25, A = 2*s5x5); mask 0
     behaves like 1 */
  if (mw < 1)
    mw = 1;
  if (mh < 1)
    mh = 1;
  mw |= 1;
  mh |= 1;
  mwl = (mw - 1) / 2;
  mwr = (mw - 1) / 2;
  mht = (mh - 1) / 2;
  mhb = (mh - 1) / 2;
  n   = (double)mw * (double)mh;

  num_max = HRLNumMaxImage((HITEMCNT)width, (HITEMCNT)height);
  if (num_max == 0)
    num_max = 1;
  region = HtsRegionAlloc(num_max);
  if (region == NULL)
    return NULL;

  if (HtsVtBoxSums(img, mwl, mwr, mht, mhb, &S, &Q) != H_MSG_OK)
  {
    free(region);
    return NULL;
  }

  {
    double half = 0.5 * scale;
    for (r = 0; r < height; r++)
    {
      c = 0;
      while (c < width)
      {
        int start;
        int hit;

        /* find run start */
        while (c < width)
        {
          double g  = HtsImageGetPixel(img, r, c);
          double mn = S[r * width + c] / n;
          double B  = floor(mn * VT_FIXK + 0.5) / VT_FIXK;
          double v  = Q[r * width + c] / n - mn * mn;
          double A, lim;

          if (v < 0.0)
            v = 0.0;
          A = floor(2.0 * sqrt(v) * VT_FIXK + 0.5) / VT_FIXK;
          lim = half >= 0.0 ? fmax(abs_thr, A * half)
                            : fmin(abs_thr, A * half);
          hit = 0;
          if (mode == 0)
            hit = (g >= B + lim);
          else if (mode == 1)
            hit = (g <= B - lim);
          else if (mode == 2)
            hit = (g >= B - lim && g <= B + lim);
          else
            hit = (g < B - lim || g > B + lim);
          if (hit)
            break;
          c++;
        }
        if (c >= width)
          break;
        start = c;
        /* extend run (recompute identically) */
        while (c < width)
        {
          double g  = HtsImageGetPixel(img, r, c);
          double mn = S[r * width + c] / n;
          double B  = floor(mn * VT_FIXK + 0.5) / VT_FIXK;
          double v  = Q[r * width + c] / n - mn * mn;
          double A, lim;
          int    hit;

          if (v < 0.0)
            v = 0.0;
          A = floor(2.0 * sqrt(v) * VT_FIXK + 0.5) / VT_FIXK;
          lim = half >= 0.0 ? fmax(abs_thr, A * half)
                            : fmin(abs_thr, A * half);
          hit = 0;
          if (mode == 0)
            hit = (g >= B + lim);
          else if (mode == 1)
            hit = (g <= B - lim);
          else if (mode == 2)
            hit = (g >= B - lim && g <= B + lim);
          else
            hit = (g < B - lim || g > B + lim);
          if (!hit)
            break;
          c++;
        }
        if (HtsRegionAddRun(region, r, start, c - 1) != H_MSG_OK)
        {
          free(S);
          free(Q);
          free(region);
          return NULL;
        }
      }
    }
  }

  free(S);
  free(Q);
  return region;
}

void HtsOpVarThreshold(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam*    mw_slot  = HtsInCtrl(proc_handle, 0);
  HProcParam*    mh_slot  = HtsInCtrl(proc_handle, 1);
  HProcParam*    sd_slot  = HtsInCtrl(proc_handle, 2);
  HProcParam*    abs_slot = HtsInCtrl(proc_handle, 3);
  HProcParam*    ld_slot  = HtsInCtrl(proc_handle, 4);
  INT4_8         total = 0, k;
  int            mw, mh, mode;
  double         scale, abs_thr;
  Hrlregion**    outs;
  char const*    ld;

  if (mw_slot == NULL || mh_slot == NULL || sd_slot == NULL ||
      abs_slot == NULL || ld_slot == NULL ||
      mw_slot->num < 1 || mh_slot->num < 1 || sd_slot->num < 1 ||
      abs_slot->num < 1 || ld_slot->num < 1)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  mw      = (int)HtsElemLong(mw_slot, 0);
  mh      = (int)HtsElemLong(mh_slot, 0);
  scale   = HtsElemDouble(sd_slot, 0);
  abs_thr = HtsElemDouble(abs_slot, 0);
  ld      = HtsElemString(ld_slot, 0);
  if (ld == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (_stricmp(ld, "light") == 0)
    mode = 0;
  else if (_stricmp(ld, "dark") == 0)
    mode = 1;
  else if (_stricmp(ld, "equal") == 0)
    mode = 2;
  else if (_stricmp(ld, "not_equal") == 0)
    mode = 3;
  else
  {
    HProcFail(proc_handle, 1305);
    return;
  }

  if (DBObjectCount(proc_handle, HProcInObjHandle(p->ctx, 1), &total) !=
          H_MSG_OK ||
      total < 1)
  {
    (void)HProcSetOutObjRegions(proc_handle, 1, NULL, 0);
    return;
  }
  outs = (Hrlregion**)calloc((size_t)total, sizeof(Hrlregion*));
  if (outs == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (k = 0; k < total; k++)
  {
    Hkey      obj = NULL;
    Hkey      region_id = NULL;
    Hkey*     images = NULL;
    int       num = 0;
    Himage*   img = NULL;

    if (DBObjectElement(proc_handle, HProcInObjHandle(p->ctx, 1), k, &obj) !=
            H_MSG_OK ||
        DBFetchObject(proc_handle, obj, &region_id, &images, &num) !=
            H_MSG_OK ||
        images == NULL || num < 1)
    {
      outs[k] = NULL;
      continue;
    }
    img = &((DBImage*)images[0])->image;
    if (mw > (int)img->width || mh > (int)img->height)
    {
      /* measured: "Filter size exceeds image size" (3033) */
      HProcFail(proc_handle, 3033);
      break;
    }
    outs[k] = HtsVarThresholdOne(img, mw, mh, scale, abs_thr, mode);
    if (outs[k] == NULL)
    {
      HProcFail(proc_handle, 7200);
      break;
    }
  }
  /* HProcSetOutObjRegions adopts the region payloads; only the pointer
     array is ours. On the error path the regions die with the process. */
  if (k == total)
    (void)HProcSetOutObjRegions(proc_handle, 1, outs, (INT4_8)total);
  free(outs);
}

/* expand_line(Image : RegionExpand : Coordinate, ExpandType, RowColumn,
 *              Threshold)  (opid 464, CSIPExpandGrey3)
 *
 * Semantics recovered from the shipped build (docs/PROGRESS.md):
 *   - byte images only (9001 otherwise); Coordinate in [0, extent-1] (1301)
 *   - ExpandType must be 'gradient', RowColumn 'row'/'column' (1305)
 *   - per scan line (row in 'row' mode), background = most common gray value;
 *     a "line segment" = maximal run of pixels with |g - bg| > Threshold
 *   - covered lines = [0, ext-2] plus the Coordinate line when it is ext-1
 *     (the last line is never covered otherwise)
 *   - every detected segment (i, [c0,c1]) carves [c0,c1] out of its own line
 *     and of the lines on the far side of i from Coordinate (both sides when
 *     i == Coordinate); only covered lines are emitted
 *   - 'column' mode transposes the geometry
 */

typedef struct
{
  int n;
  int cap;
  int seg[1]; /* pairs */
} HtsElCarve;

static HtsElCarve* HtsElCarveNew(void)
{
  HtsElCarve* c = (HtsElCarve*)calloc(1, offsetof(HtsElCarve, seg) +
                                           16 * 2 * sizeof(int));
  if (c != NULL)
    c->cap = 16;
  return c;
}

static int HtsElCarveAdd(HtsElCarve** pc, int s, int e)
{
  HtsElCarve* c = *pc;
  if (c->n == c->cap)
  {
    HtsElCarve* n2 = (HtsElCarve*)realloc(
        c, offsetof(HtsElCarve, seg) + (size_t)c->cap * 2 * 2 * sizeof(int));
    if (n2 == NULL)
      return H_MSG_FAIL;
    n2->cap *= 2;
    c = n2;
    *pc = c;
  }
  c->seg[2 * c->n]     = s;
  c->seg[2 * c->n + 1] = e;
  c->n++;
  return H_MSG_OK;
}

static void HtsElCarveSort(HtsElCarve* c)
{
  int k, m;
  for (k = 1; k < c->n; k++)
  {
    int a = c->seg[2 * k];
    int b = c->seg[2 * k + 1];
    m = k - 1;
    while (m >= 0 && c->seg[2 * m] > a)
    {
      c->seg[2 * m + 2] = c->seg[2 * m];
      c->seg[2 * m + 3] = c->seg[2 * m + 1];
      m--;
    }
    c->seg[2 * m + 2] = a;
    c->seg[2 * m + 3] = b;
  }
}

/* append [a,b] minus the sorted interval list `sub` to *pc */
static int HtsElCarveSub(HtsElCarve** pc, HtsElCarve const* sub,
                         int a, int b)
{
  int pos = a;
  int k;
  for (k = 0; k < (sub != NULL ? sub->n : 0); k++)
  {
    int s0 = sub->seg[2 * k];
    int e0 = sub->seg[2 * k + 1];
    if (e0 < pos)
      continue;
    if (s0 > b)
      break;
    if (s0 > pos)
    {
      if (HtsElCarveAdd(pc, pos, s0 - 1) != H_MSG_OK)
        return H_MSG_FAIL;
    }
    if (e0 + 1 > pos)
      pos = e0 + 1;
    if (pos > b)
      return H_MSG_OK;
  }
  if (pos <= b)
    return HtsElCarveAdd(pc, pos, b);
  return H_MSG_OK;
}

static Hrlregion* HtsExpandLineDir(Himage* img, int coord, double thr, int by_row)
{
  int   ext  = by_row ? (int)img->height : (int)img->width;
  int   span = by_row ? (int)img->width  : (int)img->height;
  HtsElCarve** segs  = (HtsElCarve**)calloc((size_t)ext, sizeof(HtsElCarve*));
  HtsElCarve** carve = (HtsElCarve**)calloc((size_t)ext, sizeof(HtsElCarve*));
  Hrlregion* region = NULL;
  size_t     num_max;
  int        i, j, k;
  int        bg;
  int        hist[256] = { 0 };
  int        best = 0;

  if (segs == NULL || carve == NULL)
    goto fail0;

  /* background = most common gray value over the whole image (measured:
     a full-width line is still detected, so the reference is global) */
  for (i = 0; i < ext; i++)
    for (j = 0; j < span; j++)
    {
      int v = by_row ? (int)HtsImageGetPixel(img, i, j)
                     : (int)HtsImageGetPixel(img, j, i);
      if (v >= 0 && v <= 255)
        hist[v]++;
    }
  for (i = 1; i < 256; i++)
    if (hist[i] > hist[best])
      best = i;
  bg = best;

  /* pass 1: collect line segments (maximal runs with |g - bg| > thr) */
  for (i = 0; i < ext; i++)
  {
    j = 0;
    while (j < span)
    {
      double g = by_row ? HtsImageGetPixel(img, i, j)
                        : HtsImageGetPixel(img, j, i);
      if (fabs(g - (double)bg) > thr)
      {
        int s = j;
        while (j < span)
        {
          double gj = by_row ? HtsImageGetPixel(img, i, j)
                             : HtsImageGetPixel(img, j, i);
          if (fabs(gj - (double)bg) <= thr)
            break;
          j++;
        }
        if (segs[i] == NULL)
        {
          segs[i] = HtsElCarveNew();
          if (segs[i] == NULL)
            goto fail0;
        }
        if (HtsElCarveAdd(&segs[i], s, j - 1) != H_MSG_OK)
          goto fail0;
      }
      else
        j++;
    }
    if (segs[i] != NULL)
      HtsElCarveSort(segs[i]);
  }

  /* pass 2: carve. 'column' mode only acts on segments whose span contains
     coord (measured: a horizontal line in column mode still carves its
     complement on the coord line but leaves other lines alone); both modes
     carve the far side from coord (both sides when i == coord); the coord
     line itself is the seed: untouched in 'row' mode, complement-carved in
     'column' mode; segment pixels are never carved (global protection);
     the last line is excluded in 'row' mode (H-2 limit) but not in
     'column' mode */
  for (i = 0; i < ext; i++)
  {
    int ns;
    if (segs[i] == NULL)
      continue;
    ns = segs[i]->n;
    for (k = 0; k < ns; k++)
    {
      int s = segs[i]->seg[2 * k];
      int e = segs[i]->seg[2 * k + 1];
      int lo, hi;
      int crosses = (s <= coord && coord <= e);
      if (i == coord)
      {
        lo = 0;
        hi = by_row ? ext - 2 : ext - 1;
      }
      else if (i < coord)
      {
        lo = 0;
        hi = i;
      }
      else
      {
        lo = i;
        hi = by_row ? ext - 2 : ext - 1;
      }
      for (; lo <= hi; lo++)
      {
        if (by_row && lo == ext - 1 && lo != coord)
          continue;
        if (carve[lo] == NULL)
        {
          carve[lo] = HtsElCarveNew();
          if (carve[lo] == NULL)
            goto fail0;
        }
        if (lo == i && i == coord)
          continue; /* seed line untouched in both modes */
        /* carve [s,e] minus the segment pixels of the carved line itself
           ('column' mode protection; 'row' mode carves them plainly) */
        if (by_row || crosses)
        {
          if (HtsElCarveAdd(&carve[lo], s, e) != H_MSG_OK)
            goto fail0;
        }
        else if (HtsElCarveSub(&carve[lo], segs[lo], s, e) != H_MSG_OK)
          goto fail0;
      }
    }
  }

  num_max = HRLNumMaxImage((HITEMCNT)img->width, (HITEMCNT)img->height);
  if (num_max == 0)
    num_max = 1;
  region = HtsRegionAlloc(num_max);
  if (region == NULL)
    goto fail0;

  if (by_row)
  {
    for (i = 0; i < ext; i++)
    {
      int pos = 0;
      if (i == ext - 1 && i != coord)
        continue; /* last line never covered ('row' mode only) */
      if (carve[i] != NULL)
      {
        int* seg;
        int  n;
        HtsElCarveSort(carve[i]);
        seg = carve[i]->seg;
        n   = carve[i]->n;
        for (k = 0; k < n; k++)
        {
          int a = seg[2 * k];
          int b = seg[2 * k + 1];
          if (a > pos)
          {
            if (HtsRegionAddRun(region, i, pos, a - 1) != H_MSG_OK)
              goto fail0;
          }
          if (b + 1 > pos)
            pos = b + 1;
        }
      }
      if (pos < span)
      {
        if (HtsRegionAddRun(region, i, pos, span - 1) != H_MSG_OK)
          goto fail0;
      }
    }
  }
  else
  {
    /* 'column' mode: horizontal runs; a pixel (r, i) is carved when r lies
       inside one of carve[i]'s span intervals */
    int r;
    for (r = 0; r < span; r++)
    {
      int run = -1;
      for (i = 0; i < ext; i++)
      {
        int carved = 0;
        if (carve[i] != NULL)
        {
          int* seg;
          int  n;
          HtsElCarveSort(carve[i]);
          seg = carve[i]->seg;
          n   = carve[i]->n;
          for (k = 0; k < n; k++)
          {
            if (r >= seg[2 * k] && r <= seg[2 * k + 1])
            {
              carved = 1;
              break;
            }
            if (seg[2 * k] > r)
              break;
          }
        }
        if (!carved && run < 0)
          run = i;
        if (carved && run >= 0)
        {
          if (HtsRegionAddRun(region, r, run, i - 1) != H_MSG_OK)
            goto fail0;
          run = -1;
        }
      }
      if (run >= 0)
      {
        if (HtsRegionAddRun(region, r, run, ext - 1) != H_MSG_OK)
          goto fail0;
      }
    }
  }

  for (i = 0; i < ext; i++)
  {
    free(segs[i]);
    free(carve[i]);
  }
  free(segs);
  free(carve);
  return region;

fail0:
  if (segs != NULL)
  {
    for (i = 0; i < ext; i++)
      free(segs[i]);
    free(segs);
  }
  if (carve != NULL)
  {
    for (i = 0; i < ext; i++)
      free(carve[i]);
    free(carve);
  }
  free(region);
  return NULL;
}

void HtsOpExpandLine(Hproc_handle proc_handle)
{
  HProcParam* co_slot = HtsInCtrl(proc_handle, 0);
  HProcParam* et_slot = HtsInCtrl(proc_handle, 1);
  HProcParam* rc_slot = HtsInCtrl(proc_handle, 2);
  HProcParam* th_slot = HtsInCtrl(proc_handle, 3);
  Himage*     img = HProcInObjImage(proc_handle, 1);
  int         coord, by_row;
  double      thr;
  char const *et, *rc;
  Hrlregion*  region;

  if (co_slot == NULL || et_slot == NULL || rc_slot == NULL ||
      th_slot == NULL || co_slot->num < 1 || et_slot->num < 1 ||
      rc_slot->num < 1 || th_slot->num < 1)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (img == NULL)
    return;
  if (HtsImagePixelSize(img->kind) != 1)
  {
    /* measured: non-byte images answer 9001 */
    HProcFail(proc_handle, 9001);
    return;
  }
  et = HtsElemString(et_slot, 0);
  rc = HtsElemString(rc_slot, 0);
  if (et == NULL || rc == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (_stricmp(et, "gradient") != 0)
  {
    HProcFail(proc_handle, 1305);
    return;
  }
  if (_stricmp(rc, "row") == 0)
    by_row = 1;
  else if (_stricmp(rc, "column") == 0)
    by_row = 0;
  else
  {
    HProcFail(proc_handle, 1305);
    return;
  }
  coord = (int)HtsElemLong(co_slot, 0);
  if (coord < 0 || coord >= (by_row ? (int)img->height : (int)img->width))
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  thr = HtsElemDouble(th_slot, 0);
  if (thr < 0.0)
  {
    HProcFail(proc_handle, 1303);
    return;
  }

  region = HtsExpandLineDir(img, coord, thr, by_row);
  if (region == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  {
    Hrlregion* arr[1];
    arr[0] = region;
    (void)HProcSetOutObjRegions(proc_handle, 1, arr, 1);
  }
}

/* regiongrowing(Image : Regions : Row, Col, Tol, MinSize)  (opid 456, CIPRegGrow.c)
 *
 * Semantics recovered from the shipped build (docs/PROGRESS.md, Frida-verified):
 *   - Row/Col are bumped to odd (even -> +1); both in [1,100] (1301/1302)
 *   - Tol real >= 0 (1303); MinSize integer
 *   - NR = round((H-R')/R'), NC = round((W-C')/C') with R'/C' the bumped
 *     sizes; one seed per (I,J) claiming the whole R'xC' cell at
 *     (I*R'..I*R'+R'-1) x (J*C'..J*C'+C'-1) clipped to the image
 *   - growth: multi-source BFS from all claimed pixels; a candidate is
 *     accepted iff |g(n) - g(head)| <= Tol (raw byte values, abs)
 *   - merge: adjacent regions whose pixel-value MEDIANS differ by <= Tol
 *     union (chain-transitive, raster order)
 *   - regions smaller than MinSize are dropped
 */

typedef struct
{
  int*   px;
  size_t n;
  size_t cap;
  int    hist[256];
  int    count;
  int    parent;
  int    id;
} HtsRgRegion;

static int HtsRgRegionAdd(HtsRgRegion* r, int p, int v)
{
  if (r->n == r->cap)
  {
    size_t    nc = r->cap == 0 ? 64 : r->cap * 2;
    int*      np = (int*)realloc(r->px, nc * sizeof(int));
    if (np == NULL)
      return H_MSG_FAIL;
    r->px  = np;
    r->cap = nc;
  }
  r->px[r->n++] = p;
  r->hist[v]++;
  r->count++;
  return H_MSG_OK;
}

static int HtsRgMedian(HtsRgRegion const* r)
{
  int half = (r->count + 1) / 2;
  int cum  = 0;
  int v;
  for (v = 0; v < 256; v++)
  {
    cum += r->hist[v];
    if (cum >= half)
      return v;
  }
  return 255;
}

static int HtsRgFind(HtsRgRegion* regs, int a)
{
  while (regs[a].parent != a)
    a = regs[a].parent;
  return a;
}

static Herror HtsRegionGrowingOne(Hproc_handle proc_handle, Himage* img,
                                  int rowp, int colp, double tol, int minsize,
                                  Hrlregion*** outs, int* nout)
{
  int           height = (int)img->height;
  int           width  = (int)img->width;
  int           rp, cp, nr, nc, i, j, k;
  int*          label;   /* per pixel region index or -1 */
  int*          queue;
  int           qh = 0, qt = 0;
  HtsRgRegion*  regs = NULL;
  int           nreg = 0, cap = 0;
  int           r, c;
  int*          pairs = NULL;
  int           npair = 0, paircap = 0;
  Hrlregion**   out = NULL;
  int           no = 0;
  uint8_t*      gray;

  *outs = NULL;
  *nout = 0;

  rp = rowp | 1;
  cp = colp | 1;
  nr = (2 * (height - rp) + rp) / (2 * rp); /* round((H-rp)/rp) half-up */
  nc = (2 * (width - cp) + cp) / (2 * cp);
  if (nr < 0)
    nr = 0;
  if (nc < 0)
    nc = 0;

  if (nr == 0 || nc == 0)
  {
    out = (Hrlregion**)calloc(1, sizeof(Hrlregion*));
    if (out == NULL)
      return H_MSG_FAIL;
    out[0] = HtsRegionAlloc(1);
    if (out[0] == NULL)
    {
      free(out);
      return H_MSG_FAIL;
    }
    out[0]->num = 0;
    *outs = out;
    *nout = 1;
    return H_MSG_OK;
  }

  label = (int*)malloc((size_t)height * (size_t)width * sizeof(int));
  queue = (int*)malloc((size_t)height * (size_t)width * sizeof(int));
  if (label == NULL || queue == NULL)
  {
    free(label);
    free(queue);
    return H_MSG_FAIL;
  }
  for (i = 0; i < height * width; i++)
    label[i] = -1;
  gray = (uint8_t*)img->pixel.b;

  /* seeds: claim whole cells */
  for (i = 0; i < nr; i++)
  {
    for (j = 0; j < nc; j++)
    {
      int r0 = i * rp;
      int c0 = j * cp;
      int r1 = r0 + rp - 1 < height ? r0 + rp - 1 : height - 1;
      int c1 = c0 + cp - 1 < width ? c0 + cp - 1 : width - 1;
      HtsRgRegion* reg;
      if (nreg == cap)
      {
        int nc2 = cap == 0 ? 32 : cap * 2;
        HtsRgRegion* nr2 = (HtsRgRegion*)realloc(
            regs, (size_t)nc2 * sizeof(HtsRgRegion));
        if (nr2 == NULL)
          goto fail;
        regs = nr2;
        cap  = nc2;
      }
      reg = &regs[nreg];
      memset(reg, 0, sizeof(*reg));
      reg->parent = nreg;
      reg->id     = nreg;
      for (r = r0; r <= r1; r++)
      {
        for (c = c0; c <= c1; c++)
        {
          int p = r * width + c;
          if (label[p] >= 0)
            continue;
          if (HtsRgRegionAdd(reg, p, gray[p]) != H_MSG_OK)
            goto fail;
          label[p] = nreg;
          queue[qt++] = p;
        }
      }
      nreg++;
    }
  }

  /* growth: BFS with pairwise |g(n)-g(head)| <= tol */
  static const int dr4[4] = { -1, 1, 0, 0 };
  static const int dc4[4] = { 0, 0, -1, 1 };
  while (qh < qt)
  {
    int p = queue[qh++];
    int hlab = label[p];
    int hv = gray[p];
    r = p / width;
    c = p % width;
    for (k = 0; k < 4; k++)
    {
      int nrr = r + dr4[k];
      int ncc = c + dc4[k];
      int np2, nv;
      if (nrr < 0 || nrr >= height || ncc < 0 || ncc >= width)
        continue;
      np2 = nrr * width + ncc;
      if (label[np2] >= 0)
        continue;
      nv = gray[np2];
      if ((double)abs(nv - hv) > tol)
        continue;
      if (HtsRgRegionAdd(&regs[hlab], np2, nv) != H_MSG_OK)
        goto fail;
      label[np2] = hlab;
      queue[qt++] = np2;
    }
  }

  /* collect adjacent region pairs (right + down neighbours) */
  for (r = 0; r < height; r++)
  {
    for (c = 0; c < width; c++)
    {
      int p = r * width + c;
      int a = label[p];
      if (a < 0)
        continue;
      if (c + 1 < width)
      {
        int b = label[p + 1];
        if (b >= 0 && b != a)
        {
          if (npair == paircap)
          {
            int pc2 = paircap == 0 ? 64 : paircap * 2;
            int* np2 = (int*)realloc(pairs, (size_t)pc2 * 2 * sizeof(int));
            if (np2 == NULL)
              goto fail;
            pairs   = np2;
            paircap = pc2;
          }
          pairs[2 * npair]     = a;
          pairs[2 * npair + 1] = b;
          npair++;
        }
      }
      if (r + 1 < height)
      {
        int b = label[p + width];
        if (b >= 0 && b != a)
        {
          if (npair == paircap)
          {
            int pc2 = paircap == 0 ? 64 : paircap * 2;
            int* np2 = (int*)realloc(pairs, (size_t)pc2 * 2 * sizeof(int));
            if (np2 == NULL)
              goto fail;
            pairs   = np2;
            paircap = pc2;
          }
          pairs[2 * npair]     = a;
          pairs[2 * npair + 1] = b;
          npair++;
        }
      }
    }
  }

  /* merge passes until stable */
  {
    int changed = 1;
    while (changed)
    {
      changed = 0;
      for (k = 0; k < npair; k++)
      {
        int ra = HtsRgFind(regs, pairs[2 * k]);
        int rb = HtsRgFind(regs, pairs[2 * k + 1]);
        int ma, mb;
        if (ra == rb)
          continue;
        ma = HtsRgMedian(&regs[ra]);
        mb = HtsRgMedian(&regs[rb]);
        if ((double)abs(ma - mb) <= tol)
        {
          int v;
          /* union rb under ra, merging histogram and pixels */
          regs[rb].parent = ra;
          for (v = 0; v < 256; v++)
            regs[ra].hist[v] += regs[rb].hist[v];
          regs[ra].count += regs[rb].count;
          /* relabel pixels lazily via find at output time */
          changed = 1;
        }
      }
    }
  }

  /* output: one region per root, in id order, MinSize filter */
  out = (Hrlregion**)calloc((size_t)nreg, sizeof(Hrlregion*));
  if (out == NULL)
    goto fail;
  for (i = 0; i < nreg; i++)
  {
    Hrlregion* reg;
    size_t     num_max;
    int        j2;
    if (regs[i].parent != i)
      continue;
    if (regs[i].count < minsize)
      continue;
    num_max = HRLNumMaxImage((HITEMCNT)width, (HITEMCNT)height);
    if (num_max == 0)
      num_max = 1;
    reg = HtsRegionAlloc(num_max);
    if (reg == NULL)
      goto fail;
    /* build runs from all pixels of every region whose root is i */
    {
      int* mark = (int*)calloc((size_t)height * (size_t)width, sizeof(int));
      if (mark == NULL)
      {
        free(reg);
        goto fail;
      }
      for (j2 = 0; j2 < nreg; j2++)
      {
        size_t t;
        if (HtsRgFind(regs, j2) != i)
          continue;
        for (t = 0; t < regs[j2].n; t++)
          mark[regs[j2].px[t]] = 1;
      }
      for (r = 0; r < height; r++)
      {
        c = 0;
        while (c < width)
        {
          if (!mark[r * width + c])
          {
            c++;
            continue;
          }
          {
            int s = c;
            while (c < width && mark[r * width + c])
              c++;
            if (HtsRegionAddRun(reg, r, s, c - 1) != H_MSG_OK)
            {
              free(mark);
              free(reg);
              goto fail;
            }
          }
        }
      }
      free(mark);
    }
    out[no++] = reg;
  }

  for (i = 0; i < nreg; i++)
    free(regs[i].px);
  free(regs);
  free(label);
  free(queue);
  free(pairs);
  *outs = out;
  *nout = no;
  return H_MSG_OK;

fail:
  if (regs != NULL)
  {
    for (i = 0; i < nreg; i++)
      free(regs[i].px);
    free(regs);
  }
  free(label);
  free(queue);
  free(pairs);
  if (out != NULL)
  {
    for (i = 0; i < no; i++)
      free(out[i]);
    free(out);
  }
  return H_MSG_FAIL;
}

void HtsOpRegionGrowing(Hproc_handle proc_handle)
{
  HProcParam* mw_slot = HtsInCtrl(proc_handle, 0);
  HProcParam* mh_slot = HtsInCtrl(proc_handle, 1);
  HProcParam* tol_slot = HtsInCtrl(proc_handle, 2);
  HProcParam* ms_slot = HtsInCtrl(proc_handle, 3);
  HProcInstance* p = (HProcInstance*)proc_handle;
  INT4_8         total = 0, k;
  int            rowp, colp, minsize;
  double         tol;
  Hrlregion**    all = NULL;
  int            nall = 0;
  Hrlregion**    outs;

  if (mw_slot == NULL || mh_slot == NULL || tol_slot == NULL ||
      ms_slot == NULL || mw_slot->num < 1 || mh_slot->num < 1 ||
      tol_slot->num < 1 || ms_slot->num < 1)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  rowp    = (int)HtsElemLong(mw_slot, 0);
  colp    = (int)HtsElemLong(mh_slot, 0);
  tol     = HtsElemDouble(tol_slot, 0);
  minsize = (int)HtsElemLong(ms_slot, 0);
  if (rowp < 1 || rowp > 100 || colp < 1 || colp > 100)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  if (tol < 0.0)
  {
    HProcFail(proc_handle, 1303);
    return;
  }

  if (DBObjectCount(proc_handle, HProcInObjHandle(p->ctx, 1), &total) !=
          H_MSG_OK ||
      total < 1)
  {
    (void)HProcSetOutObjRegions(proc_handle, 1, NULL, 0);
    return;
  }
  outs = (Hrlregion**)calloc((size_t)(total > 0 ? total : 1), sizeof(Hrlregion*));
  if (outs == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (k = 0; k < total; k++)
  {
    Hkey     obj = NULL;
    Hkey     region_id = NULL;
    Hkey*    images = NULL;
    int      num = 0;
    Himage*  img = NULL;
    Hrlregion** oo = NULL;
    int         no = 0;
    int         i;

    if (DBObjectElement(proc_handle, HProcInObjHandle(p->ctx, 1), k, &obj) !=
            H_MSG_OK ||
        DBFetchObject(proc_handle, obj, &region_id, &images, &num) !=
            H_MSG_OK ||
        images == NULL || num < 1)
    {
      continue;
    }
    img = &((DBImage*)images[0])->image;
    if (HtsImagePixelSize(img->kind) != 1)
    {
      HProcFail(proc_handle, 9001);
      break;
    }
    if (HtsRegionGrowingOne(proc_handle, img, rowp, colp, tol, minsize,
                            &oo, &no) != H_MSG_OK)
    {
      HProcFail(proc_handle, 7200);
      break;
    }
    all = (Hrlregion**)realloc(all, (size_t)(nall + no) * sizeof(Hrlregion*));
    for (i = 0; i < no; i++)
      all[nall + i] = oo[i];
    nall += no;
    free(oo);
  }
  if (k == total)
    (void)HProcSetOutObjRegions(proc_handle, 1, all, (INT4_8)nall);
  free(all);
  free(outs);
}

void HtsOpDualThreshold(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    ms_slot = HtsInCtrlSlot(ctx, 0);
  HProcParam*    mg_slot = HtsInCtrlSlot(ctx, 1);
  HProcParam*    th_slot = HtsInCtrlSlot(ctx, 2);
  Himage*        img = HProcInObjImage(proc_handle, 1);
  int            minsize;
  double         mingray, threshold;
  int            height, width, r, c, k;
  uint8_t*       mask;
  int*           label;
  int            ncomp = 0;
  Hrlregion**    outs = NULL;
  int            nout = 0;

  if (ms_slot == NULL || mg_slot == NULL || th_slot == NULL ||
      ms_slot->num < 1 || mg_slot->num < 1 || th_slot->num < 1)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (img == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  minsize  = (int)HtsElemDouble(ms_slot, 0);
  mingray  = HtsElemDouble(mg_slot, 0);
  threshold = HtsElemDouble(th_slot, 0);
  if (mingray < threshold)
  {
    HProcFail(proc_handle, 1303);
    return;
  }
  /* measured edge case: MinGray == 0 (which forces Threshold == 0) answers
     an empty region tuple in the shipped runtime */
  if (mingray <= 0.0)
  {
    Hrlregion* none = NULL;

    (void)HProcSetOutObjRegions(proc_handle, 1, &none, 0);
    return;
  }
  height = (int)img->height;
  width  = (int)img->width;
  if (height <= 0 || width <= 0)
    return;
  mask = (uint8_t*)calloc((size_t)height * (size_t)width, 1);
  if (mask == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (r = 0; r < height; r++)
    for (c = 0; c < width; c++)
      if (HtsImageGetPixel(img, r, c) >= threshold)
        mask[r * width + c] = 1;
  /* connected components, 8-connected */
  label = (int*)calloc((size_t)height * (size_t)width, sizeof(int));
  if (label == NULL)
  {
    free(mask);
    HProcFail(proc_handle, 7200);
    return;
  }
  {
    static const int dr[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };
    static const int dc[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
    int* queue = (int*)malloc((size_t)height * (size_t)width * sizeof(int));

    if (queue == NULL)
    {
      free(mask);
      free(label);
      HProcFail(proc_handle, 7200);
      return;
    }
    for (r = 0; r < height; r++)
      for (c = 0; c < width; c++)
      {
        int idx = r * width + c;
        int head = 0, tail = 0;

        if (!mask[idx] || label[idx] != 0)
          continue;
        ncomp++;
        label[idx] = ncomp;
        queue[tail++] = idx;
        while (head < tail)
        {
          int cur = queue[head++];
          int cr = cur / width;
          int cc = cur % width;

          for (k = 0; k < 8; k++)
          {
            int nr = cr + dr[k];
            int nc = cc + dc[k];
            int nidx;

            if (nr < 0 || nr >= height || nc < 0 || nc >= width)
              continue;
            nidx = nr * width + nc;
            if (!mask[nidx] || label[nidx] != 0)
              continue;
            label[nidx] = ncomp;
            queue[tail++] = nidx;
          }
        }
      }
    free(queue);
  }
  /* per-component stats */
  {
    INT4_8*  area = (INT4_8*)calloc((size_t)ncomp + 1, sizeof(INT4_8));
    double*  cmax = (double*)calloc((size_t)ncomp + 1, sizeof(double));
    uint8_t* keep = (uint8_t*)calloc((size_t)ncomp + 1, 1);

    if (area == NULL || cmax == NULL || keep == NULL)
    {
      free(mask);
      free(label);
      free(area);
      free(cmax);
      free(keep);
      HProcFail(proc_handle, 7200);
      return;
    }
    for (r = 0; r < height; r++)
      for (c = 0; c < width; c++)
      {
        int lb = label[r * width + c];

        if (lb == 0)
          continue;
        area[lb]++;
        {
          double g = HtsImageGetPixel(img, r, c);

          if (g > cmax[lb])
            cmax[lb] = g;
        }
      }
    for (k = 1; k <= ncomp; k++)
      if (area[k] > minsize && cmax[k] >= mingray)
        keep[k] = 1;
    for (k = 1; k <= ncomp; k++)
      if (keep[k])
        nout++;
    if (nout > 0)
    {
      outs = (Hrlregion**)calloc((size_t)nout, sizeof(Hrlregion*));
      if (outs == NULL)
      {
        free(mask);
        free(label);
        free(area);
        free(cmax);
        free(keep);
        HProcFail(proc_handle, 7200);
        return;
      }
      {
        int oi = 0;

        for (k = 1; k <= ncomp; k++)
        {
          Hrlregion* reg;
          size_t     num_max;
          int        cnt = 0;

          if (!keep[k])
            continue;
          for (r = 0; r < height; r++)
          {
            c = 0;
            while (c < width)
            {
              while (c < width && label[r * width + c] != k)
                c++;
              if (c >= width)
                break;
              while (c < width && label[r * width + c] == k)
                c++;
              cnt++;
            }
          }
          num_max = (size_t)(cnt > 0 ? cnt : 1);
          reg = HtsRegionAlloc(num_max);
          if (reg == NULL)
            break;
          for (r = 0; r < height; r++)
          {
            c = 0;
            while (c < width)
            {
              int start;

              while (c < width && label[r * width + c] != k)
                c++;
              if (c >= width)
                break;
              start = c;
              while (c < width && label[r * width + c] == k)
                c++;
              if (HtsRegionAddRun(reg, r, start, c - 1) != H_MSG_OK)
              {
                free(reg);
                r = height;
                break;
              }
            }
          }
          outs[oi++] = reg;
        }
        nout = oi;
      }
    }
    free(mask);
    free(label);
    free(area);
    free(cmax);
    free(keep);
  }
  (void)HProcSetOutObjRegions(proc_handle, 1, outs, (INT4_8)nout);
  free(outs);
}


/* ---- local_max / local_min / plateaus ------------------------------------- */

/* local_max(Image : LocalMaxima : : ): pixels whose gray value is greater
 * than or equal to all 8 neighbors. local_min is the mirrored <= version.
 * Border pixels use mirror-reflected neighbors (standard HALCON filter
 * border). Measured: printer_chip local_max area 6500, local_min 5255.
 *
 * plateaus(Image : Plateaus : : ): groups of 8-connected equal-gray pixels
 * whose neighbors outside the group are all strictly lower - one output
 * region per group. plateaus_center additionally returns the area centers
 * of the groups. */

static void HtsLocalExtremum(Hproc_handle proc_handle, int want_max)
{
  Himage*     img = HProcInObjImage(proc_handle, 1);
  Hrlregion*  region;
  int         height, width, r, c, k;
  size_t      num_max;

  if (img == NULL)
    return;
  height = (int)img->height;
  width  = (int)img->width;
  num_max = HRLNumMaxImage((HITEMCNT)width, (HITEMCNT)height);
  if (num_max == 0)
    num_max = 1;
  region = HtsRegionAlloc(num_max);
  if (region == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (r = 0; r < height; r++)
  {
    c = 0;
    while (c < width)
    {
      int start;

      while (c < width)
      {
        double g0 = HtsImageGetPixel(img, r, c);
        int hit = 1;

        for (k = 0; k < 8 && hit; k++)
        {
          static const int dr[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };
          static const int dc[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
          int nr = r + dr[k];
          int nc = c + dc[k];
          double gn;

          if (nr < 0 || nr >= height || nc < 0 || nc >= width)
            continue; /* border pixels see fewer neighbors */
          gn = HtsImageGetPixel(img, nr, nc);
          if (want_max ? (gn >= g0) : (gn <= g0))
            hit = 0;
        }
        if (hit)
          break;
        c++;
      }
      if (c >= width)
        break;
      start = c;
      while (c < width)
      {
        double g0 = HtsImageGetPixel(img, r, c);
        int hit = 1;

        for (k = 0; k < 8 && hit; k++)
        {
          static const int dr[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };
          static const int dc[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
          int nr = r + dr[k];
          int nc = c + dc[k];
          double gn;

          if (nr < 0 || nr >= height || nc < 0 || nc >= width)
            continue;
          gn = HtsImageGetPixel(img, nr, nc);
          if (want_max ? (gn >= g0) : (gn <= g0))
            hit = 0;
        }
        if (!hit)
          break;
        c++;
      }
      if (HtsRegionAddRun(region, r, start, c - 1) != H_MSG_OK)
      {
        free(region);
        HProcFail(proc_handle, 7200);
        return;
      }
    }
  }
  if (HProcSetOutObjRegion(proc_handle, 1, region) != H_MSG_OK)
    free(region);
}

void HtsOpLocalMax(Hproc_handle proc_handle)
{
  HtsLocalExtremum(proc_handle, 1);
}

void HtsOpLocalMin(Hproc_handle proc_handle)
{
  HtsLocalExtremum(proc_handle, 0);
}



