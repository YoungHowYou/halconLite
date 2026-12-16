/*****************************************************************************
 * tuple_arith.c -- element wise arithmetic of the tuple domain
 *****************************************************************************
 *
 * Rules taken from baseline/tuple_ops.txt (the shipped runtime's answers):
 *
 *   length matching   element wise, e.g. add((1,-2,3),(1,-2,3)) = (2,-4,6)
 *   length 1 vs n     the single element is broadcast
 *                     add((1,-2,3),(7)) = (8,5,10)
 *   empty operand     the result is an empty tuple
 *   result type       a single long operand pair keeps the long type,
 *                     everything else becomes double
 *                     add((7),(7)) = i:14 but add((1,-2,3),(7)) = d:8.0|5.0|10.0
 *   string element    contributes 0 to arithmetic operations
 *
 *****************************************************************************/

#include <math.h>
#include <stdlib.h>

#include "Halcon.h"

#include "tuple_op.h"
#include "opdispatch.h"
#include "tuple_opid.h"

static double HtsDegToRad(double d) { return d * (3.14159265358979323846 / 180.0); }
static double HtsRadToDeg(double r) { return r * (180.0 / 3.14159265358979323846); }
static double HtsExp10(double v) { return pow(10.0, v); }
/* Half away from zero, matching the shipped tuple_round. */
static double HtsRoundHalfAway(double v)
{
  return (v < 0.0) ? -floor(-v + 0.5) : floor(v + 0.5);
}

/* True when every element is a long (MIXED containers included). */
static bool HtsAllLong(HProcParam const* t)
{
  INT4_8 i;

  if (t->type == 1)
    return true;
  if (t->type != 8)
    return false;
  for (i = 0; i < t->num; i++)
    if (((Hcpar const*)t->elem.p)[i].type != 1)
      return false;
  return true;
}

/* Result mode of a binary operation, from baseline/tuple_ops.txt:
   0  plain arithmetic: integral operands give an integral result
   1  tuple_div: integral operands divide with truncation
   2  tuple_mod: integral operands use %
   3  always double (fmod, pow, ldexp, hypot, atan2) */
typedef double (*HtsBinaryFn)(double, double);
typedef double (*HtsUnaryFn)(double);

/* Output shape of a binary element wise operation. */
typedef struct
{
  INT4_8 n;      /* element count of the result, 0 -> empty tuple */
  bool   a_br;   /* broadcast the first operand  */
  bool   b_br;   /* broadcast the second operand */
  bool   scalar; /* single element result with long type */
} HtsBinShape;

static bool HtsBinPrepare(HProcParam const* a, HProcParam const* b,
                          HtsBinShape* sh)
{
  if (a == NULL || b == NULL)
    return false;
  if (a->num == 0 || b->num == 0)
  {
    sh->n = 0;
    return true;
  }
  if (a->num == b->num)
  {
    sh->n = a->num;
    sh->a_br = false;
    sh->b_br = false;
  }
  else if (a->num == 1)
  {
    sh->n = b->num;
    sh->a_br = true;
    sh->b_br = false;
  }
  else if (b->num == 1)
  {
    sh->n = a->num;
    sh->a_br = false;
    sh->b_br = true;
  }
  else
  {
    return false; /* mismatched lengths: the shipped runtime rejects these */
  }
  sh->scalar = (sh->n == 1);
  return true;
}

/* True when element i carries an integer payload (LONG tuple or a LONG entry in
   a MIXED block). */
static bool HtsElemIsIntegral(HProcParam const* t, INT4_8 i)
{
  if (t == NULL)
    return false;
  if (t->type == HPROC_PARAM_TYPE_LONG)
    return true;
  if (t->type == 8)
  {
    Hcpar const* e = ((Hcpar const*)t->elem.p) + i;

    return e->type == 1;
  }
  return false;
}

/* Render one element the way the shipped tuple_add stringifies it: integral
   values print without a fractional part (measured: tuple_add([1,-2],['ab','c'])
   -> ["1ab", "-2c"]). */
static void HtsElemText(HProcParam const* t, INT4_8 i, char* buf, size_t size)
{
  if (HtsElemIsString(t, i))
  {
    char const* s = HtsElemString(t, i);

    snprintf(buf, size, "%s", s != NULL ? s : "");
    return;
  }
  if (HtsElemIsIntegral(t, i))
    snprintf(buf, size, "%lld", (long long)HtsElemLong(t, i));
  else
    snprintf(buf, size, "%g", HtsElemDouble(t, i));
}

/* The string branches of the binary tuple operators. str_mode:
 *   0 -- strings are rejected (1201), the numeric path handles the rest
 *   1 -- tuple_add: concatenate the rendered elements
 *   2 -- tuple_min2 / tuple_max2: compare by strcmp and return the winner
 * Returns true when it published a result. */
