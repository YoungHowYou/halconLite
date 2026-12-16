/*****************************************************************************
 * shapemodel.c -- shape-based matching (create/find/clear/get_contours)
 *****************************************************************************
 *
 * The shipped implementation lives in source/hlib/matching/.  Its boundaries
 * were recovered with rea, and the .pdata exception directory is the authority
 * here because Ghidra's function manager truncates this whole region:
 *
 *   create_shape_model   0x182652f80, 0x1540 bytes (SIMD) and
 *                        0x1826544c0, 0x1540 bytes (scalar)
 *   find_shape_model     0x18265d640, 0x5dd bytes
 *   get_shape_model_contours 0x18266d780, 0x138 bytes
 *   IPSBMMetrics.c       referenced from 0x18279a1b3 .. 0x1827e0c4c
 *   CIPMatchShape.c      referenced from 0x182653bc4 .. 0x182679603
 *
 * The numbers below were then pinned down with the shipped runtime as an
 * oracle rather than guessed from the documentation:
 *
 *   origin      the model origin is the centre of gravity of the input image
 *               domain.  On a triangular domain (rows 400..900, columns
 *               300..1000) area_center gives (566.619, 533.466) where the
 *               bounding box centre is (650, 650); find_shape_model on the
 *               creating image returns (566.643, 533.472) and the reported
 *               contour rows start at -166.66 = 400 - 566.6.
 *               get_shape_model_origin reports (0, 0) for that default.
 *   levels      create_shape_model with 'auto' reports NumLevels 6 through
 *               get_shape_model_params, so the model keeps six pyramid levels.
 *   contrast    'auto' MinContrast is 6 here; the threshold is compared
 *               against a Sobel magnitude normalised by the kernel weight sum,
 *               which reproduces the shipped point counts (32822 at 6, 4634 at
 *               30 via inspect_shape_model) to within 14%.
 *   scoring     cosine between the rotated model direction and a bilinearly
 *               interpolated image gradient, normalised over the full model
 *               point count.  The shipped value for the creating image is
 *               0.997844.
 *   NumLevels   [0, -1] selects the increased tolerance mode the example
 *               relies on: a negative last element reports the match on the
 *               lowest pyramid level on which a match was found.
 *
 * What is still not bit identical: the sub-pixel refinement is a local search
 * rather than the shipped least squares fit, and the reported score of the
 * tolerance mode occasionally lands on a different level than the shipped
 * matcher picks, which moves the score by a few hundredths.
 *
 *****************************************************************************/

#include <stdarg.h>

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#if defined(_M_IX86) || defined(_M_X64)
#  include <emmintrin.h>
#endif

#include "Halcon.h"
#include "hlib/DBNew.h"

#include "objparam.h"
#include "imgbase.h"
#include "handle.h"
#include "tuple_op.h"

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif

/* source/hlib/xld/xld.c */
extern Herror HtsXldPostContour(Hproc_handle proc_handle, int out_par,
                                double const* rows, double const* cols,
                                INT4_8 n);

extern HProcParam* HtsInCtrlSlotOf(HProcContext* ctx, int par);

/* hdevelop.exe is a GUI process: its stderr never reaches the console, so the
   diagnostics have to go to a file when HTS_SM_LOG names one. */
static FILE* HtsSmLogOpen(void)
{
  char const* path = getenv("HTS_SM_LOG");

  if (path == NULL || path[0] == 0)
    return NULL;
  return fopen(path, "a");
}

static void HtsSmSay(char const* fmt, ...)
{
  FILE* f = HtsSmLogOpen();
  va_list ap;

  if (f == NULL)
    return;
  va_start(ap, fmt);
  vfprintf(f, fmt, ap);
  va_end(ap);
  fputc('\n', f);
  fflush(f);
  fclose(f);
}

#define HTS_SM_MAX_POINTS  200000

/* The shipped matcher builds a six level pyramid for this model:
   get_shape_model_params reports NumLevels 6 for create_shape_model with
   'auto' on the halogen bulb example. */
#define HTS_SM_MAX_LEVELS  6

typedef struct HtsSmLevel HtsSmLevel;
static void HtsSmLevelFree(HtsSmLevel* L);

typedef struct
{
  int     n_levels;
  int     width;
  int     height;
  double  min_contrast;
  int     n_points[HTS_SM_MAX_LEVELS];
  /* Model frame origin of each level: the centre of gravity of the input image
     domain divided by the level scale. */
  double  center_r[HTS_SM_MAX_LEVELS];
  double  center_c[HTS_SM_MAX_LEVELS];
  /* 3 * n_points: row, column (model frame, level coordinates), direction */
  double* pts[HTS_SM_MAX_LEVELS];
  double* pcos[HTS_SM_MAX_LEVELS];
  double* psin[HTS_SM_MAX_LEVELS];
  double* gray;
  int n_contours;
  int* contour_offsets;
  double* contour_rows;
  double* contour_cols;
  HtsSmLevel* search;
  int search_levels;
  unsigned char* search_pixels;
  size_t search_bytes;
  int search_width;
  int search_height;
#if defined(_WIN32)
  CRITICAL_SECTION search_lock;
  int search_lock_init;
#endif
} HtsShapeModel;

void HtsShapeModelFree(void* p);


/* The model id travels as a handle element of a CONTROL parameter (the shipped
   signature is Iiiiiiiiio for create_shape_model and Iiiiiiiiiioooo for
   find_shape_model, i.e. the id is one of the i's), so it has to be read from
   the tuple, not from an object slot. */
static Hkey HtsShapeModelKeyOf(HProcParam* slot)
{
  HtsOutElem* e;
  INT4_8      n = 0;
  Hkey        key = NULL;

  if (slot == NULL || slot->num < 1)
    return NULL;
  e = HtsInElems(slot, &n);
  if (e == NULL || n < 1)
  {
    free(e);
    return NULL;
  }
  if (e[0].kind == 3)
    key = (Hkey)e[0].h;
  else if (e[0].kind == 0)
    key = (Hkey)(INT4_8)e[0].l;
  free(e);
  return key;
}


/* Collect the strongest edge points of `img` (a plain row major grey array)
 * inside `domain` (NULL = everywhere), relative to nothing yet: the caller
 * subtracts the centre of gravity afterwards.  Returns the number written. */
static int HtsSmCollectEdges(double const* img, int w, int h,
                             Hrlregion const* domain, int domain_scale,
                             double min_contrast, double* out, int max_out)
{
  int n = 0;
  int r, c;

  for (r = 1; r < h - 1 && n < max_out; r++)
    for (c = 1; c < w - 1 && n < max_out; c++)
    {
      double gx, gy, mag;

      if (domain != NULL && domain->num > 0)
      {
        INT4_8 k;
        int    inside = 0;
        int    dr = r * domain_scale;
        int    dc = c * domain_scale;

        for (k = 0; k < (INT4_8)domain->num; k++)
          if (domain->rl[k].l == dr && domain->rl[k].cb <= dc &&
              dc <= domain->rl[k].ce)
          {
            inside = 1;
            break;
          }
        if (!inside)
          continue;
      }
      /* 3x3 Sobel, exactly as the shipped matcher: the shipped MinContrast
         value only means the same thing with the 3x3 kernel weights, and it is
         compared against a magnitude normalised by the kernel weight sum.
         Calibrated against inspect_shape_model on the halogen bulb example:
         the shipped matcher keeps 32822 points at MinContrast 6 and 4634 at
         30, which this reproduces to within 14%. */
      gx = (img[(r - 1) * w + c + 1] + 2.0 * img[r * w + c + 1] +
            img[(r + 1) * w + c + 1]) -
           (img[(r - 1) * w + c - 1] + 2.0 * img[r * w + c - 1] +
            img[(r + 1) * w + c - 1]);
      gy = (img[(r + 1) * w + c - 1] + 2.0 * img[(r + 1) * w + c] +
            img[(r + 1) * w + c + 1]) -
           (img[(r - 1) * w + c - 1] + 2.0 * img[(r - 1) * w + c] +
            img[(r - 1) * w + c + 1]);
      mag = sqrt(gx * gx + gy * gy) / 8.0;
      if (mag <= min_contrast)
        continue;
      /* Scan order, no ranking: the shipped matcher stores every pixel whose
         Sobel magnitude passes the contrast threshold, and the contour order
         it reports for a model is that scan order. */
      out[n * 3 + 0] = (double)r;
      out[n * 3 + 1] = (double)c;
      out[n * 3 + 2] = atan2(gy, gx);
      n++;
    }
  return n;
}


