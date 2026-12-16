/*****************************************************************************
 * tuplearith.c -- T_ wrappers for the tuple expression operators (halconc.dll)
 *****************************************************************************
 *
 * Shipped HDevEngine evaluates every HDevelop expression (comparisons,
 * arithmetic, string and type operations on control tuples) through these
 * T_tuple_* entries, not through script dispatch.  They were generated
 * placeholders returning H_MSG_FAIL, so a shipped hrun/hdevenginecpp hosting
 * this halconc.dll stopped at the first `if` comparison with error 1301.
 *
 * Every operator below follows the same shape as T_tuple_concat
 * (source/interfaces/C/windowpro.c): HcPreCall(opid), HcStoreICT per input,
 * HtaBindOut per output, CCallHProc, HcStoreOCTEnc per output, HcPostCall.
 * Opids and arities come from baseline/operator_cnames.txt, signatures from
 * the generated stub table.  This file was produced by a one-off generator;
 * do not extend by hand -- implement new operators in their domain module.
 *****************************************************************************/

#include "HalconC.h"

#include "cproc_params.h"

static void HtaBindOut(Hproc_handle proc, int par, Htuple* out)
{
  HProcContext* ctx = ((HProcInstance*)proc)->ctx;
  Hctuple*      slot = (Hctuple*)(void*)out;

  HProcOutCtrlPtrs(ctx)[par] = slot;
  slot->val.type = UNDEF_PAR;
  slot->num = 0;
  slot->capacity = 0;
  slot->flags = 0;
  slot->elem.cpar = &slot->val;
  *HProcInitOcBits(ctx) |= 1u << par;
}

