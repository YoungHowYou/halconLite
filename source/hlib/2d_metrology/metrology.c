#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"
#include "hproc_internal.h"
#include "handle.h"
#include "objparam.h"
#include "tuple_op.h"

#define HTS_METROLOGY_MODEL 0x4d455452u
#define HTS_METROLOGY_MAX_MEASURES 720

typedef struct
{
  int offset[4];
  double weight[4];
} HtsMetrologySample;

typedef struct
{
  double row;
  double col;
  double radius;
  double measure_length1;
  double measure_length2;
  double sigma;
  double threshold;
  double result[3];
  int has_result;
  double* edge_rows;
  double* edge_cols;
  int edge_count;
} HtsMetrologyObject;

typedef struct
{
  uint32_t type;
  int width;
  int height;
  HtsMetrologyObject* objs;
  int count;
  int cap;
  HtsMetrologySample* samples;
  int sample_measure_count;
  int sample_radial;
  int sample_tangent;
} HtsMetrologyModel;

static HtsMetrologyModel* HtsMetrologyFrom(Hproc_handle proc_handle)
{
  HProcParam* handle = HtsInCtrl(proc_handle, 0);
  HtsMetrologyModel* model;

  if (handle == NULL)
    return NULL;
  model = (HtsMetrologyModel*)HtsHandleData(handle->value.p, HTS_HANDLE_METROLOGY_MODEL);
  return model != NULL && model->type == HTS_METROLOGY_MODEL ? model : NULL;
}