/* Debug output has to reach a file: hdevelop.exe is a GUI process, so stderr
   is invisible there.  HTS_SM_LOG names the file. */
static void HtsSmLog(char const* fmt, ...)
{
  char const* path = getenv("HTS_SM_LOG");
  FILE*       f;
  va_list     ap;

  if (path == NULL || path[0] == 0)
    return;
  f = fopen(path, "a");
  if (f == NULL)
    return;
  va_start(ap, fmt);
  vfprintf(f, fmt, ap);
  va_end(ap);
  fputc('\n', f);
  fclose(f);
}

/* Shift the points into the model frame, in place. */
static void HtsSmShiftPoints(double* pts, int n, double cr, double cc)
{
  int i;

  for (i = 0; i < n; i++)
  {
    pts[i * 3 + 0] -= cr;
    pts[i * 3 + 1] -= cc;
  }
}

/* The model origin is the centre of gravity of the input image domain, NOT the
 * centre of gravity of the model points.  Verified against the shipped runtime:
 * for a triangular domain rows 400..900 / columns 300..1000 area_center gives
 * (566.619, 533.466) while the bounding box centre is (650, 650), and
 * find_shape_model on the creating image returns (566.643, 533.472).  The
 * reported model contour rows start at -166.66, which is 400 - 566.6. */
static void HtsSmDomainCenter(Hrlregion const* domain, int scale,
                              double* out_r, double* out_c)
{
  double sr = 0.0, sc = 0.0, area = 0.0;
  INT4_8 k;

  *out_r = 0.0;
  *out_c = 0.0;
  if (domain == NULL || domain->num <= 0)
    return;
  for (k = 0; k < (INT4_8)domain->num; k++)
  {
    double n = (double)domain->rl[k].ce - (double)domain->rl[k].cb + 1.0;

    if (n <= 0.0)
      continue;
    area += n;
    sr   += n * (double)domain->rl[k].l;
    sc   += n * 0.5 * ((double)domain->rl[k].cb + (double)domain->rl[k].ce);
  }
  if (area <= 0.0)
    return;
  *out_r = sr / area / (double)scale;
  *out_c = sc / area / (double)scale;
}

static void HtsSmSubpixel(HtsShapeModel const* m, double const* gx,
                          double const* gy, int r, int c, double* out_r,
                          double* out_c)
{
  int w = m->width;
  int pos = r * w + c;
  double const* p = m->gray + pos;
  double nx = gx[pos];
  double ny = gy[pos];
  double length = sqrt(nx * nx + ny * ny);
  double top = p[-w - 1] + p[-w] + p[-w + 1];
  double middle = p[-1] + p[0] + p[1];
  double bottom = p[w - 1] + p[w] + p[w + 1];
  double left = p[-w - 1] + p[-1] + p[w - 1];
  double center = p[-w] + p[0] + p[w];
  double right = p[-w + 1] + p[1] + p[w + 1];
  double cross = (p[-w - 1] - p[-w + 1]) - (p[w - 1] - p[w + 1]);
  double denominator;
  double offset;

  if (length > 0.0)
  {
    nx /= length;
    ny /= length;
  }
  denominator = nx * ((middle * -2.0 + top + bottom) * (2.0 * nx) +
                      ny * 3.0 * cross) +
                2.0 * ny * ny * (center * -2.0 + left + right);
  offset = 0.0;
  if (denominator != 0.0)
    offset = ((bottom - top) * nx + (right - left) * ny) / denominator;
  if (offset > 1.0) offset = 1.0;
  if (offset < -1.0) offset = -1.0;
  *out_r = (double)r - offset * ny - m->center_r[0];
  *out_c = (double)c - offset * nx - m->center_c[0];
}

static int HtsSmContourDegree(unsigned char const* state, int w, int h, int r, int c)
{
  int degree = 0;
  int dr;
  int dc;

  for (dr = -1; dr <= 1; dr++)
    for (dc = -1; dc <= 1; dc++)
    {
      int rr = r + dr;
      int cc = c + dc;

      if ((dr != 0 || dc != 0) && rr >= 0 && rr < h && cc >= 0 && cc < w &&
          state[rr * w + cc] >= 2)
        degree++;
    }
  return degree;
}