static bool HtsBinaryStrings(Hproc_handle proc_handle, HtsBinShape const* sh,
                             HProcParam const* a, HProcParam const* b,
                             int str_mode, bool take_min)
{
  HtsOutElem* elems;
  INT4_8      i;
  bool        any = false;

  for (i = 0; i < sh->n; i++)
  {
    INT4_8 ia = sh->a_br ? 0 : i;
    INT4_8 ib = sh->b_br ? 0 : i;

    if (HtsElemIsString(a, ia) || HtsElemIsString(b, ib))
    {
      any = true;
      break;
    }
  }
  if (!any)
    return false;
  if (str_mode == 0)
  {
    HProcFail(proc_handle, 1201);
    return true;
  }
  elems = (HtsOutElem*)calloc((size_t)sh->n, sizeof(HtsOutElem));
  if (elems == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return true;
  }
  for (i = 0; i < sh->n; i++)
  {
    INT4_8 ia = sh->a_br ? 0 : i;
    INT4_8 ib = sh->b_br ? 0 : i;

    if (str_mode == 1)
    {
      char       ta[512];
      char       tb[512];
      char*      joined;
      size_t     la;

      HtsElemText(a, ia, ta, sizeof ta);
      HtsElemText(b, ib, tb, sizeof tb);
      la = strlen(ta);
      joined = (char*)malloc(la + strlen(tb) + 1);
      if (joined == NULL)
      {
        free(elems);
        HProcFail(proc_handle, H_MSG_FAIL);
        return true;
      }
      memcpy(joined, ta, la);
      memcpy(joined + la, tb, strlen(tb) + 1);
      elems[i].kind = 2;
      elems[i].s    = joined;
    }
    else
    {
      char const* sa = HtsElemIsString(a, ia) ? HtsElemString(a, ia) : NULL;
      char const* sb = HtsElemIsString(b, ib) ? HtsElemString(b, ib) : NULL;
      int         c;

      if (sa != NULL && sb != NULL)
        c = strcmp(sa, sb);
      else
        c = (sa != NULL ? 1 : -1);
      if (take_min ? (c <= 0) : (c >= 0))
      {
        elems[i].kind = 2;
        elems[i].s    = sa != NULL ? sa : sb;
      }
      else
      {
        elems[i].kind = 2;
        elems[i].s    = sb != NULL ? sb : sa;
      }
    }
  }
  HtsOutMixedTuple(proc_handle, 0, elems, sh->n);
  for (i = 0; i < sh->n; i++)
    if (str_mode == 1)
      free((void*)elems[i].s);
  free(elems);
  return true;
}

static void HtsBinaryMode(Hproc_handle proc_handle, HtsBinaryFn fn, int mode,
                          int str_mode, bool take_min)
{
  HProcParam*  a = HtsInCtrl(proc_handle, 0);
  HProcParam*  b = HtsInCtrl(proc_handle, 1);
  HtsBinShape sh;
  INT4_8       i;

  if (!HtsBinPrepare(a, b, &sh))
    return;
  if (sh.n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  if (str_mode >= 0 && HtsBinaryStrings(proc_handle, &sh, a, b, str_mode,
                                        take_min))
    return;
  if (str_mode == 0 && (HtsElemIsString(a, 0) || HtsElemIsString(b, 0)))
    return;
  /* A zero divisor is an error, not a zero result: measured with the shipped
     runtime, `1 / 0`, `1.0 / 0.0` and `1 % 0` all answer 1302. */
  if (mode == 1 || mode == 2)
  {
    for (i = 0; i < sh.n; i++)
    {
      INT4_8 ib = sh.b_br ? 0 : i;

      if (HtsElemDouble(b, ib) == 0.0)
      {
        HProcFail(proc_handle, 1302);
        return;
      }
    }
  }
  if (sh.scalar)
  {
    double va = HtsElemDouble(a, 0);
    double vb = HtsElemDouble(b, 0);
    bool   integral = HtsAllLong(a) && HtsAllLong(b);

    if (integral && mode != 3)
    {
      INT4_8 ia = HtsElemLong(a, 0);
      INT4_8 ib = HtsElemLong(b, 0);
      INT4_8 iv;

      if (mode == 1)
        iv = (ib != 0) ? ia / ib : 0;
      else if (mode == 2)
        iv = (ib != 0) ? ia % ib : 0;
      else
        iv = (INT4_8)fn((double)ia, (double)ib);
      HtsOutLongs(proc_handle, 0, &iv, 1);
      return;
    }
    {
      double r = fn(va, vb);
      HtsOutDoubles(proc_handle, 0, &r, 1);
    }
    return;
  }
  {
    double* out = (double*)malloc((size_t)sh.n * sizeof(double));
    if (out == NULL)
      return;
    bool integral = HtsAllLong(a) && HtsAllLong(b) && mode != 3;

    for (i = 0; i < sh.n; i++)
    {
      INT4_8 ia = sh.a_br ? 0 : i;
      INT4_8 ib = sh.b_br ? 0 : i;
      if (integral && mode == 1)
      {
        INT4_8 d = HtsElemLong(b, ib);
        out[i] = (d != 0) ? (double)(HtsElemLong(a, ia) / d) : 0.0;
      }
      else if (integral && mode == 2)
      {
        INT4_8 d = HtsElemLong(b, ib);
        out[i] = (d != 0) ? (double)(HtsElemLong(a, ia) % d) : 0.0;
      }
      else
        out[i] = fn(HtsElemDouble(a, ia), HtsElemDouble(b, ib));
    }
    HtsOutDoubles(proc_handle, 0, out, sh.n);
    free(out);
  }
}

static void HtsUnary(Hproc_handle proc_handle, HtsUnaryFn fn)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      n;
  INT4_8      i;

  if (in == NULL)
    return;
  n = in->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  {
    double* out = (double*)malloc((size_t)n * sizeof(double));
    if (out == NULL)
      return;
    for (i = 0; i < n; i++)
    {
      /* the numeric functions reject a string operand: `sqrt ('1.5')` reports
         #1201 while `max ('1.5')` keeps the string, measured on bin/hrun.exe */
      if (HtsElemIsString(in, i))
      {
        free(out);
        HProcFail(proc_handle, 1201);
        return;
      }
      out[i] = fn(HtsElemDouble(in, i));
    }
    HtsOutDoubles(proc_handle, 0, out, n);
    free(out);
  }
}

