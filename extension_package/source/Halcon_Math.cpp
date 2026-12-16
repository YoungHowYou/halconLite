/*****************************************************************************
 * extmath.cpp -- Halcon_SoftwarePackage port: Math module (std_*, eigen_*,
 *               arma_interp1) as native litecore operators.
 *
 * Interfaces mirror the extension package DEFs 1:1.  All operators work on
 * single channel FLOAT_IMAGE (real) matrices; error codes 30001+ match the
 * extension supply layer.
 *
 *****************************************************************************/

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

#include <Eigen/Dense>

#include "Halcon.h"
#include "hlib/DBNew.h"
#include "objparam.h"
#include "imgbase.h"
#include "tuple_op.h"

extern "C" {

/* Build the full-image domain: one run per row. */
static Hrlregion* HtsExtFullDomain(int width, int height)
{
  Hrlregion* region = HtsRegionAlloc((size_t)height);
  int        r;

  if (region == NULL)
    return NULL;
  for (r = 0; r < height; r++)
    if (HtsRegionAddRun(region, r, 0, width - 1) != H_MSG_OK)
    {
      free(region);
      return NULL;
    }
  return region;
}

/* Allocate a FLOAT_IMAGE output of w x h, publish it as output object `par`
   with a full-image domain, and return the writable pixel buffer (or NULL on
   failure, with the error already pending). */
static float* HtsExtNewFloatImage(Hproc_handle ph, int par, int w, int h)
{
  Himage*    image  = HtsImageAlloc(FLOAT_IMAGE, w, h);
  Hrlregion* domain;
  Herror     err;

  if (image == NULL)
  {
    HProcFail(ph, H_MSG_FAIL);
    return NULL;
  }
  domain = HtsExtFullDomain(w, h);
  if (domain == NULL)
  {
    HtsImageFree(image);
    HProcFail(ph, H_MSG_FAIL);
    return NULL;
  }
  err = HProcSetOutObjImage(ph, par, image, domain);
  if (err != H_MSG_OK)
  {
    HtsImageFree(image);
    free(domain);
    HProcFail(ph, err);
    return NULL;
  }
  return image->pixel.f;
}

/* Read input control par (0-based) as a number; accepts LONG and DOUBLE. */
static bool HtsExtCtrlNumber(Hproc_handle ph, int par, double* value)
{
  HProcParam* slot = HtsInCtrl(ph, par);

  if (slot == NULL || slot->num != 1)
    return false;
  if (slot->type == HPROC_PARAM_TYPE_LONG)
  {
    *value = (double)slot->elem.l[0];
    return true;
  }
  if (slot->type == HPROC_PARAM_TYPE_DOUBLE)
  {
    *value = slot->elem.d[0];
    return true;
  }
  return false;
}

/* ---- std_sort (opid 2318) ------------------------------------------------- *
 * std_sort(image : imageOut : descending) -- flattened ascending/descending
 * sort, result reshaped back to the input size. Extension semantic: whole
 * image is sorted regardless of the domain; output domain is the full rect.
 */
extern "C" Herror HCstd_sort(Hproc_handle proc_handle) {
  Himage* image = HProcInObjImage(proc_handle, 1);
  double  descending;
  int     total;
  int     i;

  if (image == NULL)
    return H_MSG_OK;
  if (image->kind != FLOAT_IMAGE)
  {
    return 30001;
  }
  if (!HtsExtCtrlNumber(proc_handle, 0, &descending))
  {
    return 1201;
  }
  total = (int)image->width * (int)image->height;
  {
    std::vector<double> v(image->pixel.f, image->pixel.f + total);

    if (descending != 0.0)
      std::sort(v.begin(), v.end(), std::greater<double>());
    else
      std::sort(v.begin(), v.end());

    float* out = HtsExtNewFloatImage(proc_handle, 1, (int)image->width,
                                     (int)image->height);
    if (out == NULL)
      return H_MSG_OK;
    for (i = 0; i < total; i++)
      out[i] = (float)v[(size_t)i];
  }

  return H_MSG_OK;}

/* ---- eigen_svd (opid 2320) ------------------------------------------------ *
 * eigen_svd(imageA : imageU, imageS, imageV ::) -- A: m x n, full U/V,
 * S: 1 x min(m,n). Mirrors the extension supply (Eigen::JacobiSVD).
 */
extern "C" Herror HCeigen_svd(Hproc_handle proc_handle) {
  Himage* image = HProcInObjImage(proc_handle, 1);
  int     m;
  int     n;
  int     r;
  int     c;
  int     k;

  if (image == NULL)
    return H_MSG_OK;
  if (image->kind != FLOAT_IMAGE)
  {
    return 30001;
  }
  m = (int)image->height;
  n = (int)image->width;
  {
    Eigen::MatrixXd A(m, n);
    const float*    p = image->pixel.f;

    for (r = 0; r < m; r++)
      for (c = 0; c < n; c++)
        A(r, c) = p[(size_t)r * (size_t)n + (size_t)c];

    Eigen::JacobiSVD<Eigen::MatrixXd> svd(A, Eigen::ComputeFullU |
                                               Eigen::ComputeFullV);
    Eigen::MatrixXd                   U = svd.matrixU();
    Eigen::VectorXd                   S = svd.singularValues();
    Eigen::MatrixXd                   V = svd.matrixV();

    float* outU = HtsExtNewFloatImage(proc_handle, 1, m, m);

    if (outU == NULL)
      return H_MSG_OK;
    for (r = 0; r < m; r++)
      for (c = 0; c < m; c++)
        outU[(size_t)r * (size_t)m + (size_t)c] = (float)U(r, c);

    k = (int)S.size();
    float* outS = HtsExtNewFloatImage(proc_handle, 2, k, 1);

    if (outS == NULL)
      return H_MSG_OK;
    for (int i = 0; i < k; i++)
      outS[i] = (float)S(i);

    float* outV = HtsExtNewFloatImage(proc_handle, 3, n, n);

    if (outV == NULL)
      return H_MSG_OK;
    for (r = 0; r < n; r++)
      for (c = 0; c < n; c++)
        outV[(size_t)r * (size_t)n + (size_t)c] = (float)V(r, c);
  }

  return H_MSG_OK;}
/* ---- std_nth_element (opid 2317) ------------------------------------------ *
 * std_nth_element(image : : nIndex : value) -- the n-th smallest element of
 * the flattened image (0-based), per the extension supply.
 */
extern "C" Herror HCstd_nth_element(Hproc_handle proc_handle) {
  Himage* image = HProcInObjImage(proc_handle, 1);
  double  n;
  int     total;

  if (image == NULL)
    return H_MSG_OK;
  if (image->kind != FLOAT_IMAGE)
  {
    return 30001;
  }
  if (!HtsExtCtrlNumber(proc_handle, 0, &n))
  {
    return 1201;
  }
  total = (int)image->width * (int)image->height;
  if (n < 0 || n >= (double)total)
  {
    return 30002;
  }
  {
    std::vector<double> v(image->pixel.f, image->pixel.f + total);

    std::nth_element(v.begin(), v.begin() + (size_t)n, v.end());
    HtsOutDoubles(proc_handle, 0, &v[(size_t)n], 1);
  }

  return H_MSG_OK;}

/* ---- std_lower_bound (opid 2319) ------------------------------------------ *
 * std_lower_bound(image : : value : index) -- first position of the
 * flattened (ascending) image whose value is >= Value.
 */
extern "C" Herror HCstd_lower_bound(Hproc_handle proc_handle) {
  Himage* image = HProcInObjImage(proc_handle, 1);
  double  value;
  int     total;

  if (image == NULL)
    return H_MSG_OK;
  if (image->kind != FLOAT_IMAGE)
  {
    return 30001;
  }
  if (!HtsExtCtrlNumber(proc_handle, 0, &value))
  {
    return 1201;
  }
  total = (int)image->width * (int)image->height;
  {
    std::vector<double> v(image->pixel.f, image->pixel.f + total);
    INT4_8              index = (INT4_8)(std::lower_bound(v.begin(), v.end(),
                                                         value) - v.begin());

    HtsOutLongs(proc_handle, 0, &index, 1);
  }

  return H_MSG_OK;}

/* ---- eigen_ldlt / eigen_llt (opids 2321 / 2322) --------------------------- */
static void HtsExtEigenSolve(Hproc_handle proc_handle, bool use_ldlt)
{
  Himage* imageA = HProcInObjImage(proc_handle, 1);
  Himage* imageB = HProcInObjImage(proc_handle, 2);
  int     n;
  int     k;
  int     r;
  int     c;

  if (imageA == NULL || imageB == NULL)
    return;
  if (imageA->kind != FLOAT_IMAGE || imageB->kind != FLOAT_IMAGE)
  {
    HProcFail(proc_handle, 30001);
    return;
  }
  n = (int)imageA->height;
  if ((int)imageA->width != n)
  {
    HProcFail(proc_handle, 30002); /* A must be square */
    return;
  }
  k = (int)imageB->width;
  if ((int)imageB->height != n)
  {
    HProcFail(proc_handle, 30003); /* B rows must match A */
    return;
  }
  {
    Eigen::MatrixXd     A(n, n);
    Eigen::MatrixXd     b(n, k);
    const float*        pa = imageA->pixel.f;
    const float*        pb = imageB->pixel.f;
    Eigen::MatrixXd     x;

    for (r = 0; r < n; r++)
      for (c = 0; c < n; c++)
        A(r, c) = pa[(size_t)r * (size_t)n + (size_t)c];
    for (r = 0; r < n; r++)
      for (c = 0; c < k; c++)
        b(r, c) = pb[(size_t)r * (size_t)k + (size_t)c];

    if (use_ldlt)
      x = A.ldlt().solve(b);
    else
      x = A.llt().solve(b);

    float* out = HtsExtNewFloatImage(proc_handle, 1, k, n);

    if (out == NULL)
      return;
    for (r = 0; r < n; r++)
      for (c = 0; c < k; c++)
        out[(size_t)r * (size_t)k + (size_t)c] = (float)x(r, c);
  }
}

extern "C" Herror HCeigen_ldlt(Hproc_handle proc_handle) {
  HtsExtEigenSolve(proc_handle, true);

  return H_MSG_OK;}

extern "C" Herror HCeigen_llt(Hproc_handle proc_handle) {
  HtsExtEigenSolve(proc_handle, false);

  return H_MSG_OK;}

/* ---- arma_interp1 (opid 2323) --------------------------------------------- *
 * arma_interp1(imageX, imageY, imageXI : imageYI : interpMethod) -- native
 * mirror of Armadillo::interp1 as linked by the extension package (nearest /
 * linear / *nearest / *linear by the first two characters of the method,
 * anything else fails with 30003 exactly like the armadillo exception in the
 * extension supply).
 *
 * Semantics replicated from armadillo_bits/fn_interp1.hpp:
 *   - plain "nearest"/"linear": X is sorted and de-duplicated first; an
 *     unsorted XI is sorted with scatter-back (a NaN in an unsorted XI fails,
 *     matching sort_index's exception);
 *   - "*nearest"/"*linear": X is used as given, XI in the given order (the
 *     forward scan keeps its position between elements, so order matters);
 *   - outside [min(X), max(X)] the result is NaN (the supply passes no
 *     extrapolation value), NaN xi gives NaN.
 */
static void HtsExtInterpNearest(std::vector<double> const& xg,
                                std::vector<double> const& yg,
                                std::vector<double> const& xi,
                                std::vector<double>&       yi)
{
  double const xg_min = *std::min_element(xg.begin(), xg.end());
  double const xg_max = *std::max_element(xg.begin(), xg.end());
  size_t       best_j = 0;
  size_t const ng = xg.size();

  yi.resize(xi.size());
  for (size_t i = 0; i < xi.size(); i++)
  {
    double best_err = HUGE_VAL;
    double const xv = xi[i];

    if (xv < xg_min || xv > xg_max)
    {
      yi[i] = std::numeric_limits<double>::quiet_NaN();
      continue;
    }
    if (xv != xv) /* NaN */
    {
      yi[i] = std::numeric_limits<double>::quiet_NaN();
      continue;
    }
    for (size_t j = best_j; j < ng; j++)
    {
      double const tmp = xg[j] - xv;
      double const err = tmp >= 0.0 ? tmp : -tmp;

      if (err >= best_err)
        break;
      best_err = err;
      best_j   = j;
    }
    yi[i] = yg[best_j];
  }
}

static void HtsExtInterpLinear(std::vector<double> const& xg,
                               std::vector<double> const& yg,
                               std::vector<double> const& xi,
                               std::vector<double>&       yi)
{
  double const xg_min = *std::min_element(xg.begin(), xg.end());
  double const xg_max = *std::max_element(xg.begin(), xg.end());
  size_t       a_best_j = 0;
  size_t       b_best_j = 0;
  size_t const ng = xg.size();

  yi.resize(xi.size());
  for (size_t i = 0; i < xi.size(); i++)
  {
    double xv = xi[i];

    if (xv < xg_min || xv > xg_max)
    {
      yi[i] = std::numeric_limits<double>::quiet_NaN();
      continue;
    }
    if (xv != xv)
    {
      yi[i] = std::numeric_limits<double>::quiet_NaN();
      continue;
    }
    {
      double a_best_err = HUGE_VAL;
      double b_best_err;

      for (size_t j = a_best_j; j < ng; j++)
      {
        double const tmp = xg[j] - xv;
        double const err = tmp >= 0.0 ? tmp : -tmp;

        if (err >= a_best_err)
          break;
        a_best_err = err;
        a_best_j   = j;
      }
      if (xg[a_best_j] - xv <= 0.0)
        b_best_j = (a_best_j + 1 < ng) ? a_best_j + 1 : a_best_j;
      else
        b_best_j = (a_best_j >= 1) ? a_best_j - 1 : a_best_j;
      b_best_err = fabs(xg[b_best_j] - xv);
      if (a_best_j > b_best_j)
      {
        std::swap(a_best_j, b_best_j);
        std::swap(a_best_err, b_best_err);
      }
      double const weight = (a_best_err > 0.0)
                                ? a_best_err / (a_best_err + b_best_err)
                                : 0.0;
      yi[i] = (1.0 - weight) * yg[a_best_j] + weight * yg[b_best_j];
    }
  }
}

extern "C" Herror HCarma_interp1(Hproc_handle proc_handle) {
  Himage*    imageX  = HProcInObjImage(proc_handle, 1);
  Himage*    imageY  = HProcInObjImage(proc_handle, 2);
  Himage*    imageXI = HProcInObjImage(proc_handle, 3);
  HProcParam* method = HtsInCtrl(proc_handle, 0);
  char const* m;
  int         sig;
  int         n;
  int         mxi;
  int         i;

  if (imageX == NULL || imageY == NULL || imageXI == NULL)
    return H_MSG_OK;
  if (imageX->kind != FLOAT_IMAGE || imageY->kind != FLOAT_IMAGE ||
      imageXI->kind != FLOAT_IMAGE)
  {
    return 30001;
  }
  if (method == NULL || method->num != 1 || !HtsElemIsString(method, 0))
  {
    return 1302;
  }
  m = HtsElemString(method, 0);
  if (m == NULL)
    m = "";
  n = (int)imageX->width * (int)imageX->height;
  if ((int)imageY->width * (int)imageY->height != n)
  {
    return 30002;
  }
  if (n < 2)
  {
    return 30003;
  }
  mxi = (int)imageXI->width * (int)imageXI->height;

  /* method dispatch on the first two characters, like armadillo */
  sig = 0;
  if (m[0] == 'n')
    sig = 10;
  else if (m[0] == 'l')
    sig = 20;
  else if (m[0] == '*' && m[1] == 'n')
    sig = 11;
  else if (m[0] == '*' && m[1] == 'l')
    sig = 21;
  if (sig == 0)
  {
    return 30003;
  }
  {
    std::vector<double> xg(imageX->pixel.f, imageX->pixel.f + n);
    std::vector<double> yg(imageY->pixel.f, imageY->pixel.f + n);
    std::vector<double> xi(imageXI->pixel.f, imageXI->pixel.f + mxi);
    std::vector<double> xi_work;
    std::vector<size_t> scatter;
    std::vector<double> yi;
    bool                xi_sorted = true;

    /* plain variants: sanitise X (sort + unique) and sort XI with
       scatter-back; NaN in an unsorted XI fails like arma::sort_index. */
    if (sig == 10 || sig == 20)
    {
      std::vector<size_t> order(n);

      for (i = 0; i < n; i++)
        order[(size_t)i] = (size_t)i;
      std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        return xg[a] < xg[b];
      });
      {
        std::vector<double> sx;
        std::vector<double> sy;

        for (size_t idx : order)
        {
          if (!sx.empty() && sx.back() == xg[idx])
            continue;
          sx.push_back(xg[idx]);
          sy.push_back(yg[idx]);
        }
        if (sx.size() < 2)
        {
          return 30003;
        }
        xg.swap(sx);
        yg.swap(sy);
      }
      for (i = 1; i < mxi; i++)
        if (xi[(size_t)i] < xi[(size_t)i - 1])
        {
          xi_sorted = false;
          break;
        }
      /* arma's is_sorted() does not detect NaN: a NaN makes the scan above
         keep xi_sorted as-is only when the rest is ordered; sort_index on a
         tuple containing NaN throws -- mirror by failing when we must sort
         and any element is NaN. */
      if (!xi_sorted)
      {
        bool has_nan = false;

        for (i = 0; i < mxi; i++)
          if (xi[(size_t)i] != xi[(size_t)i])
          {
            has_nan = true;
            break;
          }
        if (has_nan)
        {
          return 30003;
        }
        scatter.resize((size_t)mxi);
        for (i = 0; i < mxi; i++)
          scatter[(size_t)i] = (size_t)i;
        std::sort(scatter.begin(), scatter.end(), [&](size_t a, size_t b) {
          return xi[a] < xi[b];
        });
        xi_work.resize((size_t)mxi);
        for (i = 0; i < mxi; i++)
          xi_work[(size_t)i] = xi[scatter[(size_t)i]];
      }
    }
    {
      std::vector<double> const& xin = (sig == 10 || sig == 20) && !xi_sorted
                                           ? xi_work
                                           : xi;

      if (sig == 10 || sig == 11)
        HtsExtInterpNearest(xg, yg, xin, yi);
      else
        HtsExtInterpLinear(xg, yg, xin, yi);
    }
    if (!scatter.empty())
    {
      std::vector<double> tmp = yi;

      for (i = 0; i < mxi; i++)
        yi[scatter[(size_t)i]] = tmp[(size_t)i];
    }
    {
      float* out = HtsExtNewFloatImage(proc_handle, 1, mxi, 1);

      if (out == NULL)
        return H_MSG_OK;
      for (i = 0; i < mxi; i++)
        out[i] = (float)yi[(size_t)i];
    }
  }

  return H_MSG_OK;}

} /* extern "C" */