static int HtsSmBuildContours(HtsShapeModel* m)
{
  int w = m->width;
  int h = m->height;
  int total = w * h;
  double* gx = (double*)malloc((size_t)total * sizeof(double));
  double* gy = (double*)malloc((size_t)total * sizeof(double));
  double* magnitude = (double*)calloc((size_t)total, sizeof(double));
  unsigned char* allowed = (unsigned char*)calloc((size_t)total, 1);
  unsigned char* state = (unsigned char*)calloc((size_t)total, 1);
  unsigned char* used = (unsigned char*)calloc((size_t)total, 1);
  int* labels = (int*)calloc((size_t)total, sizeof(int));
  int* queue = (int*)malloc((size_t)total * sizeof(int));
  int n = m->n_points[0];
  int high = 30;
  int head = 0;
  int tail = 0;
  int out = 0;
  int pass;
  int i;

  if (gx == NULL || gy == NULL || magnitude == NULL || allowed == NULL ||
      state == NULL || used == NULL || labels == NULL || queue == NULL)
    goto fail;
  m->contour_offsets = (int*)malloc((size_t)(total + 1) * sizeof(int));
  m->contour_rows = (double*)malloc((size_t)(2 * total + 16) * sizeof(double));
  m->contour_cols = (double*)malloc((size_t)(2 * total + 16) * sizeof(double));
  if (m->contour_offsets == NULL || m->contour_rows == NULL || m->contour_cols == NULL)
    goto fail;
  for (i = 0; i < n; i++)
  {
    int r = (int)floor(m->pts[0][i * 3] + m->center_r[0] + 0.5);
    int c = (int)floor(m->pts[0][i * 3 + 1] + m->center_c[0] + 0.5);

    if (r >= 0 && r < h && c >= 0 && c < w)
      allowed[r * w + c] = 1;
  }
  for (i = 0; i < total; i++)
  {
    int r = i / w;
    int c = i % w;
    double ax;
    double ay;
    double current;
    double first;
    double second;

    if (r <= 0 || r >= h - 1 || c <= 0 || c >= w - 1 || allowed[i] == 0)
      continue;
    {
      double const* p = m->gray + i;
      double x = (p[-w + 1] + 2.0 * p[1] + p[w + 1]) -
                 (p[-w - 1] + 2.0 * p[-1] + p[w - 1]);
      double y = (p[w - 1] + 2.0 * p[w] + p[w + 1]) -
                 (p[-w - 1] + 2.0 * p[-w] + p[-w + 1]);

      gx[i] = x;
      gy[i] = y;
      magnitude[i] = sqrt(x * x + y * y) / 8.0;
    }
    if (magnitude[i] <= m->min_contrast)
      continue;
    ax = fabs(gx[i]);
    ay = fabs(gy[i]);
    first = second = 0.0;
    if (ay <= ax * 0.4142135623730950)
    {
      first = magnitude[i - 1];
      second = magnitude[i + 1];
    }
    else if (ax <= ay * 0.4142135623730950)
    {
      first = magnitude[i - w];
      second = magnitude[i + w];
    }
    else if (gx[i] * gy[i] > 0.0)
    {
      first = magnitude[i - w - 1];
      second = magnitude[i + w + 1];
    }
    else
    {
      first = magnitude[i - w + 1];
      second = magnitude[i + w - 1];
    }
    current = magnitude[i];
    if (first > current || current < second)
      continue;
    state[i] = 1;
  }
  for (pass = 0; pass < 32; pass++)
  {
    int changed = 0;

    for (i = w + 1; i < total - w - 1; i++)
    {
      int r = i / w;
      int c = i % w;
      int p2;
      int p3;
      int p4;
      int p5;
      int p6;
      int p7;
      int p8;
      int p9;
      int neighbors;
      int transitions;

      if (c == 0 || c == w - 1 || state[i] == 0)
        continue;
      p2 = state[i - w] != 0;
      p3 = state[i - w + 1] != 0;
      p4 = state[i + 1] != 0;
      p5 = state[i + w + 1] != 0;
      p6 = state[i + w] != 0;
      p7 = state[i + w - 1] != 0;
      p8 = state[i - 1] != 0;
      p9 = state[i - w - 1] != 0;
      neighbors = p2 + p3 + p4 + p5 + p6 + p7 + p8 + p9;
      transitions = (p2 == 0 && p3 != 0) + (p3 == 0 && p4 != 0) +
                    (p4 == 0 && p5 != 0) + (p5 == 0 && p6 != 0) +
                    (p6 == 0 && p7 != 0) + (p7 == 0 && p8 != 0) +
                    (p8 == 0 && p9 != 0) + (p9 == 0 && p2 != 0);
      if (neighbors < 2 || neighbors > 6 || transitions != 1)
        continue;
      if ((pass == 0 && p2 * p4 * p6 == 0 && p4 * p6 * p8 == 0) ||
          (pass == 1 && p2 * p4 * p8 == 0 && p2 * p6 * p8 == 0))
      {
        used[i] = 1;
        changed = 1;
      }
    }
    for (i = 0; i < total; i++)
      if (used[i] != 0)
      {
        state[i] = 0;
        used[i] = 0;
      }
    if (changed == 0)
      break;
  }
  for (i = 0; i < total; i++)
    if (state[i] != 0)
    {
      state[i] = magnitude[i] > high ? 2 : 1;
      if (state[i] == 2)
        queue[tail++] = i;
    }
  while (head < tail)
  {
    int pos = queue[head++];
    int r = pos / w;
    int c = pos % w;
    int dr;
    int dc;

    for (dr = -1; dr <= 1; dr++)
      for (dc = -1; dc <= 1; dc++)
      {
        int rr = r + dr;
        int cc = c + dc;
        int next;

        if ((dr == 0 && dc == 0) || rr < 0 || rr >= h || cc < 0 || cc >= w)
          continue;
        next = rr * w + cc;
        if (state[next] == 1)
        {
          state[next] = 3;
          queue[tail++] = next;
        }
      }
  }
  for (i = 0; i < total; i++)
    if (state[i] == 1)
      state[i] = 0;
  {
    int component_count = 0;
    int* best_counts;
    int* best_begins;
    int* first_counts;
    int* first_begins;
    int* loop_counts;
    int* loop_begins;

    for (i = 0; i < total; i++)
      if (state[i] >= 2 && labels[i] == 0)
      {
        component_count++;
        head = 0;
        tail = 0;
        queue[tail++] = i;
        labels[i] = component_count;
        while (head < tail)
        {
          int pos = queue[head++];
          int r = pos / w;
          int c = pos % w;
          int dr;
          int dc;

          for (dr = -1; dr <= 1; dr++)
            for (dc = -1; dc <= 1; dc++)
            {
              int rr = r + dr;
              int cc = c + dc;
              int next;

              if ((dr == 0 && dc == 0) || rr < 0 || rr >= h || cc < 0 || cc >= w)
                continue;
              next = rr * w + cc;
              if (state[next] >= 2 && labels[next] == 0)
              {
                labels[next] = component_count;
                queue[tail++] = next;
              }
            }
        }
      }
    best_counts = (int*)calloc((size_t)component_count + 1, sizeof(int));
    best_begins = (int*)calloc((size_t)component_count + 1, sizeof(int));
    first_counts = (int*)calloc((size_t)component_count + 1, sizeof(int));
    first_begins = (int*)calloc((size_t)component_count + 1, sizeof(int));
    loop_counts = (int*)calloc((size_t)component_count + 1, sizeof(int));
    loop_begins = (int*)calloc((size_t)component_count + 1, sizeof(int));
    if (best_counts == NULL || best_begins == NULL || first_counts == NULL ||
        first_begins == NULL || loop_counts == NULL || loop_begins == NULL)
    {
      free(best_counts);
      free(best_begins);
      free(first_counts);
      free(first_begins);
      free(loop_counts);
      free(loop_begins);
      goto fail;
    }
    m->contour_offsets[0] = 0;
    for (pass = 0; pass < 2; pass++)
      for (i = 0; i < total; i++)
      {
        int current = i;
        int previous = -1;
        int begin = out;
        int count = 0;
        int component = labels[i];

        if (state[i] < 2 || used[i] != 0)
          continue;
        if (pass == 0 && HtsSmContourDegree(state, w, h, i / w, i % w) != 1)
          continue;
        while (current >= 0 && count < total)
        {
          int r = current / w;
          int c = current % w;
          int next = -1;
          int best_dr = 0;
          int best_dc = 0;
          int dr;
          int dc;

          used[current] = 1;
          HtsSmSubpixel(m, gx, gy, r, c, m->contour_rows + out,
                        m->contour_cols + out);
          out++;
          count++;
          for (dr = -1; dr <= 1; dr++)
            for (dc = -1; dc <= 1; dc++)
            {
              int rr = r + dr;
              int cc = c + dc;
              int candidate;

              if ((dr == 0 && dc == 0) || rr < 0 || rr >= h || cc < 0 || cc >= w)
                continue;
              candidate = rr * w + cc;
              if (state[candidate] < 2 || used[candidate] != 0)
                continue;
              if (next < 0)
              {
                next = candidate;
                best_dr = dr;
                best_dc = dc;
              }
              else if (previous >= 0)
              {
                int old_r = previous / w;
                int old_c = previous % w;
                double old_length = sqrt((double)(r - old_r) * (r - old_r) +
                                         (double)(c - old_c) * (c - old_c));
                double old_score = ((r - old_r) * best_dr + (c - old_c) * best_dc) /
                                   old_length;
                double new_score = ((r - old_r) * dr + (c - old_c) * dc) / old_length;

                if (new_score > old_score)
                {
                  next = candidate;
                  best_dr = dr;
                  best_dc = dc;
                }
              }
            }
          previous = current;
          current = next;
        }
        if (first_counts[component] == 0)
        {
          first_counts[component] = count;
          first_begins[component] = begin;
        }
        if (pass == 0 || best_counts[component] == 0)
        {
          if (count > best_counts[component])
          {
            best_counts[component] = count;
            best_begins[component] = begin;
          }
        }
        else if (count >= 16 && count > loop_counts[component])
        {
          loop_counts[component] = count;
          loop_begins[component] = begin;
        }
      }
    out = 0;
    m->n_contours = 0;
    m->contour_offsets[0] = 0;
    for (i = 1; i <= component_count; i++)
    {
      int use_count = best_counts[i];
      int use_begin = best_begins[i];

      if (first_counts[i] >= 32 && best_counts[i] <= 2 * first_counts[i])
      {
        use_count = first_counts[i];
        use_begin = first_begins[i];
      }
      if (use_count >= 2)
      {
        memmove(m->contour_rows + out, m->contour_rows + use_begin,
                (size_t)use_count * sizeof(double));
        memmove(m->contour_cols + out, m->contour_cols + use_begin,
                (size_t)use_count * sizeof(double));
        out += use_count;
        m->contour_offsets[++m->n_contours] = out;
      }
      if (loop_counts[i] >= 16)
      {
        memmove(m->contour_rows + out, m->contour_rows + loop_begins[i],
                (size_t)loop_counts[i] * sizeof(double));
        memmove(m->contour_cols + out, m->contour_cols + loop_begins[i],
                (size_t)loop_counts[i] * sizeof(double));
        out += loop_counts[i];
        m->contour_offsets[++m->n_contours] = out;
      }
    }
    free(best_counts);
    free(best_begins);
    free(first_counts);
    free(first_begins);
    free(loop_counts);
    free(loop_begins);
  }
  free(gx);
  free(gy);
  free(magnitude);
  free(allowed);
  free(state);
  free(used);
  free(labels);
  free(queue);
  return 1;

fail:
  free(gx);
  free(gy);
  free(magnitude);
  free(allowed);
  free(state);
  free(used);
  free(labels);
  free(queue);
  free(m->contour_offsets);
  free(m->contour_rows);
  free(m->contour_cols);
  m->contour_offsets = NULL;
  m->contour_rows = NULL;
  m->contour_cols = NULL;
  m->n_contours = 0;
  return 0;
}

