/*****************************************************************************
 * tpro.c -- T_ interface binding: operator introspection (halconc.dll)
 *****************************************************************************
 *
 *   T_get_operator_name @0x180068fc0
 *     err = HcPreCall(1110, &proc);                       // 0x456 == get_operator_name
 *     err = HcStoreICTEnc(proc, 0, &Pattern);             // pattern as a 1-tuple
 *     if (err == H_MSG_OK)
 *     {
 *       ctx->[0x668 + 0*8] = OperatorNames;               // bind caller tuple
 *       clear that tuple, ctx->[0xac8] |= 1;              // mark output slot 0
 *       err = CCallHProc(proc);                           // 0x180069067
 *     }
 *     err = HcStoreOCTEnc(proc, 0, OperatorNames, err);   // 0x180001740
 *     HcPostCall(proc, err);
 *
 * The `const Htuple Pattern` parameter is a 48 byte Hctuple passed by value,
 * which MSVC hands over as a pointer -- exactly the Hctuple* the shipped code
 * forwards to HcStoreICTEnc, so the header signature and the ABI agree.
 *
 * HalconLite binds the pattern with HcStoreICT (already implemented) instead of
 * HcStoreICTEnc; the encoded variant only differs in character set conversion,
 * which the encoding layer will provide later.
 *
 *****************************************************************************/

#include "HalconC.h"

#include "cproc_params.h"

Herror T_get_operator_name(const Htuple Pattern, Htuple* OperatorNames)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(1110, &proc);
  if (err != H_MSG_OK)
    return err;

  err = HcStoreICT(proc, 0, &Pattern);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;

    if (OperatorNames != NULL)
    {
      *HProcOutCtrlPtrs(ctx) = OperatorNames;
      OperatorNames->val.type = UNDEF_PAR;
      OperatorNames->num      = 0;
      OperatorNames->capacity = 0;
      OperatorNames->flags    = 0;
      OperatorNames->elem.cpar = &OperatorNames->val;
    }
    else
    {
      Hctuple* slot = HProcOutParamSlot(ctx, 0);
      *HProcOutCtrlPtrs(ctx) = slot;
      slot->val.type = UNDEF_PAR;
      slot->num      = 0;
      slot->capacity = 0;
      slot->flags    = 0;
      slot->elem.cpar = &slot->val;
    }
    *HProcInitOcBits(ctx) |= 1u;

    err = CCallHProc(proc);
  }

  err = CLIStoreOCTEnc(proc, 0, OperatorNames, err, true);
  HcPostCall(proc, err);
  return err;
}

/* Shared tail of the T_ introspection wrappers: bind one output tuple to a
   context slot, clear it, mark the slot initialized. */
static void HtsBindOutput(HProcContext* ctx, int par, Hctuple* tup)
{
  Hctuple* slot;

  if (tup != NULL)
  {
    slot = tup;
  }
  else
  {
    slot = HProcOutParamSlot(ctx, par);
  }
  HProcOutCtrlPtrs(ctx)[par] = slot;
  slot->val.type = UNDEF_PAR;
  slot->num      = 0;
  slot->capacity = 0;
  slot->flags    = 0;
  slot->elem.cpar = &slot->val;
  *HProcInitOcBits(ctx) |= 1u << par;
}

/* T_get_param_types @0x1800690c0
 *
 *   err = HcPreCall(1111, &proc);                    // 0x457 == get_param_types
 *   err = HcStoreICT(proc, 0, &OperatorName);
 *   if (err == H_MSG_OK) { bind output 0 (InpCtrlParType), bind output 1
 *                          (OutpCtrlParType), err = CCallHProc(proc); }
 *   err = HcStoreOCTEnc(proc, 0, InpCtrlParType,  err);
 *   err = HcStoreOCTEnc(proc, 1, OutpCtrlParType, err);
 *   HcPostCall(proc, err);
 */
Herror T_get_param_types(const Htuple OperatorName, Htuple* InpCtrlParType,
                         Htuple* OutpCtrlParType)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(1111, &proc);
  if (err != H_MSG_OK)
    return err;

  err = HcStoreICT(proc, 0, &OperatorName);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HtsBindOutput(ctx, 0, InpCtrlParType);
    HtsBindOutput(ctx, 1, OutpCtrlParType);
    err = CCallHProc(proc);
  }

  err = CLIStoreOCTEnc(proc, 0, InpCtrlParType, err, true);
  err = CLIStoreOCTEnc(proc, 1, OutpCtrlParType, err, true);
  HcPostCall(proc, err);
  return err;
}

/* T_get_param_num @0x180069200
 *
 *   HcPreCall(1112, &proc);                       // 0x458 == get_param_num
 *   HcStoreICT(proc, 0, &OperatorName);
 *   if (ok) { bind outputs 0..5; CCallHProc(proc); }
 *   err = HcStoreOCTEnc(proc, 0, CName,        err);   // string
 *   err = HcStoreOCT   (proc, 1, InpObjPar,    err);   // 0x180001700
 *   err = HcStoreOCT   (proc, 2, OutpObjPar,   err);
 *   err = HcStoreOCT   (proc, 3, InpCtrlPar,   err);
 *   err = HcStoreOCT   (proc, 4, OutpCtrlPar,  err);
 *   err = HcStoreOCTEnc(proc, 5, Type,         err);   // string
 *   HcPostCall(proc, err);
 */
Herror T_get_param_num(const Htuple OperatorName, Htuple* CName,
                       Htuple* InpObjPar, Htuple* OutpObjPar,
                       Htuple* InpCtrlPar, Htuple* OutpCtrlPar, Htuple* Type)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(1112, &proc);
  if (err != H_MSG_OK)
    return err;

  err = HcStoreICT(proc, 0, &OperatorName);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HtsBindOutput(ctx, 0, CName);
    HtsBindOutput(ctx, 1, InpObjPar);
    HtsBindOutput(ctx, 2, OutpObjPar);
    HtsBindOutput(ctx, 3, InpCtrlPar);
    HtsBindOutput(ctx, 4, OutpCtrlPar);
    HtsBindOutput(ctx, 5, Type);
    err = CCallHProc(proc);
  }

  err = CLIStoreOCTEnc(proc, 0, CName, err, true);
  err = CLIStoreOCT(proc, 1, InpObjPar, err);
  err = CLIStoreOCT(proc, 2, OutpObjPar, err);
  err = CLIStoreOCT(proc, 3, InpCtrlPar, err);
  err = CLIStoreOCT(proc, 4, OutpCtrlPar, err);
  err = CLIStoreOCTEnc(proc, 5, Type, err, true);
  HcPostCall(proc, err);
  return err;
}