/* ---- the individual bodies ---------------------------------------------- */

static double FnAdd(double a, double b) { return a + b; }
static double FnSub(double a, double b) { return a - b; }
static double FnMult(double a, double b) { return a * b; }
static double FnDiv(double a, double b) { return a / b; }
static double FnMod(double a, double b)
{
  return (b == 0.0) ? 0.0 : fmod(a, b);
}
static double FnFmod(double a, double b)
{
  return (b == 0.0) ? 0.0 : fmod(a, b);
}
static double FnPow(double a, double b) { return pow(a, b); }
static double FnMin2(double a, double b) { return a < b ? a : b; }
static double FnMax2(double a, double b) { return a > b ? a : b; }
static double FnAtan2(double a, double b) { return atan2(a, b); }
static double FnHypot(double a, double b) { return hypot(a, b); }
static double FnLdexp(double a, double b) { return ldexp(a, (int)b); }


static void HtsBinary(Hproc_handle proc_handle, HtsBinaryFn fn, int mode)
{
  HtsBinaryMode(proc_handle, fn, mode, -1, false);
}

void HtsOpTupleAdd(Hproc_handle p) { HtsBinaryMode(p, FnAdd, 0, 1, false); }
void HtsOpTupleSub(Hproc_handle p) { HtsBinaryMode(p, FnSub, 0, 0, false); }
void HtsOpTupleMult(Hproc_handle p) { HtsBinaryMode(p, FnMult, 0, 0, false); }
void HtsOpTupleDiv(Hproc_handle p) { HtsBinaryMode(p, FnDiv, 1, 0, false); }
void HtsOpTupleMod(Hproc_handle p) { HtsBinaryMode(p, FnMod, 2, 0, false); }
void HtsOpTupleFmod(Hproc_handle p) { HtsBinary(p, FnFmod, 3); }
void HtsOpTuplePow(Hproc_handle p) { HtsBinary(p, FnPow, 3); }
void HtsOpTupleMin2(Hproc_handle p) { HtsBinaryMode(p, FnMin2, 0, 2, true); }
void HtsOpTupleMax2(Hproc_handle p) { HtsBinaryMode(p, FnMax2, 0, 2, false); }
void HtsOpTupleAtan2(Hproc_handle p) { HtsBinary(p, FnAtan2, 3); }
void HtsOpTupleHypot(Hproc_handle p) { HtsBinary(p, FnHypot, 3); }
void HtsOpTupleLdexp(Hproc_handle p) { HtsBinary(p, FnLdexp, 3); }