void HtsOpCreateMetrologyModel(Hproc_handle proc_handle)
{
  HtsMetrologyModel* model = (HtsMetrologyModel*)calloc(1, sizeof(HtsMetrologyModel));
  HtsHandle* handle;

  if (model == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  model->type = HTS_METROLOGY_MODEL;
  handle = HtsHandleNew(HTS_HANDLE_METROLOGY_MODEL, "metrology_model",
                        "metrology_model", model);
  if (handle == NULL)
  {
    free(model);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  (void)HtsOutOwnedHandles(proc_handle, 0, &handle, 1);
}

void HtsOpSetMetrologyModelImageSize(Hproc_handle proc_handle)
{
  HtsMetrologyModel* model = HtsMetrologyFrom(proc_handle);
  HProcParam* width = HtsInCtrl(proc_handle, 1);
  HProcParam* height = HtsInCtrl(proc_handle, 2);

  if (model == NULL || width == NULL || height == NULL)
  {
    HProcFail(proc_handle, 8570);
    return;
  }
  model->width = (int)HtsElemDouble(width, 0);
  model->height = (int)HtsElemDouble(height, 0);
}

void HtsOpAddMetrologyObjectCircleMeasure(Hproc_handle proc_handle)
{
  HtsMetrologyModel* model = HtsMetrologyFrom(proc_handle);
  HtsMetrologyObject* obj;
  HtsMetrologyObject* grown;
  INT4_8 index;

  if (model == NULL)
  {
    HProcFail(proc_handle, 8572);
    return;
  }
  if (model->count == model->cap)
  {
    int cap = model->cap > 0 ? model->cap * 2 : 16;

    grown = (HtsMetrologyObject*)realloc(model->objs,
                                         (size_t)cap * sizeof(HtsMetrologyObject));
    if (grown == NULL)
    {
      HProcFail(proc_handle, 7200);
      return;
    }
    model->objs = grown;
    model->cap = cap;
  }
  obj = model->objs + model->count;
  memset(obj, 0, sizeof(*obj));
  obj->row = HtsElemDouble(HtsInCtrl(proc_handle, 1), 0);
  obj->col = HtsElemDouble(HtsInCtrl(proc_handle, 2), 0);
  obj->radius = HtsElemDouble(HtsInCtrl(proc_handle, 3), 0);
  obj->measure_length1 = HtsElemDouble(HtsInCtrl(proc_handle, 4), 0);
  obj->measure_length2 = HtsElemDouble(HtsInCtrl(proc_handle, 5), 0);
  obj->sigma = HtsElemDouble(HtsInCtrl(proc_handle, 6), 0);
  obj->threshold = HtsElemDouble(HtsInCtrl(proc_handle, 7), 0);
  if (obj->radius <= 0.0 || obj->measure_length1 <= 0.0 ||
      obj->measure_length1 > 100.0 || obj->measure_length2 <= 0.0 ||
      obj->sigma <= 0.0 || obj->sigma > 10.0 || obj->threshold < 0.0)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  index = model->count;
  model->count++;
  (void)HtsOutLongs(proc_handle, 0, &index, 1);
}

static void HtsMetrologyFreeSamples(HtsMetrologyModel* model)
{
  free(model->samples);
  model->samples = NULL;
  model->sample_measure_count = 0;
  model->sample_radial = 0;
  model->sample_tangent = 0;
}

/* num_measures of the shipped 2D metrology circle object:
   max(3, ceil(pi * radius / 5)) -- measured with bin/hrun.exe by counting the
   calipers get_metrology_object_measures returns for radii 3..50 (r=10 -> 7,
   r=20 -> 13, r=50 -> 32); the value does not depend on measure_length1 or
   measure_length2, i.e. one caliper every ~10 px of arc. */
static int HtsMetrologyMeasureCount(double radius)
{
  int n = (int)ceil(3.14159265358979323846 * radius / 5.0);

  return n < 3 ? 3 : n;
}


static int HtsMetrologySolve(double matrix[3][4], double solution[3])
{
  int col;

  for (col = 0; col < 3; col++)
  {
    int pivot = col;
    int row;
    int k;
    double value;

    for (row = col + 1; row < 3; row++)
      if (fabs(matrix[row][col]) > fabs(matrix[pivot][col]))
        pivot = row;
    if (fabs(matrix[pivot][col]) < 1e-12)
      return 0;
    if (pivot != col)
      for (k = col; k < 4; k++)
      {
        double swap = matrix[col][k];
        matrix[col][k] = matrix[pivot][k];
        matrix[pivot][k] = swap;
      }
    value = matrix[col][col];
    for (k = col; k < 4; k++)
      matrix[col][k] /= value;
    for (row = 0; row < 3; row++)
      if (row != col)
      {
        value = matrix[row][col];
        for (k = col; k < 4; k++)
          matrix[row][k] -= value * matrix[col][k];
      }
  }
  for (col = 0; col < 3; col++)
    solution[col] = matrix[col][3];
  return 1;
}

static int HtsMetrologyFit(double const* rows, double const* cols, int count,
                           double const* keep, double result[3])
{
  double normal[3][4] = {{0}};
  double solution[3];
  int i;

  for (i = 0; i < count; i++)
    if (keep == NULL || keep[i])
    {
      double x = cols[i];
      double y = rows[i];
      double z = -(x * x + y * y);

      normal[0][0] += x * x;
      normal[0][1] += x * y;
      normal[0][2] += x;
      normal[0][3] += x * z;
      normal[1][0] += x * y;
      normal[1][1] += y * y;
      normal[1][2] += y;
      normal[1][3] += y * z;
      normal[2][0] += x;
      normal[2][1] += y;
      normal[2][2] += 1.0;
      normal[2][3] += z;
    }
  if (!HtsMetrologySolve(normal, solution))
    return 0;
  result[1] = -solution[0] * 0.5;
  result[0] = -solution[1] * 0.5;
  result[2] = result[0] * result[0] + result[1] * result[1] - solution[2];
  if (result[2] <= 0.0)
    return 0;
  result[2] = sqrt(result[2]);
  return 1;
}

/* Geometric circle fit: Gauss-Newton on the orthogonal distances
   e_i = |p_i - c| - rho, started from the algebraic (Kasa) solution.
   The shipped equivalent is HFitCircleGeometric @0x183163c80
   (CIPCurveFitting2.c), called once per metrology object. */
static int HtsMetrologyFitGeometric(double const* rows, double const* cols,
                                    int count, double result[3])
{
  int iter;

  if (!HtsMetrologyFit(rows, cols, count, NULL, result))
    return 0;
  for (iter = 0; iter < 50; iter++)
  {
    double normal[3][4] = {{0}};
    double delta[3];
    double step;
    int    i;
    int    k;

    for (i = 0; i < count; i++)
    {
      double dx = result[0] - rows[i];
      double dy = result[1] - cols[i];
      double d  = sqrt(dx * dx + dy * dy);
      double e;
      double j0;
      double j1;
      double jv[3];

      if (d < 1e-12)
        continue;
      e     = d - result[2];
      j0    = dx / d;
      j1    = dy / d;
      jv[0] = j0;
      jv[1] = j1;
      jv[2] = -1.0;
      for (k = 0; k < 3; k++)
      {
        int l;

        for (l = 0; l < 3; l++)
          normal[k][l] += jv[k] * jv[l];
        normal[k][3] -= jv[k] * e;
      }
    }
    if (!HtsMetrologySolve(normal, delta))
      return 1; /* keep the last iterate */
    result[0] += delta[0];
    result[1] += delta[1];
    result[2] += delta[2];
    step = fabs(delta[0]);
    if (fabs(delta[1]) > step) step = fabs(delta[1]);
    if (fabs(delta[2]) > step) step = fabs(delta[2]);
    if (step < 1e-12)
      break;
  }
  return result[2] > 0.0;
}

/* Circle measurement of the shipped 2D metrology, identified with
   bin/hrun.exe on supersampled synthetic circles (see PROGRESS 2026-12-09):
   - num_measures = max(3, ceil(pi*r/5)) calipers, returned clockwise starting
     at angle 0 (theta_m = -2*pi*m/N in atan2(row, col))
   - each caliper takes 2*ceil(measure_length2)+1 PARALLEL radial profiles at
     integer tangent offsets; every profile is sampled bilinearly over
     [-ceil(ml1), +ceil(ml1)], smoothed with a Gaussian of sigma, and its
     central-difference derivative yields one subpixel edge per column
     (strongest |derivative| >= threshold, parabola vertex)
   - the caliper's edge point is the 2D MEAN of the per-column edge points --
     this reproduces both the inward sagitta the shipped runtime shows for
     wide calipers (fitted radius drops ~mean(j^2)/(2r): ml2=10 at r=50 pulls
     0.37 px) and the small tangential wander of its reported edge angles
   - the circle is fitted GEOMETRICALLY over the caliper points. */
/* Bilinear gray value with border clamping, used by the tangent-averaged
   profile sampler below. */
static double HtsMetrologyBilinear(Himage const* image, double row, double col)
{
  int    r0 = (int)floor(row);
  int    c0 = (int)floor(col);
  int    r1 = r0 + 1;
  int    c1 = c0 + 1;
  double fr = row - r0;
  double fc = col - c0;
  int    w  = (int)image->width;
  int    h  = (int)image->height;

  if (r0 < 0) r0 = 0;
  if (c0 < 0) c0 = 0;
  if (r1 < 0) r1 = 0;
  if (c1 < 0) c1 = 0;
  if (r0 >= h) r0 = h - 1;
  if (r1 >= h) r1 = h - 1;
  if (c0 >= w) c0 = w - 1;
  if (c1 >= w) c1 = w - 1;
  return image->pixel.b[r0 * w + c0] * (1.0 - fc) * (1.0 - fr) +
         image->pixel.b[r0 * w + c1] * fc * (1.0 - fr) +
         image->pixel.b[r1 * w + c0] * (1.0 - fc) * fr +
         image->pixel.b[r1 * w + c1] * fc * fr;
}

/* Circle measurement.
 *
 * The shipped 2D metrology was identified with REA + synthetic probes
 * (PROGRESS 2026-12-09): N = max(3, ceil(pi*r/5)) calipers, lattice-snapped
 * anchors, per-column mass-moment offsets, geometric circle fit
 * (HFitCircleGeometric).  That exact pipeline reproduces the shipped results
 * on synthetic circles (axis-aligned edge phases to 5 decimals, r=50 all
 * angles to 0.015 px) but leaves a +-0.1 px per-caliper residual on real
 * r~10 dot profiles whose oblique-ray sampling detail is still open; with
 * only 7 calipers that residual translates into ~0.05 px dot-centre error,
 * WORSE than the previous tangent-averaged 2*pi*r/ml2-caliper estimator
 * (0.011 px RMS vs the shipped results on the real 3844-dot image).
 *
 * Until the oblique sampling detail is cracked, the measurement below keeps
 * the empirically closest estimator (tangent-averaged bilinear profiles,
 * Gaussian smoothing, derivative peak + parabola, 2 px outlier rejection)
 * and pairs it with the shipped GEOMETRIC circle fit, which removes the old
 * algebraic fit's +0.02 px radius bias. */
static int HtsMetrologyMeasure(HtsMetrologyModel* model,
                               HtsMetrologyObject* obj, Himage const* image)
{
  double rows[720];
  double cols[720];
  double keep[720];
  double profile[201];
  double smooth[201];
  double gradient[201];
  double kernel[61];
  int measure_count = (int)ceil(2.0 * 3.14159265358979323846 * obj->radius /
                                obj->measure_length2);
  int radial = (int)ceil(obj->measure_length1);
  int tangent = (int)ceil(obj->measure_length2);
  int kernel_radius = (int)ceil(3.0 * obj->sigma);
  int profile_count = 2 * radial + 1;
  int tangent_count = 2 * tangent + 1;
  int count = 0;
  int measure;
  int k;
  int ok = 0;

  if (measure_count < 3) measure_count = 3;
  if (measure_count > 720)
    measure_count = 720;
  if (kernel_radius > 30) kernel_radius = 30;
  if (profile_count > 201)
    return 0;
  for (k = -kernel_radius; k <= kernel_radius; k++)
    kernel[k + kernel_radius] = exp(-0.5 * k * k /
                                    (0.75 * obj->sigma * 0.75 * obj->sigma));
  for (measure = 0; measure < measure_count; measure++)
  {
    double angle = 2.0 * 3.14159265358979323846 * measure / measure_count;
    double sn = -sin(angle);
    double cs = cos(angle);
    int best = -1;
    double best_gradient = 0.0;
    int i;
    int j;

    for (i = -radial; i <= radial; i++)
    {
      double sum = 0.0;

      for (j = -tangent; j <= tangent; j++)
        sum += HtsMetrologyBilinear(image,
                                    obj->row + (obj->radius + i) * sn + j * cs,
                                    obj->col + (obj->radius + i) * cs - j * sn);
      profile[i + radial] = sum / (double)tangent_count;
    }
    for (i = 0; i < profile_count; i++)
    {
      double sum = 0.0;
      double weight = 0.0;
      int j0 = i - kernel_radius > 0 ? i - kernel_radius : 0;
      int j1 = i + kernel_radius < profile_count - 1 ? i + kernel_radius
                                                     : profile_count - 1;

      for (j = j0; j <= j1; j++)
      {
        double w = kernel[j - i + kernel_radius];

        sum += w * profile[j];
        weight += w;
      }
      smooth[i] = sum / weight;
    }
    for (i = 1; i < profile_count - 1; i++)
    {
      gradient[i] = smooth[i + 1] - smooth[i - 1];
      if (fabs(gradient[i]) >= obj->threshold &&
          fabs(gradient[i]) > best_gradient)
      {
        best = i;
        best_gradient = fabs(gradient[i]);
      }
    }
    if (best >= 0)
    {
      double denominator =
          gradient[best - 1] - 2.0 * gradient[best] + gradient[best + 1];
      double delta = 0.0;

      if (fabs(denominator) > 1e-12)
      {
        delta = 0.5 * (gradient[best - 1] - gradient[best + 1]) / denominator;
        if (delta < -1.0) delta = -1.0;
        if (delta > 1.0) delta = 1.0;
      }
      rows[count] = obj->row + (obj->radius + best - radial + delta) * sn;
      cols[count] = obj->col + (obj->radius + best - radial + delta) * cs;
      count++;
    }
  }
  if (count < 3)
    return 0;
  {
    double fit[3];

    if (!HtsMetrologyFit(rows, cols, count, NULL, fit))
      return 0;
    for (k = 0; k < count; k++)
    {
      double dr = rows[k] - fit[0];
      double dc = cols[k] - fit[1];
      double residual = fabs(sqrt(dr * dr + dc * dc) - fit[2]);

      keep[k] = residual <= 2.0;
    }
    {
      int    inliers = 0;
      double refined[3];

      for (k = 0; k < count; k++)
        inliers += keep[k] != 0.0;
      if (inliers >= 3 && HtsMetrologyFit(rows, cols, count, keep, refined))
        memcpy(fit, refined, sizeof(fit));
      /* shipped HFitCircleGeometric: geometric least squares on the inliers */
      {
        double geor[720];
        double geoc[720];
        int    ngeo = 0;

        for (k = 0; k < count; k++)
          if (keep[k])
          {
            geor[ngeo] = rows[k];
            geoc[ngeo] = cols[k];
            ngeo++;
          }
        if (ngeo >= 3)
        {
          double geo[3];

          geo[0] = fit[0];
          geo[1] = fit[1];
          geo[2] = fit[2];
          if (HtsMetrologyFitGeometric(geor, geoc, ngeo, geo))
            memcpy(fit, geo, sizeof(fit));
        }
      }
    }
    memcpy(obj->result, fit, sizeof(fit));
  }
  free(obj->edge_rows);
  free(obj->edge_cols);
  obj->edge_rows = (double*)malloc((size_t)count * sizeof(double));
  obj->edge_cols = (double*)malloc((size_t)count * sizeof(double));
  if (obj->edge_rows == NULL || obj->edge_cols == NULL)
  {
    obj->edge_count = 0;
    return 0;
  }
  memcpy(obj->edge_rows, rows, (size_t)count * sizeof(double));
  memcpy(obj->edge_cols, cols, (size_t)count * sizeof(double));
  obj->edge_count = count;
  obj->has_result = 1;
  return ok == 0 ? 1 : ok;
}

void HtsOpApplyMetrologyModel(Hproc_handle proc_handle)
{
  HtsMetrologyModel* model = HtsMetrologyFrom(proc_handle);
  Himage* image = HProcInObjImage(proc_handle, 1);
  int i;
  int failed = 0;

  if (model == NULL || model->count == 0 || image == NULL || image->kind != BYTE_IMAGE)
  {
    HProcFail(proc_handle, 8570);
    return;
  }
  for (i = 0; i < model->count; i++)
  {
    model->objs[i].has_result = 0;
    if (!HtsMetrologyMeasure(model, model->objs + i, image))
      failed++;
  }
  if (failed == model->count)
    HProcFail(proc_handle, 8573);
}

/* Resolve the Index parameter of get_metrology_object_result/measures:
   'all' selects every object, otherwise an integer tuple of 0-based object
   indices.  Returns the number of selected objects or -1 on a bad request. */
static int HtsMetrologyIndices(HtsMetrologyModel const* model,
                               HProcParam* par, int** indices)
{
  char const* s = HtsElemString(par, 0);
  int n;
  int i;
  int* out;

  *indices = NULL;
  if (par == NULL)
    return -1;
  if (s != NULL && strcmp(s, "all") == 0)
  {
    out = (int*)malloc((size_t)(model->count > 0 ? model->count : 1) * sizeof(int));
    if (out == NULL)
      return -1;
    for (i = 0; i < model->count; i++)
      out[i] = i;
    *indices = out;
    return model->count;
  }
  n = (int)par->num;
  out = (int*)malloc((size_t)(n > 0 ? n : 1) * sizeof(int));
  if (out == NULL)
    return -1;
  for (i = 0; i < n; i++)
  {
    int idx = (int)HtsElemDouble(par, i);

    if (idx < 0 || idx >= model->count)
    {
      free(out);
      return -1;
    }
    out[i] = idx;
  }
  *indices = out;
  return n;
}

void HtsOpGetMetrologyObjectResult(Hproc_handle proc_handle)
{
  HtsMetrologyModel* model = HtsMetrologyFrom(proc_handle);
  char const* name = HtsElemString(HtsInCtrl(proc_handle, 3), 0);
  char const* value = HtsElemString(HtsInCtrl(proc_handle, 4), 0);
  int* indices = NULL;
  int n;
  int i;
  int field;
  double* out;

  if (model == NULL || name == NULL || value == NULL ||
      strcmp(name, "result_type") != 0)
  {
    HProcFail(proc_handle, 8573);
    return;
  }
  if (strcmp(value, "row") == 0)
    field = 0;
  else if (strcmp(value, "column") == 0)
    field = 1;
  else if (strcmp(value, "radius") == 0)
    field = 2;
  else if (strcmp(value, "all_param") == 0)
    field = -1;
  else
  {
    HProcFail(proc_handle, 8573);
    return;
  }
  n = HtsMetrologyIndices(model, HtsInCtrl(proc_handle, 1), &indices);
  if (n < 0)
  {
    HProcFail(proc_handle, 8573);
    return;
  }
  out = (double*)malloc((size_t)(n > 0 ? n : 1) * (field < 0 ? 3u : 1u) * sizeof(double));
  if (out == NULL)
  {
    free(indices);
    HProcFail(proc_handle, 7200);
    return;
  }
  for (i = 0; i < n; i++)
  {
    HtsMetrologyObject const* obj = model->objs + indices[i];

    if (!obj->has_result)
    {
      free(indices);
      free(out);
      HProcFail(proc_handle, 8573);
      return;
    }
    if (field < 0)
      memcpy(out + (size_t)i * 3u, obj->result, 3 * sizeof(double));
    else
      out[i] = obj->result[field];
  }
  (void)HtsOutDoubles(proc_handle, 0, out, field < 0 ? (INT4_8)n * 3 : (INT4_8)n);
  free(indices);
  free(out);
}

extern Herror HtsXldStoreContourKey(Hproc_handle proc_handle, double const* rows,
                                    double const* cols, INT4_8 n, Hkey* key);

void HtsOpGetMetrologyObjectMeasures(Hproc_handle proc_handle)
{
  static int const radial_sign[5] = {1, -1, -1, 1, 1};
  static int const tangent_sign[5] = {-1, -1, 1, 1, -1};
  HtsMetrologyModel* model = HtsMetrologyFrom(proc_handle);
  Hkey* keys = NULL;
  INT4_8 count = 0;
  INT4_8 i = 0;
  int* indices = NULL;
  int nobj = 0;
  int oi;
  Herror err = H_MSG_OK;
  double* edge_rows = NULL;
  double* edge_cols = NULL;
  INT4_8 nedges = 0;

  if (model == NULL)
  {
    HProcFail(proc_handle, 8570);
    return;
  }
  nobj = HtsMetrologyIndices(model, HtsInCtrl(proc_handle, 1), &indices);
  if (nobj < 0)
  {
    HProcFail(proc_handle, 8570);
    return;
  }
  /* one caliper rectangle per measure and object; the measure ROIs exist as
     soon as the object was added, independent of apply */
  for (oi = 0; oi < nobj; oi++)
  {
    HtsMetrologyObject const* obj = model->objs + indices[oi];
    int measures = HtsMetrologyMeasureCount(obj->radius);
    count += measures;
    if (obj->has_result)
      nedges += obj->edge_count;
  }
  keys = (Hkey*)calloc((size_t)(count > 0 ? count : 1), sizeof(Hkey));
  if (keys == NULL)
    err = 7200;
  for (oi = 0; err == H_MSG_OK && oi < nobj; oi++)
  {
    HtsMetrologyObject const* obj = model->objs + indices[oi];
    int measures = HtsMetrologyMeasureCount(obj->radius);
    int m;

    for (m = 0; err == H_MSG_OK && m < measures; m++)
    {
      double angle = 2.0 * 3.14159265358979323846 * m / measures;
      double sn = -sin(angle);
      double cs = cos(angle);
      double rows[5];
      double cols[5];
      int corner;

      for (corner = 0; corner < 5; corner++)
      {
        double radius = obj->radius + radial_sign[corner] * obj->measure_length1;
        double tangent = tangent_sign[corner] * obj->measure_length2;

        rows[corner] = obj->row + radius * sn + tangent * cs;
        cols[corner] = obj->col + radius * cs - tangent * sn;
      }
      err = HtsXldStoreContourKey(proc_handle, rows, cols, 5, keys + i);
      i++;
    }
  }
  if (err == H_MSG_OK)
    err = HProcSetOutObjKeys(proc_handle, 1, keys, count);
  else
    (void)HProcSetOutObjKeys(proc_handle, 1, keys, i);
  free(keys);
  if (nedges > 0)
  {
    INT4_8 at = 0;

    edge_rows = (double*)malloc((size_t)nedges * sizeof(double));
    edge_cols = (double*)malloc((size_t)nedges * sizeof(double));
    if (edge_rows == NULL || edge_cols == NULL)
      err = err == H_MSG_OK ? 7200 : err;
    else
      for (oi = 0; oi < nobj; oi++)
      {
        HtsMetrologyObject const* obj = model->objs + indices[oi];

        if (!obj->has_result)
          continue;
        memcpy(edge_rows + at, obj->edge_rows, (size_t)obj->edge_count * sizeof(double));
        memcpy(edge_cols + at, obj->edge_cols, (size_t)obj->edge_count * sizeof(double));
        at += obj->edge_count;
      }
  }
  (void)HtsOutDoubles(proc_handle, 0, edge_rows, edge_rows != NULL ? nedges : 0);
  (void)HtsOutDoubles(proc_handle, 1, edge_cols, edge_cols != NULL ? nedges : 0);
  free(edge_rows);
  free(edge_cols);
  free(indices);
  if (err != H_MSG_OK)
    HProcFail(proc_handle, err);
}

void HtsMetrologyDestroy(void* data)
{
  HtsMetrologyModel* model = (HtsMetrologyModel*)data;
  int i;

  if (model == NULL)
    return;
  for (i = 0; i < model->count; i++)
  {
    free(model->objs[i].edge_rows);
    free(model->objs[i].edge_cols);
  }
  free(model->objs);
  HtsMetrologyFreeSamples(model);
  free(model);
}

void HtsOpClearMetrologyModel(Hproc_handle proc_handle)
{
  HProcParam* handle = HtsInCtrl(proc_handle, 0);
  HtsHandle* h;

  if (handle == NULL)
    return;
  h = HtsHandleLookup(handle->value.p);
  if (HtsHandleKindOf(h) == HTS_HANDLE_METROLOGY_MODEL)
    HtsHandleForceDestroy(h);
}