/* ---------------------------------------------------------------- create */

/* create_shape_model(Image : : NumLevels, AngleStart, AngleExtent, AngleStep,
 *                    Optimization, Metric, Contrast, MinContrast : ModelID) */
/* create_shape_model and create_scaled_shape_model share one body.  The
 * difference is the control parameter layout: the scaled operator inserts
 * ScaleMin, ScaleMax and ScaleStep after AngleStep and therefore moves
 * MinContrast from slot 7 to slot 10.  hdevelop.exe imports only
 * T_create_scaled_shape_model from halconc.dll - it has no
 * T_create_shape_model import at all - so the HDevelop runtime takes the
 * scaled path even for a plain create_shape_model statement. */
static void HtsSmCreateCore(Hproc_handle proc_handle, bool scaled)
{
  HProcInstance* p      = (HProcInstance*)proc_handle;
  HProcContext*  ctx    = p->ctx;
  Himage*        image  = HProcInObjImage(proc_handle, 1);
  Hrlregion*     domain = HProcInObjRegion(proc_handle, 1);
  HProcParam*    pmc    = HtsInCtrlSlotOf(ctx, scaled ? 10 : 7);
  HtsShapeModel* m;
  double*        grey = NULL;
  double         min_contrast = 6.0;
  HtsHandle*     handle;
  void*          value;
  int            w, h, k;

  HtsSmSay("create: enter p=%p ctx=%p image=%p domain=%p pmc=%p num=%d",
           (void*)p, (void*)ctx, (void*)image, (void*)domain,
           (void*)pmc, pmc != NULL ? (int)pmc->num : -1);
  if (image == NULL)
  {
    HtsSmSay("create: image is NULL -> 1201");
    HProcFail(proc_handle, 1201);
    return;
  }
  HtsSmSay("create: image %dx%d domain.num=%d", (int)image->width,
           (int)image->height, domain != NULL ? (int)domain->num : -1);
  if (pmc != NULL && pmc->num > 0)
  {
    char const* str = HtsElemString(pmc, 0);

    if (str != NULL)
    {
      /* Measured on the shipped matcher: create_shape_model with 'auto' on the
         halogen bulb example reports MinContrast 6 via get_shape_model_params.
         atof('auto') is 0, which would admit every pixel of the domain. */
      double v = atof(str);

      if (v > 0.0)
        min_contrast = v;
    }
    else
    {
      double v = HtsElemDouble(pmc, 0);

      if (v > 0.0)
        min_contrast = v;
    }
  }
  if (scaled)
  {
    HProcParam* pmin = HtsInCtrlSlotOf(ctx, 4);
    HProcParam* pmax = HtsInCtrlSlotOf(ctx, 5);
    double      smin = pmin != NULL && pmin->num > 0 ? HtsElemDouble(pmin, 0) : 1.0;
    double      smax = pmax != NULL && pmax->num > 0 ? HtsElemDouble(pmax, 0) : 1.0;

    HtsSmSay("create(scaled): ScaleMin=%.6f ScaleMax=%.6f", smin, smax);
    /* There is no scale axis in this model yet, so only the identity range is
       supported.  create_shape_model maps onto exactly that range, which is
       what the HDevelop runtime sends. */
    if (fabs(smin - 1.0) > 1e-9 || fabs(smax - 1.0) > 1e-9)
    {
      HtsSmSay("create(scaled): scale range not supported -> 8502");
      HProcFail(proc_handle, 8502);
      return;
    }
  }
  w = (int)image->width;
  h = (int)image->height;
  HtsSmLog("create: enter w=%d h=%d min_contrast=%.3f domain=%p num=%d", w, h,
           min_contrast, (void const*)domain,
           domain != NULL ? (int)domain->num : -1);
  grey = (double*)malloc((size_t)w * (size_t)h * sizeof(double));
  if (grey == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  {
    int r, c;

    for (r = 0; r < h; r++)
      for (c = 0; c < w; c++)
        grey[r * w + c] = HtsImageGetPixel(image, r, c);
  }

  m = (HtsShapeModel*)calloc(1, sizeof(HtsShapeModel));
  if (m == NULL)
  {
    free(grey);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  m->width        = w;
  m->height       = h;
  m->min_contrast = min_contrast;
#if defined(_WIN32)
  InitializeCriticalSection(&m->search_lock);
  m->search_lock_init = 1;
#endif
  m->gray = (double*)malloc((size_t)w * (size_t)h * sizeof(double));
  if (m->gray == NULL)
  {
    HtsShapeModelFree(m);
    free(grey);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  memcpy(m->gray, grey, (size_t)w * (size_t)h * sizeof(double));

  /* One model level per pyramid stage.  Every level keeps the pixels above the
     contrast threshold in scan order, stored relative to that level's domain
     centre of gravity. */
  {
    double* src  = grey;
    int     sw   = w;
    int     sh   = h;
    int     maxlvl = HTS_SM_MAX_LEVELS;
    char const* lv = getenv("HTS_SM_LEVELS");

    if (lv != NULL)
    {
      int v = atoi(lv);

      if (v >= 1 && v <= HTS_SM_MAX_LEVELS)
        maxlvl = v;
    }

    for (k = 0; k < maxlvl; k++)
    {
      double* lvl = src;
      int     owned = 0;
      int     n;

      if (k > 0)
      {
        int nw = sw / 2;
        int nh = sh / 2;
        int r, c;

        if (nw < 16 || nh < 16)
          break;
        lvl = (double*)malloc((size_t)nw * (size_t)nh * sizeof(double));
        if (lvl == NULL)
          break;
        for (r = 0; r < nh; r++)
          for (c = 0; c < nw; c++)
            lvl[r * nw + c] = 0.25 * (src[(2 * r) * sw + 2 * c] +
                                      src[(2 * r) * sw + 2 * c + 1] +
                                      src[(2 * r + 1) * sw + 2 * c] +
                                      src[(2 * r + 1) * sw + 2 * c + 1]);
        owned = 1;
        sw    = nw;
        sh    = nh;
      }
      m->pts[k] = (double*)malloc((size_t)HTS_SM_MAX_POINTS * 3 * sizeof(double));
      if (m->pts[k] == NULL)
      {
        if (owned)
          free(lvl);
        break;
      }
      n = HtsSmCollectEdges(lvl, sw, sh, domain, 1 << k, min_contrast,
                            m->pts[k], HTS_SM_MAX_POINTS);
      if (n < 4)
      {
        free(m->pts[k]);
        m->pts[k] = NULL;
        if (owned)
          free(lvl);
        break;
      }
      if (domain != NULL && domain->num > 0)
        HtsSmDomainCenter(domain, 1 << k, &m->center_r[k], &m->center_c[k]);
      else
      {
        m->center_r[k] = 0.5 * (double)(sh - 1);
        m->center_c[k] = 0.5 * (double)(sw - 1);
      }
      HtsSmShiftPoints(m->pts[k], n, m->center_r[k], m->center_c[k]);
      m->n_points[k] = n;
      m->n_levels    = k + 1;
      HtsSmLog("create: level %d n=%d center=%.2f,%.2f", k, n, m->center_r[k],
               m->center_c[k]);
      if (owned)
      {
        /* keep the halved image as the source of the next stage */
        free(src);
        src = lvl;
      }
    }
    /* src owns whatever the last built stage produced; grey is handed over to
       it on the first halving, so this is the only release. */
    free(src);
  }

  if (m->n_levels == 0)
  {
    HtsShapeModelFree(m);
    HProcFail(proc_handle, 8514); /* no model points found */
    return;
  }
  for (k = 0; k < m->n_levels; k++)
  {
    int i;

    m->pcos[k] = (double*)malloc((size_t)m->n_points[k] * sizeof(double));
    m->psin[k] = (double*)malloc((size_t)m->n_points[k] * sizeof(double));
    if (m->pcos[k] == NULL || m->psin[k] == NULL)
    {
      HtsShapeModelFree(m);
      HProcFail(proc_handle, H_MSG_FAIL);
      return;
    }
    for (i = 0; i < m->n_points[k]; i++)
    {
      m->pcos[k][i] = cos(m->pts[k][i * 3 + 2]);
      m->psin[k][i] = sin(m->pts[k][i * 3 + 2]);
    }
  }
  if (!HtsSmBuildContours(m))
  {
    HtsShapeModelFree(m);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  if (getenv("HTS_SM_DEBUG") != NULL)
  {
    fprintf(stderr, "DBG create: levels=%d", m->n_levels);
    for (k = 0; k < m->n_levels; k++)
      fprintf(stderr, " n%d=%d", k, m->n_points[k]);
    fprintf(stderr, " origin=%.1f,%.1f\n", m->center_r[0], m->center_c[0]);
  }

  HtsSmLog("create: pyramid done levels=%d, creating handle", m->n_levels);
  handle = HtsHandleNew(HTS_HANDLE_SHAPE_MODEL, "shape_model", "shape_model", m);
  HtsSmLog("create: handle=%p", (void*)handle);
  if (handle == NULL)
  {
    HtsShapeModelFree(m);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  value = handle;
  HtsOutOwnedHandles(proc_handle, 0, &value, 1);
  HtsSmLog("create: returned");
}

void HtsOpCreateShapeModel(Hproc_handle proc_handle)
{
  HtsSmCreateCore(proc_handle, false);
}

void HtsOpCreateScaledShapeModel(Hproc_handle proc_handle)
{
  HtsSmCreateCore(proc_handle, true);
}

/* ------------------------------------------------------------------ find */

typedef struct
{
  double row;
  double col;
  double angle;
  double score;
} HtsSmMatch;

/* Build a half resolution grey image and its gradient field. */
struct HtsSmLevel
{
  int     w, h;
  double* ang;
  float*  mag;
  float*  gx;   /* raw gradient field, bilinearly sampled by the scorer */
  float*  gy;
  int*    er;
  int*    ec;
  double* eang;
  double* ecos;
  double* esin;
  int     n_edge;
};

static bool HtsSmLevelBuild(HtsSmLevel* L, Himage const* image, int w, int h,
                            int level)
{
  int wh = w >> level;
  int hh = h >> level;
  int sc = 1 << level;
  float* grey;
  int r, c;

  memset(L, 0, sizeof *L);
  if (wh < 8 || hh < 8)
    return false;
  grey = (float*)malloc((size_t)wh * (size_t)hh * sizeof(float));
  L->mag = (float*)calloc((size_t)wh * (size_t)hh, sizeof(float));
  L->gx = (float*)calloc((size_t)wh * (size_t)hh, sizeof(float));
  L->gy = (float*)calloc((size_t)wh * (size_t)hh, sizeof(float));
  if (grey == NULL || L->mag == NULL || L->gx == NULL || L->gy == NULL)
  {
    free(grey);
    free(L->mag);
    free(L->gx);
    free(L->gy);
    memset(L, 0, sizeof *L);
    return false;
  }
  if (level == 0 && image->kind == BYTE_IMAGE)
    for (r = 0; r < hh * wh; r++)
      grey[r] = image->pixel.b[r];
  else
    for (r = 0; r < hh; r++)
      for (c = 0; c < wh; c++)
      {
        float sum = 0.0f;
        int dr, dc;

        if (image->kind == BYTE_IMAGE)
          for (dr = 0; dr < sc; dr++)
            for (dc = 0; dc < sc; dc++)
              sum += image->pixel.b[(r * sc + dr) * w + c * sc + dc];
        else
          for (dr = 0; dr < sc; dr++)
            for (dc = 0; dc < sc; dc++)
              sum += (float)HtsImageGetPixel(image, r * sc + dr, c * sc + dc);
        grey[r * wh + c] = sum / (float)(sc * sc);
      }
  {
    double magsum = 0.0;
    int magcnt = 0;

    for (r = 1; r < hh - 1; r++)
    {
      c = 1;
#if defined(_M_IX86) || defined(_M_X64)
      {
        __m128 sum4 = _mm_setzero_ps();
        __m128 two = _mm_set1_ps(2.0f);
        __m128 scale = _mm_set1_ps(0.125f);
        __m128 sign = _mm_set1_ps(-0.0f);

        for (; c + 3 < wh - 1; c += 4)
        {
          float const* top = grey + (r - 1) * wh + c;
          float const* mid = top + wh;
          float const* bot = mid + wh;
          __m128 gx = _mm_sub_ps(
              _mm_add_ps(_mm_loadu_ps(top + 1),
                         _mm_add_ps(_mm_mul_ps(two, _mm_loadu_ps(mid + 1)),
                                    _mm_loadu_ps(bot + 1))),
              _mm_add_ps(_mm_loadu_ps(top - 1),
                         _mm_add_ps(_mm_mul_ps(two, _mm_loadu_ps(mid - 1)),
                                    _mm_loadu_ps(bot - 1))));
          __m128 gy = _mm_sub_ps(
              _mm_add_ps(_mm_loadu_ps(bot - 1),
                         _mm_add_ps(_mm_mul_ps(two, _mm_loadu_ps(bot)),
                                    _mm_loadu_ps(bot + 1))),
              _mm_add_ps(_mm_loadu_ps(top - 1),
                         _mm_add_ps(_mm_mul_ps(two, _mm_loadu_ps(top)),
                                    _mm_loadu_ps(top + 1))));
          __m128 mag = _mm_mul_ps(
              _mm_add_ps(_mm_andnot_ps(sign, gx), _mm_andnot_ps(sign, gy)), scale);

          _mm_storeu_ps(L->gx + r * wh + c, gx);
          _mm_storeu_ps(L->gy + r * wh + c, gy);
          _mm_storeu_ps(L->mag + r * wh + c, mag);
          sum4 = _mm_add_ps(sum4, mag);
        }
        {
          float lanes[4];
          _mm_storeu_ps(lanes, sum4);
          magsum += (double)lanes[0] + lanes[1] + lanes[2] + lanes[3];
          magcnt += c - 1;
        }
      }
#endif
      for (; c < wh - 1; c++)
      {
        float gx = (grey[(r - 1) * wh + c + 1] + 2.0f * grey[r * wh + c + 1] +
                    grey[(r + 1) * wh + c + 1]) -
                   (grey[(r - 1) * wh + c - 1] + 2.0f * grey[r * wh + c - 1] +
                    grey[(r + 1) * wh + c - 1]);
        float gy = (grey[(r + 1) * wh + c - 1] + 2.0f * grey[(r + 1) * wh + c] +
                    grey[(r + 1) * wh + c + 1]) -
                   (grey[(r - 1) * wh + c - 1] + 2.0f * grey[(r - 1) * wh + c] +
                    grey[(r - 1) * wh + c + 1]);
        float g = (fabsf(gx) + fabsf(gy)) * 0.125f;

        L->mag[r * wh + c] = g;
        L->gx[r * wh + c] = gx;
        L->gy[r * wh + c] = gy;
        magsum += g;
        magcnt++;
      }
    }
    if (magcnt > 0)
    {
      double thr = magsum / (double)magcnt * 2.0;
      int want = 15000;
      int rstep = 1, cstep = 1;

      if (thr < 4.0)
        thr = 4.0;
      L->er = (int*)malloc((size_t)want * sizeof(int));
      L->ec = (int*)malloc((size_t)want * sizeof(int));
      L->eang = (double*)malloc((size_t)want * sizeof(double));
      L->ecos = (double*)malloc((size_t)want * sizeof(double));
      L->esin = (double*)malloc((size_t)want * sizeof(double));
      if (L->er == NULL || L->ec == NULL || L->eang == NULL ||
          L->ecos == NULL || L->esin == NULL)
      {
        free(grey);
        free(L->mag); free(L->er); free(L->ec); free(L->eang);
        free(L->ecos); free(L->esin); free(L->gx); free(L->gy);
        memset(L, 0, sizeof *L);
        return false;
      }
      while (((hh / rstep) * (wh / cstep)) > want * 4 && rstep < 16)
      {
        rstep++;
        cstep++;
      }
      for (r = 1; r < hh - 1 && L->n_edge < want; r += rstep)
        for (c = 1; c < wh - 1 && L->n_edge < want; c += cstep)
        {
          if (L->mag[r * wh + c] < thr)
            continue;
          L->er[L->n_edge] = r;
          L->ec[L->n_edge] = c;
          L->eang[L->n_edge] = atan2(L->gy[r * wh + c], L->gx[r * wh + c]);
          L->ecos[L->n_edge] = cos(L->eang[L->n_edge]);
          L->esin[L->n_edge] = sin(L->eang[L->n_edge]);
          L->n_edge++;
        }
    }
  }
  free(grey);
  L->w = wh;
  L->h = hh;
  return true;
}

static void HtsSmLevelFree(HtsSmLevel* L)
{
  free(L->ang); free(L->mag); free(L->er); free(L->ec); free(L->eang);
  free(L->ecos); free(L->esin); free(L->gx); free(L->gy);
  memset(L, 0, sizeof *L);
}

void HtsShapeModelFree(void* p)
{
  HtsShapeModel* m = (HtsShapeModel*)p;
  int k;

  if (m != NULL)
  {
    for (k = 0; k < HTS_SM_MAX_LEVELS; k++)
    {
      free(m->pts[k]);
      free(m->pcos[k]);
      free(m->psin[k]);
    }
    free(m->gray);
    free(m->contour_offsets);
    free(m->contour_rows);
    free(m->contour_cols);
    if (m->search != NULL)
    {
      for (k = 0; k < m->search_levels; k++)
        HtsSmLevelFree(&m->search[k]);
      free(m->search);
    }
    free(m->search_pixels);
#if defined(_WIN32)
    if (m->search_lock_init)
      DeleteCriticalSection(&m->search_lock);
#endif
  }
  free(m);
}

#if defined(_WIN32)
typedef struct
{
  HtsSmLevel* levels;
  Himage const* image;
  int w;
  int h;
  volatile LONG remaining;
  HANDLE done;
  bool ok[HTS_SM_MAX_LEVELS];
} HtsSmBuildWork;

typedef struct
{
  HtsSmBuildWork* work;
  int level;
} HtsSmBuildTask;

static DWORD WINAPI HtsSmBuildTaskRun(void* parameter)
{
  HtsSmBuildTask* task = (HtsSmBuildTask*)parameter;
  HtsSmBuildWork* work = task->work;

  work->ok[task->level] = HtsSmLevelBuild(&work->levels[task->level], work->image,
                                          work->w, work->h, task->level);
  if (InterlockedDecrement(&work->remaining) == 0)
    SetEvent(work->done);
  return 0;
}
#endif

static bool HtsSmDomainContains(Hrlregion const* domain, int level,
                                double rr, double cc)
{
  INT4_8 scale = (INT4_8)1 << level;
  INT4_8 r = (INT4_8)floor(rr * (double)scale + 0.5);
  INT4_8 c = (INT4_8)floor(cc * (double)scale + 0.5);
  INT4_8 i;

  if (domain == NULL)
    return true;
  for (i = 0; i < (INT4_8)domain->num; i++)
    if (domain->rl[i].l == r && domain->rl[i].cb <= c && c <= domain->rl[i].ce)
      return true;
  return false;
}

static double HtsSmScoreOn(HtsShapeModel const* model, int level,
                           HtsSmLevel const* L, Hrlregion const* domain,
                           double rr, double cc, double rot, int step)
{
  double const* pts = model->pts[level];
  double const* pcos = model->pcos[level];
  double const* psin = model->psin[level];
  double sum = 0.0;
  double cr = cos(rot);
  double sr = sin(rot);
  int n = model->n_points[level];
  int i;

  if (n <= 0 || !HtsSmDomainContains(domain, level, rr, cc))
    return 0.0;
  if (step < 1)
    step = 1;
  for (i = 0; i < n; i += step)
  {
    double fr = rr + pts[i * 3 + 0];
    double fc = cc + pts[i * 3 + 1];
    int    r0 = (int)floor(fr);
    int    c0 = (int)floor(fc);
    double wr, wc, gx, gy, gn, ca, pc, ps;

    if (r0 < 1 || r0 >= L->h - 2 || c0 < 1 || c0 >= L->w - 2)
      continue;
    wr = fr - (double)r0;
    wc = fc - (double)c0;
    gx = (1.0 - wr) * ((1.0 - wc) * L->gx[r0 * L->w + c0] +
                       wc * L->gx[r0 * L->w + c0 + 1]) +
         wr * ((1.0 - wc) * L->gx[(r0 + 1) * L->w + c0] +
               wc * L->gx[(r0 + 1) * L->w + c0 + 1]);
    gy = (1.0 - wr) * ((1.0 - wc) * L->gy[r0 * L->w + c0] +
                       wc * L->gy[r0 * L->w + c0 + 1]) +
         wr * ((1.0 - wc) * L->gy[(r0 + 1) * L->w + c0] +
               wc * L->gy[(r0 + 1) * L->w + c0 + 1]);
    gn = sqrt(gx * gx + gy * gy);
    if (gn <= 0.0)
      continue;
    pc = pcos[i] * cr - psin[i] * sr;
    ps = psin[i] * cr + pcos[i] * sr;
    ca = (pc * gx + ps * gy) / gn;
    if (ca > 0.0)
      sum += ca;
  }
  return sum * (double)step / (double)n;
}

/* Hough vote for `pts` over [astart, astart+aext]; returns the best centre and
 * the rotation that produced it. */
static void HtsSmVote(double const* pts, int n, HtsSmLevel const* L,
                      Hrlregion const* domain, int level, double astart,
                      double aext, int nang, int edgeStep, int* out_r,
                      int* out_c, double* out_rot)
{
  unsigned short* vote;
  unsigned char* allowed;
  int    a, i, j;
  int    br = -1, bc = -1, bv = 0;
  double brot = astart;

  if (edgeStep < 1)
    edgeStep = 1;
  *out_r = 0;
  *out_c = 0;
  *out_rot = astart;
  vote = (unsigned short*)calloc((size_t)L->w * (size_t)L->h,
                                 sizeof(unsigned short));
  allowed = (unsigned char*)malloc((size_t)L->w * (size_t)L->h);
  if (vote == NULL || allowed == NULL)
  {
    free(vote);
    free(allowed);
    return;
  }
  {
    int r, c;

    for (r = 0; r < L->h; r++)
      for (c = 0; c < L->w; c++)
        allowed[r * L->w + c] = HtsSmDomainContains(domain, level, r, c) ? 1u : 0u;
  }
  for (a = 0; a < nang; a++)
  {
    double rot = astart + aext * (double)a / (double)nang;

    memset(vote, 0, (size_t)L->w * (size_t)L->h * sizeof(unsigned short));
    for (i = 0; i < n; i++)
    {
      double pr = pts[i * 3 + 0];
      double pc = pts[i * 3 + 1];
      double pa = pts[i * 3 + 2] + rot;
      double ca = cos(pa);
      double sa = sin(pa);

      for (j = 0; j < L->n_edge; j += edgeStep)
      {
        int vr, vc;

        if (ca * L->ecos[j] + sa * L->esin[j] < 0.95) /* more than 18 degrees apart */
          continue;
        vr = L->er[j] - (int)(pr + 0.5);
        vc = L->ec[j] - (int)(pc + 0.5);
        if (vr < 0 || vr >= L->h || vc < 0 || vc >= L->w ||
            allowed[vr * L->w + vc] == 0u)
          continue;
        if (vote[vr * L->w + vc] < 65535)
          vote[vr * L->w + vc]++;
      }
    }
    {
      int r, c;

      for (r = 0; r < L->h; r++)
        for (c = 0; c < L->w; c++)
          if (vote[r * L->w + c] > bv)
          {
            bv  = vote[r * L->w + c];
            br  = r;
            bc  = c;
            brot = rot;
          }
    }
  }
  free(allowed);
  free(vote);
  if (br >= 0 && bv >= 3)
  {
    *out_r = br;
    *out_c = bc;
    *out_rot = brot;
  }
}

/* find_shape_model(Image, ModelID : : AngleStart, AngleExtent, MinScore,
 *                  NumMatches, MaxOverlap, SubPixel, NumLevels, Greediness :
 *                  Row, Column, Angle, Score)
 *
 * A generalised Hough vote instead of an exhaustive position sweep: every
 * model point is paired with the image edge points whose gradient direction
 * agrees with it, and each pair votes for the position that would put the
 * model centre there.  That is both faster than scoring every offset and far
 * more tolerant of the deformation the example is about, because a vote only
 * needs the direction to agree, not the whole neighbourhood.  The winning
 * positions are then scored exactly so the answer is comparable. */
/* find_shape_model and find_scaled_shape_model share one body.  The scaled
 * operator inserts ScaleMin and ScaleMax after AngleExtent, which shifts
 * MinScore, NumMatches, MaxOverlap, SubPixel, NumLevels and Greediness by two
 * slots, and it reports an extra Scale result before Score.  hdevelop.exe
 * imports only T_find_scaled_shape_model from halconc.dll. */
static void HtsSmFindCore(Hproc_handle proc_handle, bool scaled)
{
  HProcInstance* p      = (HProcInstance*)proc_handle;
  HProcContext*  ctx    = p->ctx;
  Himage*        image  = HProcInObjImage(proc_handle, 1);
  Hrlregion*     domain = HProcInObjRegion(proc_handle, 1);
  Hkey           key    = HtsShapeModelKeyOf(HtsInCtrlSlotOf(ctx, 0));
  HtsHandle*     handle;
  HtsShapeModel* m;
  HProcParam*    pas    = HtsInCtrlSlotOf(ctx, 1);
  HProcParam*    pae    = HtsInCtrlSlotOf(ctx, 2);
  HProcParam*    pscore = HtsInCtrlSlotOf(ctx, scaled ? 5 : 3);
  HProcParam*    pnum   = HtsInCtrlSlotOf(ctx, scaled ? 6 : 4);
  HProcParam*    pnl    = HtsInCtrlSlotOf(ctx, scaled ? 9 : 7);
  double         astart, aext, minscore = 0.5;
  int            w, h, k, built = 0;
  int            nmax = 1;
  int            cached = 0;
  int            cache_lock = 0;
  HtsSmLevel*    L = NULL;
  double         mrow[8], mcol[8], mang[8], mscr[8];
  int            kept = 0;
  int            rr = 0, cc = 0;
  double         rot = 0.0, score = 0.0;
  double         lvl_score[HTS_SM_MAX_LEVELS];
  double         lvl_rot[HTS_SM_MAX_LEVELS];
  double         lvl_r[HTS_SM_MAX_LEVELS];
  double         lvl_c[HTS_SM_MAX_LEVELS];
  int            rep_level = 0;
  bool           tolerant = false;

  if (image == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (scaled)
  {
    HProcParam* pmin = HtsInCtrlSlotOf(ctx, 3);
    HProcParam* pmax = HtsInCtrlSlotOf(ctx, 4);
    double      smin = pmin != NULL && pmin->num > 0 ? HtsElemDouble(pmin, 0) : 1.0;
    double      smax = pmax != NULL && pmax->num > 0 ? HtsElemDouble(pmax, 0) : 1.0;

    if (fabs(smin - 1.0) > 1e-9 || fabs(smax - 1.0) > 1e-9)
    {
      HtsSmSay("find(scaled): scale range %.4f..%.4f not supported -> 8502",
               smin, smax);
      HProcFail(proc_handle, 8502);
      return;
    }
  }
  handle = HtsHandleLookup((void const*)key);
  m      = (HtsShapeModel*)HtsHandleData((void const*)key, HTS_HANDLE_SHAPE_MODEL);
  if (handle == NULL || m == NULL)
  {
    HProcFail(proc_handle, 5200);
    return;
  }
  astart = pas != NULL && pas->num > 0 ? HtsElemDouble(pas, 0) : 0.0;
  aext   = pae != NULL && pae->num > 0 ? HtsElemDouble(pae, 0) : 6.283185307179586;
  if (pscore != NULL && pscore->num > 0)
    minscore = HtsElemDouble(pscore, 0);
  if (pnum != NULL && pnum->num > 0)
  {
    nmax = (int)HtsElemLong(pnum, 0);
    if (nmax < 1)
      nmax = 1;
  }
  if (nmax > 8)
    nmax = 8;

  /* NumLevels = [levels, refinement].  A negative last element selects the
     "increased tolerance" mode the example relies on: the operator then
     reports the match on the lowest pyramid level on which a match was found,
     which is why a deformed part scores much higher there than on the full
     resolution. */
  if (pnl != NULL && pnl->num > 0)
  {
    int last = (int)HtsElemLong(pnl, pnl->num - 1);

    if (last < 0)
      tolerant = true;
  }

  w = (int)image->width;
  h = (int)image->height;

#if defined(_WIN32)
  EnterCriticalSection(&m->search_lock);
  cache_lock = 1;
#endif
  if (image->kind == BYTE_IMAGE)
  {
    size_t bytes = (size_t)w * (size_t)h;

    if (m->search != NULL && m->search_pixels != NULL &&
        m->search_width == w && m->search_height == h &&
        m->search_bytes == bytes &&
        memcmp(m->search_pixels, image->pixel.b, bytes) == 0)
    {
      L = m->search;
      built = m->search_levels;
      cached = 1;
    }
    else
    {
      if (m->search != NULL)
      {
        for (k = 0; k < m->search_levels; k++)
          HtsSmLevelFree(&m->search[k]);
        free(m->search);
      }
      free(m->search_pixels);
      m->search = NULL;
      m->search_pixels = NULL;
      m->search_levels = 0;
      m->search = (HtsSmLevel*)calloc((size_t)m->n_levels, sizeof(HtsSmLevel));
      L = m->search;
    }
  }
  if (L == NULL && image->kind != BYTE_IMAGE)
    L = (HtsSmLevel*)calloc((size_t)m->n_levels, sizeof(HtsSmLevel));
  if (L == NULL)
  {
#if defined(_WIN32)
    LeaveCriticalSection(&m->search_lock);
#endif
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  if (built == 0)
  {
#if defined(_WIN32)
  if (m->n_levels > 1)
  {
    HtsSmBuildWork work;
    HtsSmBuildTask tasks[HTS_SM_MAX_LEVELS];

    memset(&work, 0, sizeof work);
    work.levels = L;
    work.image = image;
    work.w = w;
    work.h = h;
    work.remaining = m->n_levels - 1;
    work.done = CreateEvent(NULL, TRUE, FALSE, NULL);
    if (work.done != NULL)
    {
      for (k = 1; k < m->n_levels; k++)
      {
        tasks[k].work = &work;
        tasks[k].level = k;
        if (!QueueUserWorkItem(HtsSmBuildTaskRun, &tasks[k], 0))
          HtsSmBuildTaskRun(&tasks[k]);
      }
      work.ok[0] = HtsSmLevelBuild(&L[0], image, w, h, 0);
      if (work.remaining > 0)
        (void)WaitForSingleObject(work.done, INFINITE);
      CloseHandle(work.done);
      for (k = 0; k < m->n_levels && work.ok[k]; k++)
        built++;
    }
  }
  if (built == 0)
#endif
    for (k = 0; k < m->n_levels; k++)
    {
      if (!HtsSmLevelBuild(&L[k], image, w, h, k))
        break;
      built++;
    }
  }
  if (built < 1)
  {
    if (image->kind == BYTE_IMAGE && m->search == L)
    {
      for (k = 0; k < built; k++)
        HtsSmLevelFree(&m->search[k]);
      free(m->search);
      m->search = NULL;
    }
    else
      free(L);
#if defined(_WIN32)
    LeaveCriticalSection(&m->search_lock);
#endif
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  if (image->kind == BYTE_IMAGE && !cached && m->search_pixels == NULL)
  {
    size_t bytes = (size_t)w * (size_t)h;

    m->search_pixels = (unsigned char*)malloc(bytes);
    if (m->search_pixels != NULL)
    {
      memcpy(m->search_pixels, image->pixel.b, bytes);
      m->search_bytes = bytes;
      m->search_width = w;
      m->search_height = h;
      m->search_levels = built;
    }
  }

  /* Coarse vote on the highest usable level. */
  {
    int top = built - 1;
    int nang = (int)(fabs(aext) / (0.02 * (double)(1 << top)));

    if (nang < 1)
      nang = 1;
    if (nang > 120)
      nang = 120;
    HtsSmVote(m->pts[top], m->n_points[top], &L[top], domain, top, astart,
              aext, nang, 1, &rr, &cc, &rot);
  }

  /* Refine downwards, halving the coordinate frame at every step. */
  for (k = built - 1; k >= 0; k--)
  {
    double step = 0.02 * (double)(1 << k);
    double bs   = -1.0;
    int    dr, dc, da;
    int    stage;

    if (k < built - 1)
    {
      rr *= 2;
      cc *= 2;
    }
    for (stage = 0; stage < 3; stage++)
    {
      int distance = stage == 0 ? 6 : stage == 1 ? 3 : 1;
      int angle_radius = aext == 0.0 ? 0 : stage == 0 ? 2 : stage == 1 ? 1 : 0;
      double br = (double)rr;
      double bc = (double)cc;
      double brot = rot;

      for (da = -angle_radius; da <= angle_radius; da++)
        for (dr = -distance; dr <= distance; dr += distance)
          for (dc = -distance; dc <= distance; dc += distance)
          {
            double sc = HtsSmScoreOn(m, k, &L[k], domain,
                                     br + (double)dr, bc + (double)dc,
                                     brot + (double)da * step,
                                     m->n_points[k] / 256);

            if (sc > bs)
            {
              bs   = sc;
              rr   = (int)(br + (double)dr);
              cc   = (int)(bc + (double)dc);
              rot  = brot + (double)da * step;
            }
          }
    }
    score = HtsSmScoreOn(m, k, &L[k], domain, rr, cc, rot, 1);
    lvl_score[k] = score;
    lvl_rot[k]   = rot;
    lvl_r[k]     = (double)rr;
    lvl_c[k]     = (double)cc;
    if (getenv("HTS_SM_DEBUG") != NULL)
      fprintf(stderr, "DBG   level %d: score=%.4f at %d,%d\n", k, score, rr, cc);
  }

  /* Sub-pixel refinement on the full resolution, the 'least_squares' /
     'interpolation' part of the shipped operator. */
  {
    double step = 0.002;
    double bs = score;
    double bestr = (double)rr;
    double bestc = (double)cc;
    double bestt = rot;
    int stage;

    for (stage = 0; stage < 3; stage++)
    {
      double delta = stage == 0 ? 1.0 : stage == 1 ? 0.5 : 0.25;
      double br = bestr;
      double bc = bestc;
      double brot = bestt;
      double dr, dc;
      int da;
      int angle_radius = aext == 0.0 ? 0 : 1;

      for (dr = -delta; dr <= delta + 0.001; dr += delta)
        for (dc = -delta; dc <= delta + 0.001; dc += delta)
          for (da = -angle_radius; da <= angle_radius; da++)
          {
            double sc = HtsSmScoreOn(m, 0, &L[0], domain, br + dr, bc + dc,
                                     brot + (double)da * step * delta,
                                     m->n_points[0] / 256);

            if (sc > bs)
            {
              bs    = sc;
              bestr = br + dr;
              bestc = bc + dc;
              bestt = brot + (double)da * step * delta;
            }
          }
    }
    lvl_r[0]     = bestr;
    lvl_c[0]     = bestc;
    lvl_rot[0]   = bestt;
    score        = HtsSmScoreOn(m, 0, &L[0], domain, bestr, bestc, bestt, 1);
    lvl_score[0] = score;
    kept = 1;
  }

  /* Report the level.  The shipped tolerance mode starts at the finest level
     and only walks towards coarser levels while the level score stays below
     MinScore, so the reported score belongs to the coarsest level that is
     still needed.  Verified on halogen_bulb_08 with the shipped matcher:
     MinScore 0.5 stops at level 0 (0.5389) while MinScore 0.7 walks past
     level 0/1/2 (0.5389/0.5720/0.6472) and stops at level 3 (0.7578). */
  rep_level = 0;
  if (tolerant)
  {
    for (k = 0; k < built; k++)
      if (lvl_score[k] >= minscore)
      {
        rep_level = k;
        break;
      }
    else
      rep_level = built - 1;
  }
  {
    double scale = (double)(1 << rep_level);

    mrow[0] = lvl_r[rep_level] * scale;
    mcol[0] = lvl_c[rep_level] * scale;
    mang[0] = lvl_rot[rep_level];
    mscr[0] = lvl_score[rep_level];
  }

  if (getenv("HTS_SM_DEBUG") != NULL)
    fprintf(stderr, "DBG peaks: score=%.3f at %.0f,%.0f ang=%.3f levels=%d\n",
            mscr[0], mrow[0], mcol[0], mang[0], m->n_levels);

  if (mscr[0] >= minscore &&
      HtsSmDomainContains(domain, rep_level, lvl_r[rep_level], lvl_c[rep_level]))
  {
    HtsOutDoubles(proc_handle, 0, mrow, 1);
    HtsOutDoubles(proc_handle, 1, mcol, 1);
    HtsOutDoubles(proc_handle, 2, mang, 1);
    if (scaled)
    {
      double one = 1.0; /* the model has no scale axis */

      HtsOutDoubles(proc_handle, 3, &one, 1);
      HtsOutDoubles(proc_handle, 4, mscr, 1);
    }
    else
      HtsOutDoubles(proc_handle, 3, mscr, 1);
  }
  else
  {
    int nout = scaled ? 5 : 4;
    int q;

    for (q = 0; q < nout; q++)
      HtsOutDoubles(proc_handle, q, NULL, 0);
  }
  (void)kept;
  if (image->kind != BYTE_IMAGE)
  {
    for (k = 0; k < built; k++)
      HtsSmLevelFree(&L[k]);
    free(L);
  }
#if defined(_WIN32)
  if (cache_lock)
    LeaveCriticalSection(&m->search_lock);
#endif
}

void HtsOpFindShapeModel(Hproc_handle proc_handle)
{
  HtsSmFindCore(proc_handle, false);
}

void HtsOpFindScaledShapeModel(Hproc_handle proc_handle)
{
  HtsSmFindCore(proc_handle, true);
}

/* ---------------------------------------------------------------- clear */

void HtsOpClearShapeModel(Hproc_handle proc_handle)
{
  HProcInstance* p   = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  Hkey           key = HtsShapeModelKeyOf(HtsInCtrlSlotOf(ctx, 0));
  HtsHandle*     h   = HtsHandleLookup((void const*)key);

  if (HtsHandleKindOf(h) == HTS_HANDLE_SHAPE_MODEL)
    HtsHandleForceDestroy(h);
}

/* --------------------------------------------------------- get_contours */

extern Herror HtsXldStoreContourKey(Hproc_handle proc_handle, double const* rows,
                                    double const* cols, INT4_8 n, Hkey* key);

void HtsOpGetShapeModelContours(Hproc_handle proc_handle)
{
  HProcContext* ctx = ((HProcInstance*)proc_handle)->ctx;
  HProcParam* pmodel = HtsInCtrlSlotOf(ctx, 0);
  Hkey key;
  HtsShapeModel* m;
  Hkey* keys;
  int i;
  Herror err = H_MSG_OK;

  if (pmodel == NULL || pmodel->num < 1)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  key = HtsShapeModelKeyOf(pmodel);
  m = (HtsShapeModel*)HtsHandleData((void const*)key, HTS_HANDLE_SHAPE_MODEL);
  if (m == NULL)
  {
    HProcFail(proc_handle, 5200);
    return;
  }
  keys = (Hkey*)calloc((size_t)m->n_contours, sizeof(Hkey));
  if (keys == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (i = 0; i < m->n_contours; i++)
  {
    int begin = m->contour_offsets[i];
    int end = m->contour_offsets[i + 1];

    err = HtsXldStoreContourKey(proc_handle, m->contour_rows + begin,
                                m->contour_cols + begin, end - begin, &keys[i]);
    if (err != H_MSG_OK)
      break;
  }
  if (HProcSetOutObjKeys(proc_handle, 1, keys, i) != H_MSG_OK)
    err = 7200;
  free(keys);
  if (err != H_MSG_OK)
    HProcFail(proc_handle, err);
}
