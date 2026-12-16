/*****************************************************************************
 * binthresh.c -- binary_threshold (halcon.dll, opid 449)
 *****************************************************************************
 *
 * Project:     HalconLite
 * Description: The two class histogram split behind
 *              binary_threshold (Image : Region : Method, LightDark :
 *              UsedThreshold).
 *
 * Measured with bin/hrun.exe on a 10x10 byte image (95 zeros, then 200 at
 * (0,0)..(0,4)):
 *
 *   'max_separability', 'dark'   -> UsedThreshold 0, area 95   (gray <= T)
 *   'max_separability', 'light'  -> UsedThreshold 0, area 5    (gray >  T)
 *   after adding 100 at (5,0)..(5,2): 'dark' -> threshold 0, area 92
 *   'smooth_histo',     'light'  -> UsedThreshold 101, area 5
 *
 * So the threshold is inclusive for 'dark' and exclusive for 'light'.
 * 'max_separability' is exactly Otsu (maximise the between-class variance);
 * 'smooth_histo' is the bin_threshold algorithm (sigma *= 1.3 smoothing loop
 * over the int-quantized smoothed histogram until <= 3 boundaries, threshold
 * is the second boundary, 127 fallback), reproduced via the shared histo
 * helpers in imgops.c.
 *
 *****************************************************************************/

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"
#include "hlib/DBNew.h"

#include "objparam.h"
#include "imgbase.h"
#include "tuple_op.h"

#define HTS_ERR_WRONG_CTRL_PAR_1 1303 /* wrong value of control parameter 1 */

/* Otsu: the split t that maximises w0 * w1 * (m0 - m1)^2 over a 256 bin
   histogram.  When several bins tie the lowest one wins, which is what the
   shipped runtime answers for the image above (0, not 50). */
static int HtsOtsu(unsigned long const* hist, int bins)
{
  double total = 0.0;
  double sum   = 0.0;
  double w0    = 0.0;
  double sum0  = 0.0;
  double best  = -1.0;
  int    best_t = 0;
  int    i;

  for (i = 0; i < bins; i++)
  {
    total += (double)hist[i];
    sum += (double)i * (double)hist[i];
  }
  if (total <= 0.0)
    return 0;
  for (i = 0; i < bins - 1; i++)
  {
    double w1;
    double m0;
    double m1;
    double var;

    w0 += (double)hist[i];
    if (w0 <= 0.0)
      continue;
    w1 = total - w0;
    if (w1 <= 0.0)
      break;
    sum0 += (double)i * (double)hist[i];
    m0 = sum0 / w0;
    m1 = (sum - sum0) / w1;
    var = w0 * w1 * (m0 - m1) * (m0 - m1);
    if (var > best)
    {
      best = var;
      best_t = i;
    }
  }
  return best_t;
}

/* char_threshold(Image, HistoRegion : Characters : Sigma, Percent : Threshold)
 *
 * Dark-character extraction: histogram over HistoRegion, quantized-gaussian
 * smoothing, then the threshold is one gray value below the left-flank
 * crossing of max_sh * (1 - Percent/100). Measured on printer_chip with
 * Sigma=2: Percent 0.5/1 -> T=22, 3/5/10 -> T=21, 50 -> T=17, which is
 * exactly (first g with sh[g] >= max*(1-P/100)) - 1 on the int-quantized
 * smoothed histogram. The characters are the dark pixels g <= T. */