/*****************************************************************************
 * extfit.cpp -- Halcon_SoftwarePackage port: two-step fitting operators
 *               cv_lm_create/fit, cv_linear_create/fit, cv_fit_clear.
 *
 * Algorithm ported 1:1 from the extension package cv_flow/src/fit.cpp
 * (muparser expressions compiled once at create, Eigen LevenbergMarquardt
 * with NumericalDiff for the non-linear fit, column-pivoting Householder QR
 * for the linear fit).  Only the OpenCV cv::Mat containers of the QR were
 * replaced by plain vectors; the arithmetic is identical.
 *
 * Handle: one FitModel handle type registered through the Hts handle layer;
 * the payload records which model kind the handle carries.
 *****************************************************************************/

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <Eigen/Dense>
#include <muParser.h>
#include <unsupported/Eigen/LevenbergMarquardt>

#include "Halcon.h"
#include "hlib/DBNew.h"
#include "handle.h"
#include "objparam.h"
#include "tuple_op.h"

namespace
{

enum FitModelKind
{
  FIT_MODEL_LM = 0,
  FIT_MODEL_LINEAR = 1
};

struct FitModelPayload
{
  FitModelKind kind;
  void*        ptr;
};

/* ---- muparser helpers ---------------------------------------------------- */

double fit_pow(double x, double y)
{
  return std::pow(x, y);
}

std::string LmStatusMessage(int status)
{
  switch (status)
  {
    case -2: return "not started";
    case -1: return "running";
    case  0: return "improper input parameters";
    case  1: return "converged: relative reduction of sum of squares <= ftol";
    case  2: return "converged: relative error between x and solution <= xtol";
    case  3: return "converged: conditions 1 and 2 both hold";
    case  4: return "converged: cosine of angle between fvec and jacobian columns <= gtol";
    case  5: return "max function evaluations reached (increase MaxIter)";
    case  6: return "ftol too small, no further reduction possible";
    case  7: return "xtol too small, no further improvement possible";
    case  8: return "gtol too small, no further improvement possible";
    case  9: return "user asked to stop";
    default: return "unknown status";
  }
}

/* ---- LmModel (expressions share one parameter set) ------------------------ */

class LmModel
{
public:
  std::vector<std::string> exprs;
  std::vector<std::string> paramNames;
  std::vector<std::string> xNames;
  mutable std::vector<double> paramSlots;
  mutable std::vector<double> xSlots;
  std::vector<mu::Parser*> parsers;