void HtsOpTupleFabs(Hproc_handle p) { HtsUnary(p, fabs); }
void HtsOpTupleCeil(Hproc_handle p) { HtsUnary(p, ceil); }
void HtsOpTupleFloor(Hproc_handle p) { HtsUnary(p, floor); }
void HtsOpTupleSqrt(Hproc_handle p) { HtsUnary(p, sqrt); }
void HtsOpTupleCbrt(Hproc_handle p) { HtsUnary(p, cbrt); }
void HtsOpTupleExp(Hproc_handle p) { HtsUnary(p, exp); }
void HtsOpTupleLog(Hproc_handle p) { HtsUnary(p, log); }
void HtsOpTupleLog2(Hproc_handle p) { HtsUnary(p, log2); }
void HtsOpTupleLog10(Hproc_handle p) { HtsUnary(p, log10); }
void HtsOpTupleSin(Hproc_handle p) { HtsUnary(p, sin); }
void HtsOpTupleCos(Hproc_handle p) { HtsUnary(p, cos); }
void HtsOpTupleTan(Hproc_handle p) { HtsUnary(p, tan); }
void HtsOpTupleAsin(Hproc_handle p) { HtsUnary(p, asin); }
void HtsOpTupleAcos(Hproc_handle p) { HtsUnary(p, acos); }
void HtsOpTupleAtan(Hproc_handle p) { HtsUnary(p, atan); }
void HtsOpTupleSinh(Hproc_handle p) { HtsUnary(p, sinh); }
void HtsOpTupleCosh(Hproc_handle p) { HtsUnary(p, cosh); }
void HtsOpTupleTanh(Hproc_handle p) { HtsUnary(p, tanh); }
void HtsOpTupleAsinh(Hproc_handle p) { HtsUnary(p, asinh); }
void HtsOpTupleAcosh(Hproc_handle p) { HtsUnary(p, acosh); }
void HtsOpTupleAtanh(Hproc_handle p) { HtsUnary(p, atanh); }
void HtsOpTupleErf(Hproc_handle p) { HtsUnary(p, erf); }
void HtsOpTupleErfc(Hproc_handle p) { HtsUnary(p, erfc); }
void HtsOpTupleLgamma(Hproc_handle p) { HtsUnary(p, lgamma); }
void HtsOpTupleTgamma(Hproc_handle p) { HtsUnary(p, tgamma); }
void HtsOpTupleRad(Hproc_handle p) { HtsUnary(p, HtsDegToRad); }
void HtsOpTupleDeg(Hproc_handle p) { HtsUnary(p, HtsRadToDeg); }
void HtsOpTupleExp2(Hproc_handle p) { HtsUnary(p, exp2); }
void HtsOpTupleExp10(Hproc_handle p) { HtsUnary(p, HtsExp10); }

/* tuple_neg(Tuple : : : Neg) -- a single long element stays long, anything else
   becomes a double (baseline: neg((1,-2,3)) = d:-1.0|2.0|-3.0). */
static double FnNeg(double v) { return -v; }

void HtsOpTupleNeg(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      i;

  if (in == NULL)
    return;
  if (in->num == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  if (in->num == 1 && HtsAllLong(in))
  {
    INT4_8 v = -HtsElemLong(in, 0);
    HtsOutLongs(proc_handle, 0, &v, 1);
    return;
  }
  {
    double* out = (double*)malloc((size_t)in->num * sizeof(double));
    if (out == NULL)
      return;
    for (i = 0; i < in->num; i++)
      out[i] = -HtsElemDouble(in, i);
    HtsOutDoubles(proc_handle, 0, out, in->num);
    free(out);
  }
}

/* tuple_sgn(Tuple : : : Sgn) -- always answers longs (baseline). */
void HtsOpTupleSgn(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      n;
  INT4_8      i;
  INT4_8*     out;

  if (in == NULL)
    return;
  n = in->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  out = (INT4_8*)malloc((size_t)n * sizeof(INT4_8));
  if (out == NULL)
    return;
  for (i = 0; i < n; i++)
  {
    double v = HtsElemDouble(in, i);
    out[i] = (v > 0.0) - (v < 0.0);
  }
  HtsOutLongs(proc_handle, 0, out, n);
  free(out);
}

/* tuple_int / tuple_round produce long results. */
static Herror HtsToLongs(Hproc_handle ph, double (*conv)(double))
{
  INT4_8 n = 0;
  INT4_8 i;
  INT4_8* out = NULL;
  double const* values = NULL;
  Herror err;

  HCkP(HPGetPElemD(ph, 1, CONV_CAST, &values, &n));
  if (n == 0)
  {
    HtsOutLongs(ph, 0, NULL, 0);
    return H_MSG_OK;
  }
  err = HAlloc(ph, (size_t)n * sizeof(INT4_8), &out);
  if (err != H_MSG_OK)
    return err;
  for (i = 0; i < n; i++)
    out[i] = (INT4_8)conv(values[i]);
  err = HtsOutLongs(ph, 0, out, n);
  HFree(ph, out);
  return err;
}

static double FnTrunc(double v) { return trunc(v); }

void HtsOpTupleInt(Hproc_handle ph) { HProcFail(ph, HtsToLongs(ph, FnTrunc)); }
void HtsOpTupleRound(Hproc_handle ph) { HProcFail(ph, HtsToLongs(ph, HtsRoundHalfAway)); }