void HtsOpCharThreshold(Hproc_handle proc_handle)
{
  Himage*     img = HProcInObjImage(proc_handle, 1);
  Hrlregion*  hreg = HProcInObjRegion(proc_handle, 2);
  HProcParam* spar = HtsInCtrl(proc_handle, 0);
  HProcParam* ppar = HtsInCtrl(proc_handle, 1);
  double      sigma = 2.0;
  double      percent = 3.0;
  double      histo[256];
  int         sh[256];
  int         i, g;
  double      mx, line;
  int         T = 0;
  INT4_8      Tout;
  Hrlregion*  region;

  if (img == NULL || hreg == NULL)
    return;
  if (HtsImagePixelSize(img->kind) != 1)
  {
    HProcFail(proc_handle, 5056);
    return;
  }
  if (spar != NULL && spar->num >= 1)
    sigma = HtsElemDouble(spar, 0);
  if (sigma <= 0.0)
    sigma = 2.0;
  if (ppar != NULL && ppar->num >= 1)
    percent = HtsElemDouble(ppar, 0);
  memset(histo, 0, sizeof(histo));
  for (i = 0; i < (int)hreg->num; i++)
  {
    int r = (int)hreg->rl[i].l;
    int c;

    if (r < 0 || r >= (int)img->height)
      continue;
    for (c = (int)hreg->rl[i].cb; c <= (int)hreg->rl[i].ce && c < (int)img->width; c++)
    {
      int v;

      if (c < 0)
        continue;
      v = (int)HtsImageGetPixel(img, r, c);
      if (v < 0)
        v = 0;
      if (v > 255)
        v = 255;
      histo[v] += 1.0;
    }
  }
  HtsSmoothHisto(histo, 256, sigma, sh);
  mx = 0.0;
  for (g = 0; g < 256; g++)
    if ((double)sh[g] > mx)
      mx = (double)sh[g];
  line = mx * (1.0 - percent / 100.0);
  T = 0;
  for (g = 0; g < 256; g++)
  {
    if ((double)sh[g] >= line)
    {
      T = g - 1;
      break;
    }
  }
  if (T < 0)
    T = 0;
  region = HtsRegionFromGrayRange(img, 0, T);
  if (region == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  (void)HProcSetOutObjRegion(proc_handle, 1, region);
  Tout = (INT4_8)T;
  (void)HProcSetOutCtrlLongs(proc_handle, 0, &Tout, 1);
}

void HtsOpBinaryThreshold(Hproc_handle proc_handle)
{
  Himage*         image = HProcInObjImage(proc_handle, 1);
  HProcParam*     method_slot = HtsInCtrl(proc_handle, 0);
  HProcParam*     io_slot = HtsInCtrl(proc_handle, 1);
  char const*     method;
  char const*     light_dark;
  unsigned long   hist[256];
  int             threshold = 0;
  bool            dark;
  Hrlregion*      region;
  int             width;
  int             height;
  int             r;

  if (image == NULL || method_slot == NULL || io_slot == NULL ||
      method_slot->num != 1 || io_slot->num != 1 ||
      !HtsElemIsString(method_slot, 0) || !HtsElemIsString(io_slot, 0))
  {
    HProcFail(proc_handle, HTS_ERR_WRONG_CTRL_PAR_1);
    return;
  }
  method = HtsElemString(method_slot, 0);
  light_dark = HtsElemString(io_slot, 0);
  if (method == NULL ||
      (strcmp(method, "max_separability") != 0 &&
       strcmp(method, "smooth_histo") != 0))
  {
    HProcFail(proc_handle, HTS_ERR_WRONG_CTRL_PAR_1);
    return;
  }
  if (light_dark == NULL ||
      (strcmp(light_dark, "dark") != 0 && strcmp(light_dark, "light") != 0))
  {
    HProcFail(proc_handle, HTS_ERR_WRONG_CTRL_PAR_1);
    return;
  }
  if (strcmp(HtsImageKindName(image->kind), "byte") != 0)
  {
    HProcFail(proc_handle, HTS_ERR_WRONG_CTRL_PAR_1);
    return;
  }
  dark   = strcmp(light_dark, "dark") == 0;
  width  = (int)image->width;
  height = (int)image->height;
  memset(hist, 0, sizeof hist);
  for (r = 0; r < height; r++)
  {
    int c;
    for (c = 0; c < width; c++)
    {
      int v = (int)(HtsImageGetPixel(image, r, c) + 0.5);

      if (v < 0)
        v = 0;
      if (v > 255)
        v = 255;
      hist[v]++;
    }
  }
  if (strcmp(method, "smooth_histo") == 0)
  {
    double dh[256];
    int    sh[256];
    int    mins[260];
    int    iter;
    double sigma = 1.0;

    for (r = 0; r < 256; r++)
      dh[r] = (double)hist[r];
    for (iter = 0; iter < 60; iter++)
    {
      int nm;

      HtsSmoothHisto(dh, 256, sigma, sh);
      nm = HtsHistoMinima(sh, 256, mins);
      if (nm <= 3)
      {
        threshold = (nm == 3) ? mins[1] : 127;
        break;
      }
      sigma *= 1.3;
    }
  }
  else
    threshold = HtsOtsu(hist, 256);

  /* one row can hold several runs, so count them first: allocating `height`
     runs overflowed on a 10x10 image whose first row is 10 20 0 0 ... (two
     runs), which made HtsRegionAddRun fail and left the output unset (7200). */
  {
    size_t total = 0;

    for (r = 0; r < height; r++)
    {
      int c = 0;

      while (c < width)
      {
        int v;

        while (c < width)
        {
          v = (int)(HtsImageGetPixel(image, r, c) + 0.5);
          if (v < 0)
            v = 0;
          if (v > 255)
            v = 255;
          if (dark ? v <= threshold : v > threshold)
            break;
          c++;
        }
        if (c >= width)
          break;
        total++;
        while (c < width)
        {
          v = (int)(HtsImageGetPixel(image, r, c) + 0.5);
          if (v < 0)
            v = 0;
          if (v > 255)
            v = 255;
          if (!(dark ? v <= threshold : v > threshold))
            break;
          c++;
        }
      }
    }
    region = HtsRegionAlloc(total > 0 ? total : 1);
  }
  if (region == NULL)
    return;
  for (r = 0; r < height; r++)
  {
    int c = 0;

    while (c < width)
    {
      int cb;
      int v;

      while (c < width)
      {
        v = (int)(HtsImageGetPixel(image, r, c) + 0.5);
        if (v < 0)
          v = 0;
        if (v > 255)
          v = 255;
        if (dark ? v <= threshold : v > threshold)
          break;
        c++;
      }
      if (c >= width)
        break;
      cb = c;
      while (c < width)
      {
        v = (int)(HtsImageGetPixel(image, r, c) + 0.5);
        if (v < 0)
          v = 0;
        if (v > 255)
          v = 255;
        if (!(dark ? v <= threshold : v > threshold))
          break;
        c++;
      }
      if (HtsRegionAddRun(region, r, cb, c - 1) != H_MSG_OK)
      {
        free(region);
        return;
      }
    }
  }
  if (HProcSetOutObjRegion(proc_handle, 1, region) != H_MSG_OK)
    free(region);
  {
    INT4_8 t = (INT4_8)threshold;

    HtsOutLongs(proc_handle, 0, &t, 1);
  }
}