  ~LmModel()
  {
    for (mu::Parser* p : parsers)
      delete p;
  }

  int paramCount() const { return (int)paramNames.size(); }
  int varCount() const { return (int)xNames.size(); }
  int outputCount() const { return (int)exprs.size(); }

  void setParams(const double* p) const
  {
    for (size_t i = 0; i < paramSlots.size(); i++)
      paramSlots[i] = p[i];
  }
  void setX(const double* xv) const
  {
    for (size_t j = 0; j < xSlots.size(); j++)
      xSlots[j] = xv[j];
  }
  double eval(int k) const { return parsers[(size_t)k]->Eval(); }
};

struct LmFitResult
{
  std::vector<double> params;
  double              rss = 0.0;
  int                 iterations = 0;
  int                 status = -2;
  std::string         message;
};

/* LM functor: residual(h*K+k) = y - model_k(x_h); Eigen copies the functor
   around, so it holds only pointers into the shared model and data. */
class LmSharedFunctor : public Eigen::DenseFunctor<double>
{
public:
  LmSharedFunctor(const LmModel* model, const std::vector<double>* xFlat,
                  const std::vector<double>* yFlat)
      : Eigen::DenseFunctor<double>(model->paramCount(),
                                    (int)(yFlat->size())),
        m_model(model), m_x(xFlat), m_y(yFlat)
  {}