Herror T_tuple_abs(const Htuple T, Htuple *Abs)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(211, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Abs);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Abs, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_acos(const Htuple T, Htuple *ACos)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(204, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, ACos);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, ACos, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_acosh(const Htuple T, Htuple *Acosh)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2186, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Acosh);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Acosh, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_and(const Htuple T1, const Htuple T2, Htuple *And)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(171, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, And);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, And, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_asin(const Htuple T, Htuple *ASin)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(205, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, ASin);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, ASin, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_asinh(const Htuple T, Htuple *Asinh)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2187, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Asinh);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Asinh, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_atan(const Htuple T, Htuple *ATan)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(203, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, ATan);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, ATan, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_atan2(const Htuple Y, const Htuple X, Htuple *ATan)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(202, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Y);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &X);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, ATan);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, ATan, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_atanh(const Htuple T, Htuple *Atanh)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2188, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Atanh);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Atanh, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_band(const Htuple T1, const Htuple T2, Htuple *BAnd)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(175, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, BAnd);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, BAnd, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_bnot(const Htuple T, Htuple *BNot)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(172, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, BNot);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, BNot, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_bor(const Htuple T1, const Htuple T2, Htuple *BOr)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(174, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, BOr);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, BOr, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_bxor(const Htuple T1, const Htuple T2, Htuple *BXor)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(173, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, BXor);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, BXor, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_cbrt(const Htuple T, Htuple *Cbrt)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2189, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Cbrt);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Cbrt, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_ceil(const Htuple T, Htuple *Ceil)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(191, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Ceil);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Ceil, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_chr(const Htuple T, Htuple *Chr)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(180, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Chr);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Chr, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_chrt(const Htuple T, Htuple *Chrt)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(178, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Chrt);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Chrt, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_cos(const Htuple T, Htuple *Cos)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(207, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Cos);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Cos, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_cosh(const Htuple T, Htuple *Cosh)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(198, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Cosh);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Cosh, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_cumul(const Htuple Tuple, Htuple *Cumul)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(121, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Cumul);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Cumul, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_deg(const Htuple Rad, Htuple *Deg)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(201, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Rad);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Deg);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Deg, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_deviation(const Htuple Tuple, Htuple *Deviation)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(126, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Deviation);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Deviation, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_difference(const Htuple Set1, const Htuple Set2, Htuple *Difference)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(98, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Set1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Set2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Difference);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Difference, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_environment(const Htuple Names, Htuple *Values)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(146, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Names);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Values);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Values, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_equal(const Htuple T1, const Htuple T2, Htuple *Equal)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(167, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Equal);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Equal, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_equal_elem(const Htuple T1, const Htuple T2, Htuple *Equal)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(161, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Equal);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Equal, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_erf(const Htuple T, Htuple *Erf)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2190, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Erf);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Erf, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_erfc(const Htuple T, Htuple *Erfc)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2191, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Erfc);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Erfc, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_exp(const Htuple T, Htuple *Exp)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(196, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Exp);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Exp, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_exp10(const Htuple T, Htuple *Exp)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2192, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Exp);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Exp, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_exp2(const Htuple T, Htuple *Exp)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2193, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Exp);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Exp, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_fabs(const Htuple T, Htuple *Abs)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(209, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Abs);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Abs, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_find(const Htuple Tuple, const Htuple ToFind, Htuple *Indices)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(130, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &ToFind);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Indices);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Indices, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_find_first(const Htuple Tuple, const Htuple ToFind, Htuple *Index)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(129, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &ToFind);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Index);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Index, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_find_last(const Htuple Tuple, const Htuple ToFind, Htuple *Index)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(128, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &ToFind);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Index);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Index, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_first_n(const Htuple Tuple, const Htuple Index, Htuple *Selected)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(137, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Index);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Selected);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Selected, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_floor(const Htuple T, Htuple *Floor)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(192, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Floor);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Floor, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_fmod(const Htuple T1, const Htuple T2, Htuple *Fmod)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(189, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Fmod);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Fmod, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_gen_const(const Htuple Length, const Htuple Const, Htuple *Newtuple)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(145, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Length);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Const);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Newtuple);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Newtuple, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_gen_sequence(const Htuple Start, const Htuple End, const Htuple Step, Htuple *Sequence)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(144, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Start);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &End);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Step);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Sequence);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Sequence, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_greater(const Htuple T1, const Htuple T2, Htuple *Greater)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(165, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Greater);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Greater, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_greater_elem(const Htuple T1, const Htuple T2, Htuple *Greater)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(159, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Greater);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Greater, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_greater_equal(const Htuple T1, const Htuple T2, Htuple *Greatereq)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(164, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Greatereq);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Greatereq, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_greater_equal_elem(const Htuple T1, const Htuple T2, Htuple *Greatereq)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(158, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Greatereq);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Greatereq, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_histo_range(const Htuple Tuple, const Htuple Min, const Htuple Max, const Htuple NumBins, Htuple *Histo, Htuple *BinSize)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(109, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Min);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Max);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 3, &NumBins);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Histo);
    HtaBindOut(proc, 1, BinSize);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Histo, err);
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 1, BinSize, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_hypot(const Htuple T1, const Htuple T2, Htuple *Hypot)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2194, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Hypot);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Hypot, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_intersection(const Htuple Set1, const Htuple Set2, Htuple *Intersection)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(97, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Set1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Set2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Intersection);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Intersection, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_inverse(const Htuple Tuple, Htuple *Inverted)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(133, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Inverted);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Inverted, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_is_handle(const Htuple T, Htuple *IsHandle)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2133, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, IsHandle);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, IsHandle, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_is_handle_elem(const Htuple T, Htuple *IsHandle)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2134, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, IsHandle);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, IsHandle, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_is_int(const Htuple T, Htuple *IsInt)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(107, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, IsInt);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, IsInt, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_is_int_elem(const Htuple T, Htuple *IsInt)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(102, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, IsInt);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, IsInt, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_is_mixed(const Htuple T, Htuple *IsMixed)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(104, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, IsMixed);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, IsMixed, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_is_nan_elem(const Htuple T, Htuple *IsNaN)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2286, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, IsNaN);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, IsNaN, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_is_number(const Htuple T, Htuple *IsNumber)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(183, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, IsNumber);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, IsNumber, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_is_real(const Htuple T, Htuple *IsReal)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(106, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, IsReal);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, IsReal, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_is_real_elem(const Htuple T, Htuple *IsReal)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(101, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, IsReal);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, IsReal, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_is_serializable(const Htuple Tuple, Htuple *IsSerializable)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2135, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, IsSerializable);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, IsSerializable, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_is_serializable_elem(const Htuple Tuple, Htuple *IsSerializableElem)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2136, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, IsSerializableElem);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, IsSerializableElem, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_is_string(const Htuple T, Htuple *IsString)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(105, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, IsString);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, IsString, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_is_string_elem(const Htuple T, Htuple *IsString)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(100, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, IsString);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, IsString, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_join(const Htuple Strings, const Htuple Separators, Htuple *JoinedStrings)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2272, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Strings);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Separators);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, JoinedStrings);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, JoinedStrings, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_last_n(const Htuple Tuple, const Htuple Index, Htuple *Selected)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(136, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Index);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Selected);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Selected, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_ldexp(const Htuple T1, const Htuple T2, Htuple *Ldexp)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(188, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Ldexp);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Ldexp, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_length(const Htuple Tuple, Htuple *Length)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(115, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Length);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Length, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_less(const Htuple T1, const Htuple T2, Htuple *Less)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(163, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Less);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Less, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_less_elem(const Htuple T1, const Htuple T2, Htuple *Less)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(157, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Less);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Less, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_less_equal(const Htuple T1, const Htuple T2, Htuple *Lesseq)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(162, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Lesseq);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Lesseq, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_less_equal_elem(const Htuple T1, const Htuple T2, Htuple *Lesseq)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(156, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Lesseq);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Lesseq, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_lgamma(const Htuple T, Htuple *LogGamma)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2195, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, LogGamma);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, LogGamma, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_log10(const Htuple T, Htuple *Log)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(194, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Log);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Log, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_log2(const Htuple T, Htuple *Log)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2196, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Log);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Log, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_lsh(const Htuple T, const Htuple Shift, Htuple *Lsh)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(177, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Shift);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Lsh);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Lsh, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_max2(const Htuple T1, const Htuple T2, Htuple *Max2)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(117, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Max2);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Max2, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_mean(const Htuple Tuple, Htuple *Mean)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(125, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Mean);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Mean, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_median(const Htuple Tuple, Htuple *Median)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(123, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Median);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Median, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_min2(const Htuple T1, const Htuple T2, Htuple *Min2)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(118, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Min2);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Min2, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_mod(const Htuple T1, const Htuple T2, Htuple *Mod)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(190, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Mod);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Mod, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_neg(const Htuple T, Htuple *Neg)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(212, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Neg);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Neg, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_not(const Htuple T, Htuple *Not)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(168, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Not);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Not, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_not_equal(const Htuple T1, const Htuple T2, Htuple *Nequal)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(166, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Nequal);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Nequal, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_not_equal_elem(const Htuple T1, const Htuple T2, Htuple *Nequal)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(160, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Nequal);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Nequal, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_number(const Htuple T, Htuple *Number)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(184, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Number);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Number, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_or(const Htuple T1, const Htuple T2, Htuple *Or)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(170, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Or);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Or, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_ord(const Htuple T, Htuple *Ord)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(181, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Ord);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Ord, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_ords(const Htuple T, Htuple *Ords)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(179, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Ords);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Ords, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_rand(const Htuple Length, Htuple *Rand)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(114, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Length);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Rand);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Rand, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_real(const Htuple T, Htuple *Real)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(187, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Real);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Real, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_regexp_match(const Htuple Data, const Htuple Expression, Htuple *Matches)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(113, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Data);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Expression);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Matches);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Matches, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_regexp_replace(const Htuple Data, const Htuple Expression, const Htuple Replace, Htuple *Result)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(112, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Data);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Expression);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Replace);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Result);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Result, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_regexp_select(const Htuple Data, const Htuple Expression, Htuple *Selection)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(110, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Data);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Expression);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Selection);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Selection, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_remove(const Htuple Tuple, const Htuple Index, Htuple *Reduced)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(140, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Index);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Reduced);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Reduced, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_repeat(const Htuple Tuple, const Htuple Num, Htuple *Result)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2301, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Num);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Result);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Result, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_repeat_elem(const Htuple Tuple, const Htuple Num, Htuple *Result)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2302, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Num);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Result);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Result, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_replace(const Htuple Tuple, const Htuple Index, const Htuple ReplaceTuple, Htuple *Replaced)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(139, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Index);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &ReplaceTuple);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Replaced);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Replaced, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_round(const Htuple T, Htuple *Round)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(185, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Round);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Round, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_rsh(const Htuple T, const Htuple Shift, Htuple *Rsh)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(176, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Shift);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Rsh);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Rsh, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_select_mask(const Htuple Tuple, const Htuple Mask, Htuple *Selected)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(141, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Mask);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Selected);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Selected, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_select_range(const Htuple Tuple, const Htuple Leftindex, const Htuple Rightindex, Htuple *Selected)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(135, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Leftindex);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Rightindex);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Selected);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Selected, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_select_rank(const Htuple Tuple, const Htuple RankIndex, Htuple *Selected)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(122, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &RankIndex);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Selected);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Selected, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_sem_type_elem(const Htuple T, Htuple *SemTypes)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2139, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, SemTypes);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, SemTypes, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_sgn(const Htuple T, Htuple *Sgn)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(116, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Sgn);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Sgn, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_sin(const Htuple T, Htuple *Sin)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(208, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Sin);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Sin, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_sinh(const Htuple T, Htuple *Sinh)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(199, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Sinh);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Sinh, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_sort_index(const Htuple Tuple, Htuple *Indices)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(131, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Indices);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Indices, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_split(const Htuple String, const Htuple Separator, Htuple *Substrings)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(147, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &String);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Separator);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Substrings);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Substrings, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_str_bit_select(const Htuple Tuple, const Htuple Index, Htuple *Selected)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(143, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Index);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Selected);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Selected, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_str_distance(const Htuple String1, const Htuple String2, const Htuple Mode, Htuple *Distance)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2310, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &String1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &String2);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Mode);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Distance);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Distance, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_str_first_n(const Htuple String, const Htuple Position, Htuple *Substring)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(150, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &String);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Position);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Substring);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Substring, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_str_last_n(const Htuple String, const Htuple Position, Htuple *Substring)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(149, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &String);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Position);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Substring);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Substring, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_str_replace(const Htuple String, const Htuple Before, const Htuple After, Htuple *Replaced)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2303, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &String);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Before);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &After);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Replaced);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Replaced, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_strchr(const Htuple String, const Htuple ToFind, Htuple *Position)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(152, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &String);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &ToFind);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Position);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Position, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_string(const Htuple T, const Htuple Format, Htuple *String)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(182, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Format);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, String);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, String, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_strlen(const Htuple T1, Htuple *Length)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(155, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Length);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Length, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_strrchr(const Htuple String, const Htuple ToFind, Htuple *Position)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(151, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &String);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &ToFind);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Position);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Position, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_strrstr(const Htuple String, const Htuple ToFind, Htuple *Position)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(153, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &String);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &ToFind);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Position);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Position, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_strstr(const Htuple String, const Htuple ToFind, Htuple *Position)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(154, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &String);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &ToFind);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Position);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Position, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_substr(const Htuple String, const Htuple Position1, const Htuple Position2, Htuple *Substring)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(148, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &String);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Position1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Position2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Substring);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Substring, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_sum(const Htuple Tuple, Htuple *Sum)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(124, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Sum);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Sum, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_symmdiff(const Htuple Set1, const Htuple Set2, Htuple *SymmDiff)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(99, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Set1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Set2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, SymmDiff);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, SymmDiff, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_tan(const Htuple T, Htuple *Tan)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(206, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Tan);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Tan, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_tanh(const Htuple T, Htuple *Tanh)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(197, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Tanh);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Tanh, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_tgamma(const Htuple T, Htuple *Gamma)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2197, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Gamma);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Gamma, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_type_elem(const Htuple T, Htuple *Types)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(103, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Types);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Types, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_union(const Htuple Set1, const Htuple Set2, Htuple *Union)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(96, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Set1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Set2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Union);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Union, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_uniq(const Htuple Tuple, Htuple *Uniq)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(127, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Uniq);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Uniq, err);
  return HcPostCall(proc, err);
}
Herror T_tuple_xor(const Htuple T1, const Htuple T2, Htuple *Xor)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(169, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtaBindOut(proc, 0, Xor);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Xor, err);
  return HcPostCall(proc, err);
}