  int operator()(const InputType& params, ValueType& fvec) const
  {
    m_model->setParams(params.data());
    const int M = m_model->varCount();
    const int K = m_model->outputCount();
    const int nPts = (int)m_y->size() / K;

    for (int h = 0; h < nPts; h++)
    {
      m_model->setX(m_x->data() + (size_t)h * (size_t)M);
      for (int k = 0; k < K; k++)
        fvec(h * K + k) = (*m_y)[(size_t)(h * K + k)] - m_model->eval(k);
    }
    return 0;
  }

private:
  const LmModel*             m_model;
  const std::vector<double>* m_x;
  const std::vector<double>* m_y;
};

LmModel* lm_model_create(const std::vector<std::string>& expressions,
                         const std::vector<std::string>& paramNames,
                         const std::vector<std::string>& xNames,
                         int& errCode, std::string& errMsg)
{
  const size_t nExpr  = expressions.size();
  const size_t nParam = paramNames.size();
  const size_t nXName = xNames.size();

  errCode = 0;
  errMsg.clear();
  if (nExpr < 1)  { errCode = 1;  errMsg = "at least one model expression required"; return NULL; }
  if (nXName < 1) { errCode = 2;  errMsg = "at least one independent variable required"; return NULL; }
  if (nParam < 1) { errCode = 3;  errMsg = "at least one parameter required"; return NULL; }

  std::set<std::string> seen;
  for (size_t k = 0; k < nExpr; k++)
    if (expressions[k].empty()) { errCode = 4; errMsg = "expression is empty"; return NULL; }
  for (size_t j = 0; j < nXName; j++)
  {
    if (xNames[j].empty()) { errCode = 5; errMsg = "independent variable name is empty"; return NULL; }
    if (!seen.insert(xNames[j]).second) { errCode = 6; errMsg = "duplicate independent variable name: " + xNames[j]; return NULL; }
  }
  seen.clear();
  for (size_t i = 0; i < nParam; i++)
  {
    if (paramNames[i].empty()) { errCode = 7; errMsg = "parameter name is empty"; return NULL; }
    if (!seen.insert(paramNames[i]).second) { errCode = 8; errMsg = "duplicate parameter name: " + paramNames[i]; return NULL; }
  }
  for (size_t i = 0; i < nParam; i++)
    for (size_t j = 0; j < nXName; j++)
      if (paramNames[i] == xNames[j])
      {
        errCode = 9;
        errMsg = "parameter name conflicts with variable: " + paramNames[i];
        return NULL;
      }

  LmModel* m = new (std::nothrow) LmModel();
  if (m == NULL) { errCode = 10; errMsg = "out of memory"; return NULL; }

  m->exprs      = expressions;
  m->paramNames = paramNames;
  m->xNames     = xNames;
  m->paramSlots.assign(nParam, 0.0);
  m->xSlots.assign(nXName, 0.0);

  try
  {
    m->parsers.resize(nExpr, NULL);
    for (size_t k = 0; k < nExpr; k++)
    {
      mu::Parser* p = new mu::Parser();
      m->parsers[k] = p;
      p->DefineFun("pow", &fit_pow);
      p->SetExpr(m->exprs[k]);
      for (size_t j = 0; j < nXName; j++)
        p->DefineVar(m->xNames[j], &m->xSlots[j]);
      for (size_t i = 0; i < nParam; i++)
        p->DefineVar(m->paramNames[i], &m->paramSlots[i]);
      p->Eval(); /* pre-parse: syntax/unknown vars surface here (once) */
    }
  }
  catch (mu::ParserError& e)
  {
    errCode = 10;
    errMsg  = std::string("expression parse error: ") + e.GetMsg();
    delete m;
    return NULL;
  }
  catch (...)
  {
    errCode = 10;
    errMsg  = "unknown error while compiling expressions";
    delete m;
    return NULL;
  }
  return m;
}

int lm_model_fit(const LmModel& m, const std::vector<double>& xFlat,
                 const std::vector<double>& yFlat,
                 const std::vector<double>& initial, long maxIter, double eps,
                 LmFitResult& out)
{
  const size_t nParam = (size_t)m.paramCount();
  const size_t nXName = (size_t)m.varCount();
  const size_t nExpr  = (size_t)m.outputCount();

  if (initial.size() != nParam) return 1;
  if (xFlat.empty() || (xFlat.size() % nXName) != 0) return 2;
  const size_t nPoints = xFlat.size() / nXName;
  if (yFlat.size() != nPoints * nExpr) return 3;
  if (nPoints < nParam) return 4;
  if (maxIter <= 0) maxIter = 400 * ((long)nParam + 1);

  out.params = initial;

  try
  {
    LmSharedFunctor functor(&m, &xFlat, &yFlat);

    Eigen::NumericalDiff<LmSharedFunctor> numDiff(functor, eps > 0.0 ? eps : 0.0);
    Eigen::LevenbergMarquardt<Eigen::NumericalDiff<LmSharedFunctor> > lm(numDiff);
    lm.setMaxfev((Eigen::Index)maxIter);
    lm.setFtol(1e-12);
    lm.setXtol(1e-12);
    lm.setGtol(0.0);

    Eigen::VectorXd params((Eigen::Index)nParam);
    for (size_t i = 0; i < nParam; i++)
      params((Eigen::Index)i) = initial[i];

    out.status     = (int)lm.minimize(params);
    out.iterations = (int)lm.iterations();

    Eigen::VectorXd residual((Eigen::Index)(nPoints * nExpr));
    functor(params, residual);
    out.rss = residual.squaredNorm();

    out.message = LmStatusMessage(out.status);
    if (!std::isfinite(out.rss))
      out.message += " | warning: residual sum of squares is not finite";

    out.params.assign(params.data(), params.data() + params.size());
  }
  catch (mu::ParserError& e)
  {
    out.message = std::string("expression error: ") + e.GetMsg();
  }
  catch (const std::exception& e)
  {
    out.message = std::string("error: ") + e.what();
  }
  catch (...)
  {
    out.message = "error: unknown exception";
  }
  return 0;
}

/* ---- LinearModel ----------------------------------------------------------- */

class LinearModel
{
public:
  std::string              expr;
  std::vector<std::string> paramNames;
  std::vector<std::string> xNames;
  mutable std::vector<double> paramSlots;
  mutable std::vector<double> xSlots;
  mu::Parser*              parser = NULL;

  ~LinearModel() { delete parser; }

  int paramCount() const { return (int)paramNames.size(); }
  int varCount() const { return (int)xNames.size(); }

  double eval(const std::vector<double>& xv, const std::vector<double>& pv) const
  {
    for (size_t j = 0; j < xSlots.size(); j++)
      xSlots[j] = xv[j];
    for (size_t i = 0; i < paramSlots.size(); i++)
      paramSlots[i] = pv[i];
    return parser->Eval();
  }
};

LinearModel* linear_model_create(const std::string& expression,
                                 const std::vector<std::string>& paramNames,
                                 const std::vector<std::string>& xNames,
                                 int& errCode, std::string& errMsg)
{
  const size_t nParam = paramNames.size();
  const size_t nXName = xNames.size();

  errCode = 0;
  errMsg.clear();
  if (expression.empty()) { errCode = 1; errMsg = "expression is empty"; return NULL; }
  if (nParam < 1)         { errCode = 2; errMsg = "at least one parameter required"; return NULL; }
  if (nXName < 1 || nXName > 2)
                          { errCode = 3; errMsg = "independent variable count must be 1 or 2"; return NULL; }

  std::set<std::string> seen;
  for (size_t i = 0; i < nParam; i++)
  {
    if (paramNames[i].empty()) { errCode = 4; errMsg = "parameter name is empty"; return NULL; }
    if (!seen.insert(paramNames[i]).second) { errCode = 5; errMsg = "duplicate parameter name: " + paramNames[i]; return NULL; }
  }
  seen.clear();
  for (size_t j = 0; j < nXName; j++)
  {
    if (xNames[j].empty()) { errCode = 6; errMsg = "independent variable name is empty"; return NULL; }
    if (!seen.insert(xNames[j]).second) { errCode = 7; errMsg = "duplicate independent variable name: " + xNames[j]; return NULL; }
  }
  for (size_t i = 0; i < nParam; i++)
    for (size_t j = 0; j < nXName; j++)
      if (paramNames[i] == xNames[j])
      {
        errCode = 8;
        errMsg = "parameter name conflicts with variable: " + paramNames[i];
        return NULL;
      }

  LinearModel* m = new (std::nothrow) LinearModel();
  if (m == NULL) { errCode = 9; errMsg = "out of memory"; return NULL; }

  m->expr       = expression;
  m->paramNames = paramNames;
  m->xNames     = xNames;
  m->paramSlots.assign(nParam, 0.0);
  m->xSlots.assign(nXName, 0.0);

  try
  {
    mu::Parser* p = new mu::Parser();
    m->parser = p;
    p->DefineFun("pow", &fit_pow);
    for (size_t j = 0; j < nXName; j++)
      p->DefineVar(m->xNames[j], &m->xSlots[j]);
    for (size_t i = 0; i < nParam; i++)
      p->DefineVar(m->paramNames[i], &m->paramSlots[i]);
    p->SetExpr(m->expr);
    p->Eval();
  }
  catch (mu::ParserError& e)
  {
    errCode = 9;
    errMsg  = std::string("expression parse error: ") + e.GetMsg();
    delete m;
    return NULL;
  }
  catch (...)
  {
    errCode = 9;
    errMsg  = "unknown error while compiling expression";
    delete m;
    return NULL;
  }
  return m;
}

/* Column-pivoting Householder QR least squares on plain vectors, a 1:1 port
   of the extension qrColPivSolve (cv::Mat replaced by std::vector). Z is
   m x n row-major and is destroyed; F has m entries and is destroyed. */
static std::vector<double> qr_col_piv_solve(std::vector<double> Z,
                                            std::vector<double> F, int m, int n,
                                            int* outRank)
{
  std::vector<int>    perm(n);
  std::vector<double> colNorms(n);
  std::vector<double> diagR((size_t)(m < n ? m : n), 0.0);
  const int           kmax = m < n ? m : n;

  std::iota(perm.begin(), perm.end(), 0);
  auto zat = [&](int i, int j) -> double& { return Z[(size_t)i * (size_t)n + (size_t)j]; };

  for (int j = 0; j < n; j++)
  {
    double s = 0.0;
    for (int i = 0; i < m; i++)
      s += zat(i, j) * zat(i, j);
    colNorms[(size_t)j] = s;
  }

  for (int k = 0; k < kmax; k++)
  {
    int    piv = k;
    double best = colNorms[(size_t)k];

    for (int j = k + 1; j < n; j++)
      if (colNorms[(size_t)j] > best)
      {
        best = colNorms[(size_t)j];
        piv = j;
      }
    if (piv != k)
    {
      for (int i = 0; i < m; i++)
        std::swap(zat(i, k), zat(i, piv));
      std::swap(colNorms[(size_t)k], colNorms[(size_t)piv]);
      std::swap(perm[(size_t)k], perm[(size_t)piv]);
    }

    double normx = 0.0;
    for (int i = k; i < m; i++)
      normx += zat(i, k) * zat(i, k);
    normx = std::sqrt(normx);
    if (normx < 1e-300)
    {
      diagR[(size_t)k] = 0.0;
      continue;
    }

    double alpha = (zat(k, k) >= 0) ? -normx : normx;
    std::vector<double> v((size_t)(m - k));
    for (int i = k; i < m; i++)
      v[(size_t)(i - k)] = zat(i, k);
    v[0] -= alpha;
    double vnorm2 = 0.0;
    for (double vi : v)
      vnorm2 += vi * vi;
    if (vnorm2 < 1e-300)
    {
      diagR[(size_t)k] = zat(k, k);
      continue;
    }

    for (int j = k; j < n; j++)
    {
      double dot = 0.0;
      for (int i = k; i < m; i++)
        dot += v[(size_t)(i - k)] * zat(i, j);
      double factor = 2.0 * dot / vnorm2;
      for (int i = k; i < m; i++)
        zat(i, j) -= factor * v[(size_t)(i - k)];
    }
    {
      double dot = 0.0;
      for (int i = k; i < m; i++)
        dot += v[(size_t)(i - k)] * F[(size_t)i];
      double factor = 2.0 * dot / vnorm2;
      for (int i = k; i < m; i++)
        F[(size_t)i] -= factor * v[(size_t)(i - k)];
    }
    diagR[(size_t)k] = zat(k, k);

    for (int j = k + 1; j < n; j++)
    {
      double s = 0.0;
      for (int i = k + 1; i < m; i++)
        s += zat(i, j) * zat(i, j);
      colNorms[(size_t)j] = s;
    }
  }

  double maxDiag = 0.0;
  for (int i = 0; i < kmax; i++)
    maxDiag = (std::max)(maxDiag, std::fabs(diagR[(size_t)i]));
  const double tol =
      (double)(m > n ? m : n) * std::numeric_limits<double>::epsilon() * maxDiag;
  int rank = 0;
  for (int i = 0; i < kmax; i++)
  {
    if (std::fabs(diagR[(size_t)i]) > tol)
      rank = i + 1;
    else
      break;
  }
  if (outRank != NULL)
    *outRank = rank;

  std::vector<double> xPiv((size_t)n, 0.0);
  for (int i = rank - 1; i >= 0; i--)
  {
    double s = F[(size_t)i];
    for (int j = i + 1; j < rank; j++)
      s -= zat(i, j) * xPiv[(size_t)j];
    xPiv[(size_t)i] = s / zat(i, i);
  }

  std::vector<double> result((size_t)n, 0.0);
  for (int i = 0; i < n; i++)
    result[(size_t)perm[(size_t)i]] = xPiv[(size_t)i];
  return result;
}

struct LinearFitResult
{
  std::vector<double> coefficients;
  double              rss = 0.0;
  int                 rank = 0;
  bool                success = false;
  std::string         message;
};

LinearFitResult linear_model_fit(const LinearModel& m,
                                 const std::vector<std::vector<double>>& xData,
                                 const std::vector<double>& yData,
                                 double linearTolerance)
{
  LinearFitResult result;
  const size_t sampleCount = xData.size();
  const size_t paramCount  = (size_t)m.paramCount();
  const size_t xCount      = (size_t)m.varCount();

  if (sampleCount == 0)
  {
    result.message = "No samples provided.";
    return result;
  }
  if (yData.size() != sampleCount)
  {
    result.message = "XData and YData size mismatch.";
    return result;
  }
  for (size_t i = 0; i < sampleCount; i++)
    if (xData[i].size() != xCount)
    {
      result.message = "Invalid XData dimension.";
      return result;
    }

  std::vector<double> zeros(paramCount, 0.0);
  std::vector<double> Z(sampleCount * paramCount, 0.0);
  std::vector<double> F(sampleCount, 0.0);
  auto zat = [&](size_t i, size_t j) -> double& {
    return Z[i * paramCount + j];
  };

  try
  {
    for (size_t i = 0; i < sampleCount; i++)
    {
      const double f0 = m.eval(xData[i], zeros);
      if (!std::isfinite(f0))
      {
        result.message = "Model evaluation returned non-finite value.";
        return result;
      }
      F[i] = yData[i] - f0;
      for (size_t j = 0; j < paramCount; j++)
      {
        std::vector<double> oneHot(paramCount, 0.0);
        oneHot[j] = 1.0;
        const double fj = m.eval(xData[i], oneHot);
        if (!std::isfinite(fj))
        {
          result.message = "Model evaluation returned non-finite value.";
          return result;
        }
        zat(i, j) = fj - f0;
      }
    }
  }
  catch (const mu::Parser::exception_type& e)
  {
    result.message = std::string("Model evaluation error: ") + e.GetMsg();
    return result;
  }

  /* verify the model is linear in its parameters */
  try
  {
    for (size_t i = 0; i < sampleCount; i++)
    {
      const double f0 = m.eval(xData[i], zeros);

      for (size_t j = 0; j < paramCount; j++)
      {
        std::vector<double> two(paramCount, 0.0);
        two[j] = 2.0;
        const double f2 = m.eval(xData[i], two);
        const double basis = zat(i, j);
        const double expected = f0 + 2.0 * basis;
        const double error = std::fabs(f2 - expected);
        const double scale = (std::max)({1.0, std::fabs(f2), std::fabs(expected)});
        if (error > linearTolerance * scale)
        {
          std::ostringstream oss;
          oss << "Model is nonlinear in parameter '" << m.paramNames[(size_t)j]
              << "'.";
          result.message = oss.str();
          return result;
        }
      }
      for (size_t j = 0; j < paramCount; j++)
        for (size_t k = j + 1; k < paramCount; k++)
        {
          std::vector<double> both(paramCount, 0.0);
          both[j] = 1.0;
          both[k] = 1.0;
          const double fij = m.eval(xData[i], both);
          const double basisJ = zat(i, j);
          const double basisK = zat(i, k);
          const double expected = f0 + basisJ + basisK;
          const double error = std::fabs(fij - expected);
          const double scale =
              (std::max)({1.0, std::fabs(fij), std::fabs(expected)});
          if (error > linearTolerance * scale)
          {
            std::ostringstream oss;
            oss << "Model contains nonlinear parameter interaction between '"
                << m.paramNames[(size_t)j] << "' and '" << m.paramNames[(size_t)k]
                << "'.";
            result.message = oss.str();
            return result;
          }
        }
    }
  }
  catch (const mu::Parser::exception_type& e)
  {
    result.message = std::string("Linearity check error: ") + e.GetMsg();
    return result;
  }

  int rank = 0;
  std::vector<double> solution = qr_col_piv_solve(
      Z, F, (int)sampleCount, (int)paramCount, &rank);
  result.rank = rank;
  result.coefficients.assign(paramCount, 0.0);
  for (size_t j = 0; j < paramCount; j++)
    result.coefficients[j] = solution[j];

  /* RSS = ||Z * coeff - F||^2 with the ORIGINAL Z/F (copies went into QR) */
  {
    double rss = 0.0;
    for (size_t i = 0; i < sampleCount; i++)
    {
      double s = -F[i];
      for (size_t j = 0; j < paramCount; j++)
        s += zat(i, j) * solution[j];
      rss += s * s;
    }
    result.rss = rss;
  }
  if (!std::isfinite(result.rss))
  {
    result.message = "RSS is not finite.";
    return result;
  }

  if (rank < (int)paramCount)
  {
    result.success = true;
    std::ostringstream oss;
    oss << "Fit succeeded, but matrix is rank deficient. Rank = " << rank
        << "/" << paramCount << ".";
    result.message = oss.str();
    return result;
  }

  result.success = true;
  result.message = "Fit succeeded.";
  return result;
}

/* ---- handle plumbing ------------------------------------------------------- */

Herror fit_model_handle_destroy(Hproc_handle ph, void* data)
{
  (void)ph;
  FitModelPayload* payload = (FitModelPayload*)data;
  if (payload != NULL)
  {
    if (payload->ptr != NULL)
    {
      if (payload->kind == FIT_MODEL_LM)
        delete (LmModel*)payload->ptr;
      else
        delete (LinearModel*)payload->ptr;
      payload->ptr = NULL;
    }
    delete payload;
  }
  return H_MSG_OK;
}

} /* anonymous namespace */

extern "C"
{

const HHandleInfo g_fitmodel_type = HANDLE_INFO_INITIALIZER(
    (INT4_8)0xFFFFFFFEBEEB00F1ULL, "fit_model", NULL, NULL, "FIT_MODEL",
    fit_model_handle_destroy, NULL, NULL);

static FitModelPayload* HtsInFitModel(Hproc_handle ph, int par, FitModelKind want)
{
  FitModelPayload* payload = NULL;

  if (HPGetPElemH(ph, par + 1, &g_fitmodel_type, 1, (void**)&payload, NULL,
                  false) != H_MSG_OK)
    return NULL;
  if (payload == NULL || payload->ptr == NULL || payload->kind != want)
    return NULL;
  return payload;
}

static bool HtsExtReadStrings(Hproc_handle ph, int par, std::vector<std::string>* out)
{
  HProcParam* slot = HtsInCtrl(ph, par);
  INT4_8      i;

  if (slot == NULL || slot->num < 1)
    return false;
  for (i = 0; i < slot->num; i++)
  {
    if (!HtsElemIsString(slot, i))
      return false;
    char const* s = HtsElemString(slot, i);
    out->push_back(s != NULL ? s : "");
  }
  return true;
}

static bool HtsExtReadDoubles(Hproc_handle ph, int par, std::vector<double>* out)
{
  HProcParam* slot = HtsInCtrl(ph, par);
  INT4_8      i;

  if (slot == NULL)
    return false;
  for (i = 0; i < slot->num; i++)
  {
    if (HtsElemIsString(slot, i))
      return false;
    if (slot->type == HPROC_PARAM_TYPE_LONG)
      out->push_back((double)HtsElemLong(slot, i));
    else
      out->push_back(HtsElemDouble(slot, i));
  }
  return true;
}

static void HtsExtOutMessage(Hproc_handle ph, int par, std::string const& msg)
{
  char const* s = msg.c_str();

  HtsOutStrings(ph, par, &s, 1);
}

/* ---- cv_lm_create (opid 2312) --------------------------------------------- */
extern "C" Herror Hcv_lm_create(Hproc_handle ph) {
  std::vector<std::string> exprs;
  std::vector<std::string> params;
  std::vector<std::string> xnames;
  int                      errCode = 0;
  std::string              errMsg;

  if (!HtsExtReadStrings(ph, 0, &exprs) || !HtsExtReadStrings(ph, 1, &params) ||
      !HtsExtReadStrings(ph, 2, &xnames))
  {
    return 1201;
  }
  {
    LmModel* model = lm_model_create(exprs, params, xnames, errCode, errMsg);
    if (model == NULL)
    {
      return 30000 + errCode;
    }
    {
      FitModelPayload* payload = new (std::nothrow) FitModelPayload();
      void**           handle_data = NULL;

      if (payload == NULL)
      {
        delete model;
        return H_MSG_FAIL;
      }
      payload->kind = FIT_MODEL_LM;
      payload->ptr  = model;
      if (HXAllocOutputHandle(ph, 1, &handle_data, &g_fitmodel_type) != H_MSG_OK)
      {
        delete payload;
        delete model;
        return H_MSG_OK;
      }
      *handle_data = payload;
    }
  }

  return H_MSG_OK;}

/* ---- cv_lm_fit (opid 2313) ------------------------------------------------ */
extern "C" Herror Hcv_lm_fit(Hproc_handle ph) {
  FitModelPayload* payload = HtsInFitModel(ph, 0, FIT_MODEL_LM);
  std::vector<double> X, Y, Z, init, xFlat, yFlat;
  long              maxIter;
  double            eps;

  if (payload == NULL)
  {
    return 30001;
  }
  if (!HtsExtReadDoubles(ph, 1, &X) || !HtsExtReadDoubles(ph, 2, &Y) ||
      !HtsExtReadDoubles(ph, 3, &Z) || !HtsExtReadDoubles(ph, 4, &init))
  {
    return 1201;
  }
  {
    double v;
    HProcParam* slot5 = HtsInCtrl(ph, 5);
    HProcParam* slot6 = HtsInCtrl(ph, 6);

    if (slot5 == NULL || slot5->num != 1 || !HtsElemIsString(slot5, 0) &&
        slot5->type != HPROC_PARAM_TYPE_LONG && slot5->type != HPROC_PARAM_TYPE_DOUBLE)
    {
      return 1201;
    }
    maxIter = (slot5->type == HPROC_PARAM_TYPE_LONG) ? (long)HtsElemLong(slot5, 0)
                                                     : (long)HtsElemDouble(slot5, 0);
    (void)v;
    if (slot6 == NULL || slot6->num != 1)
    {
      return 1201;
    }
    eps = (slot6->type == HPROC_PARAM_TYPE_LONG) ? (double)HtsElemLong(slot6, 0)
                                                 : HtsElemDouble(slot6, 0);
  }
  {
    LmModel const& model = *(LmModel*)payload->ptr;
    const int      M = model.varCount();
    const int      K = model.outputCount();
    int            shapeErr = 0;

    if (K == 1)
    {
      if (M == 1)
      {
        if (Z.empty() && !Y.empty())
        {
          xFlat = X;
          yFlat = Y;
        }
        else
          shapeErr = 21;
      }
      else if (M == 2)
      {
        if (X.size() == Y.size() && Z.size() == X.size() && !Z.empty())
        {
          xFlat.reserve(X.size() * 2);
          for (size_t i = 0; i < X.size(); i++)
          {
            xFlat.push_back(X[i]);
            xFlat.push_back(Y[i]);
          }
          yFlat = Z;
        }
        else
          shapeErr = 21;
      }
      else
        shapeErr = 22;
    }
    else
    {
      if (Z.empty())
      {
        xFlat = X;
        yFlat = Y;
      }
      else
        shapeErr = 21;
    }
    if (shapeErr != 0)
    {
      return 30000 + shapeErr;
    }
    {
      LmFitResult res;
      const int   rc = lm_model_fit(model, xFlat, yFlat, init, maxIter, eps, res);

      if (rc != 0)
      {
        return 30000 + rc;
      }
      if (!res.params.empty())
        HtsOutDoubles(ph, 0, res.params.data(), (INT4_8)res.params.size());
      else
        HtsOutDoubles(ph, 0, NULL, 0);
      HtsOutDoubles(ph, 1, &res.rss, 1);
      {
        INT4_8 iters = (INT4_8)res.iterations;
        INT4_8 status = (INT4_8)res.status;

        HtsOutLongs(ph, 2, &iters, 1);
        HtsOutLongs(ph, 3, &status, 1);
      }
      HtsExtOutMessage(ph, 4, res.message);
    }
  }

  return H_MSG_OK;}

/* ---- cv_linear_create (opid 2314) ----------------------------------------- */
extern "C" Herror Hcv_linear_create(Hproc_handle ph) {
  HProcParam*        slot = HtsInCtrl(ph, 0);
  std::string        expr;
  std::vector<std::string> params;
  std::vector<std::string> xnames;
  int                errCode = 0;
  std::string        errMsg;

  if (slot == NULL || slot->num != 1 || !HtsElemIsString(slot, 0))
  {
    return 1201;
  }
  expr = HtsElemString(slot, 0);
  if (!HtsExtReadStrings(ph, 1, &params) || !HtsExtReadStrings(ph, 2, &xnames))
  {
    return 1201;
  }
  {
    LinearModel* model = linear_model_create(expr, params, xnames, errCode, errMsg);
    if (model == NULL)
    {
      return 30000 + errCode;
    }
    {
      FitModelPayload* payload = new (std::nothrow) FitModelPayload();
      void**           handle_data = NULL;

      if (payload == NULL)
      {
        delete model;
        return H_MSG_FAIL;
      }
      payload->kind = FIT_MODEL_LINEAR;
      payload->ptr  = model;
      if (HXAllocOutputHandle(ph, 1, &handle_data, &g_fitmodel_type) != H_MSG_OK)
      {
        delete payload;
        delete model;
        return H_MSG_OK;
      }
      *handle_data = payload;
    }
  }

  return H_MSG_OK;}

/* ---- cv_linear_fit (opid 2315) -------------------------------------------- */
extern "C" Herror Hcv_linear_fit(Hproc_handle ph) {
  FitModelPayload*    payload = HtsInFitModel(ph, 0, FIT_MODEL_LINEAR);
  std::vector<double> X, Y, Z;
  double              tol;
  std::vector<std::vector<double>> rows;
  std::vector<double> y;
  int                 shapeErr = 0;

  if (payload == NULL)
  {
    return 30001;
  }
  if (!HtsExtReadDoubles(ph, 1, &X) || !HtsExtReadDoubles(ph, 2, &Y) ||
      !HtsExtReadDoubles(ph, 3, &Z))
  {
    return 1201;
  }
  {
    HProcParam* slot = HtsInCtrl(ph, 4);

    if (slot == NULL || slot->num != 1)
    {
      return 1201;
    }
    tol = (slot->type == HPROC_PARAM_TYPE_LONG) ? (double)HtsElemLong(slot, 0)
                                                : HtsElemDouble(slot, 0);
  }
  {
    LinearModel const& model = *(LinearModel*)payload->ptr;

    if (model.varCount() == 1)
    {
      if (!Z.empty())
        shapeErr = 21;
      else if (X.size() != Y.size() || X.empty())
        shapeErr = 22;
      else
      {
        rows.resize(X.size());
        for (size_t i = 0; i < X.size(); i++)
          rows[i] = {X[i]};
        y = Y;
      }
    }
    else
    {
      if (!(X.size() == Y.size() && Y.size() == Z.size()) || X.empty())
        shapeErr = 22;
      else
      {
        rows.resize(X.size());
        for (size_t i = 0; i < X.size(); i++)
          rows[i] = {X[i], Y[i]};
        y = Z;
      }
    }
    if (shapeErr != 0)
    {
      return 30000 + shapeErr;
    }
    {
      LinearFitResult res = linear_model_fit(model, rows, y, tol);

      if (!res.coefficients.empty())
        HtsOutDoubles(ph, 0, res.coefficients.data(),
                      (INT4_8)res.coefficients.size());
      else
        HtsOutDoubles(ph, 0, NULL, 0);
      HtsOutDoubles(ph, 1, &res.rss, 1);
      {
        INT4_8 rank = (INT4_8)res.rank;
        INT4_8 success = res.success ? 1 : 0;

        HtsOutLongs(ph, 2, &rank, 1);
        HtsOutLongs(ph, 3, &success, 1);
      }
      HtsExtOutMessage(ph, 4, res.message);
    }
  }

  return H_MSG_OK;}

/* ---- cv_fit_clear (opid 2316) ---------------------------------------------- */
extern "C" Herror Hcv_fit_clear(Hproc_handle ph) {
  FitModelPayload* payload = NULL;

  if (HPGetPElemH(ph, 1 + 1, &g_fitmodel_type, 1, (void**)&payload, NULL,
                  false) == H_MSG_OK && payload != NULL && payload->ptr != NULL)
  {
    if (payload->kind == FIT_MODEL_LM)
      delete (LmModel*)payload->ptr;
    else
      delete (LinearModel*)payload->ptr;
    payload->ptr = NULL; /* the handle shell is released by the handle layer */
  }

  return H_MSG_OK;}

/* ---- arma_makima_interp1 -----------------------------------------------------
 * Modified Akima (makima) 一维三次 Hermite 插值，逐值移植 OrionGridContrast/
 * Makima.h 的 MakimaInterpolant：段斜率两端二次外推各 2 个虚拟点（仅 1 段时
 * 平坦延伸），修正 Akima 权重求节点导数，查询点夹取在 [X[0],X[N-1]] 内求值。
 * X/Y/XI: real 单通道向量图，X 严格递增且 N>=2；输出 imageYI 为 1xM real 图。
 * 错误码：30001 非 real；30002 长度不一致或 N<2；30003 X 非严格递增。
 */
namespace
{
  class MakimaInterpolant
  {
  public:
    MakimaInterpolant(const std::vector<double>& x,
                      const std::vector<double>& y)
        : x_(x), y_(y)
    {
      const int n = static_cast<int>(x.size());
      if (n < 2) { d_.assign(n, 0.0); return; }

      std::vector<double> delta(n - 1);
      for (int i = 0; i < n - 1; i++)
        delta[i] = (y[i + 1] - y[i]) / (x[i + 1] - x[i]);
      std::vector<double> ext(n - 1 + 4);
      for (int i = 0; i < n - 1; i++)
        ext[i + 2] = delta[i];
      if (n - 1 >= 2)
      {
        ext[1] = 2 * ext[2] - ext[3];
        ext[0] = 2 * ext[1] - ext[2];
        ext[n + 1] = 2 * ext[n] - ext[n - 1];
        ext[n + 2] = 2 * ext[n + 1] - ext[n];
      }
      else
      {
        ext[1] = ext[0] = ext[2];
        ext[n + 1] = ext[n + 2] = ext[2];
      }
      auto D = [&](int k) { return ext[k + 2]; };

      d_.assign(n, 0.0);
      for (int i = 0; i < n; i++)
      {
        double dm1 = D(i - 1), d0 = D(i);
        double w1 = std::fabs(D(i + 1) - d0) + std::fabs(D(i + 1) + d0) / 2.0;
        double w2 = std::fabs(dm1 - D(i - 2)) + std::fabs(dm1 + D(i - 2)) / 2.0;
        if (w1 + w2 > 0.0)
          d_[i] = (w1 * dm1 + w2 * d0) / (w1 + w2);
        else
          d_[i] = (dm1 + d0) / 2.0;
      }
    }

    double eval(double xq) const
    {
      const int n = static_cast<int>(x_.size());
      if (n == 1) return y_[0];
      int seg = findSegment(xq);
      double h = x_[seg + 1] - x_[seg];
      double t = (xq - x_[seg]) / h;
      double t2 = t * t, t3 = t2 * t;
      double h00 = 2 * t3 - 3 * t2 + 1;
      double h10 = t3 - 2 * t2 + t;
      double h01 = -2 * t3 + 3 * t2;
      double h11 = t3 - t2;
      return y_[seg] * h00 + h * d_[seg] * h10 + y_[seg + 1] * h01 +
             h * d_[seg + 1] * h11;
    }

  private:
    std::vector<double> x_, y_, d_;

    int findSegment(double xq) const
    {
      const int n = static_cast<int>(x_.size());
      if (xq <= x_[0]) return 0;
      if (xq >= x_[n - 1]) return n - 2;
      int lo = 0, hi = n - 1;
      while (hi - lo > 1)
      {
        int mid = (lo + hi) / 2;
        if (x_[mid] <= xq) lo = mid; else hi = mid;
      }
      return lo;
    }
  };
}

extern "C" Herror HCarma_makima_interp1(Hproc_handle proc_handle)
try
{
  Himage* imageX  = HProcInObjImage(proc_handle, 1);
  Himage* imageY  = HProcInObjImage(proc_handle, 2);
  Himage* imageXI = HProcInObjImage(proc_handle, 3);

  if (imageX == NULL || imageY == NULL || imageXI == NULL)
    return 30001;
  if (imageX->kind != FLOAT_IMAGE || imageY->kind != FLOAT_IMAGE ||
      imageXI->kind != FLOAT_IMAGE)
    return 30001;

  const int N = (int)imageX->width * (int)imageX->height;
  const int M = (int)imageXI->width * (int)imageXI->height;
  if ((int)imageY->width * (int)imageY->height != N || N < 2)
    return 30002;

  std::vector<double> x(N), y(N);
  for (int i = 0; i < N; ++i)
  {
    x[i] = imageX->pixel.f[i];
    y[i] = imageY->pixel.f[i];
    if (i > 0 && !(x[i] > x[i - 1]))
      return 30003;
  }

  MakimaInterpolant interp(x, y);
  float* out = HtsExtNewFloatImage(proc_handle, 1, M, 1);
  if (out == NULL)
    return H_MSG_OK;
  for (int i = 0; i < M; ++i)
    out[i] = (float)interp.eval((double)imageXI->pixel.f[i]);

  return H_MSG_OK;
}
catch (const std::exception &e)
{
  HSetErrText(const_cast<char *>(e.what()));
  return 30051;
}
catch (...)
{
  HSetErrText(const_cast<char *>("HCarma_makima_interp1: unknown C++ exception"));
  return 30052;
}

} /* extern "C" */
