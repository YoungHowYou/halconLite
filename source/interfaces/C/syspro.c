/*****************************************************************************
 * syspro.c -- T_ interface binding: system operators (halconc.dll)
 *****************************************************************************
 *
 *   T_count_seconds(Htuple* Seconds)          opid 323, 0 in, 1 out (real)
 *   T_get_system(Query, Htuple* Information)  opid 320, 1 in, 1 out
 *   T_set_system(SystemParameter, Value)      opid 317, 2 in, 0 out
 *   T_get_error_text(ErrorCode, Htuple* Msg)  opid 322, 1 in, 1 out (string)
 *   T_get_current_hthread_id(Htuple* Id)      opid 2146, 0 in, 1 out (long)
 *
 * All five follow the same shape as T_get_param_types (source/interfaces/C/
 * tpro.c): HcPreCall -> HcStoreICT for every input -> bind the output tuples ->
 * CCallHProc -> CLIStoreOCTEnc per output -> HcPostCall.
 *
 *****************************************************************************/

#include <stdio.h>
#include <stdlib.h>

#include "HalconC.h"

#include "cproc_params.h"
static void HtsRcTuple(char const* what, Htuple* t);
static void HtsRcLog(char const* what, Herror err);


extern void HtsAdoptBlock(Htuple* out);

/* Shared tail of the T_ wrappers: bind one output tuple to a context slot,
   clear it and mark the slot initialized. */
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

static Herror HtsCallNoOut(int opid, Hproc_handle* proc)
{
  return HcPreCall(opid, proc);
}

Herror T_count_seconds(Htuple* Seconds)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HtsCallNoOut(323, &proc);
  if (err != H_MSG_OK)
    return err;

  ctx = ((HProcInstance*)proc)->ctx;
  HtsBindOutput(ctx, 0, Seconds);
  err = CCallHProc(proc);

  HtsAdoptBlock(Seconds);
  err = CLIStoreOCTEnc(proc, 0, Seconds, err, true);
  HcPostCall(proc, err);
  return err;
}

Herror T_get_system(const Htuple Query, Htuple* Information)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(320, &proc);
  if (err != H_MSG_OK)
    return err;

  err = HcStoreICT(proc, 0, &Query);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HtsBindOutput(ctx, 0, Information);
    err = CCallHProc(proc);
  }

  HtsAdoptBlock(Information);
  HtsRcTuple("gs", Information);
  err = CLIStoreOCTEnc(proc, 0, Information, err, true);
  HcPostCall(proc, err);
  return err;
}

Herror T_set_system(const Htuple SystemParameter, const Htuple Value)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(317, &proc);
  if (err != H_MSG_OK)
    return err;

  err = HcStoreICT(proc, 0, &SystemParameter);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Value);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);

  HcPostCall(proc, err);
  return err;
}

Herror T_get_error_text(const Htuple ErrorCode, Htuple* ErrorMessage)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(322, &proc);
  if (err != H_MSG_OK)
    return err;

  err = HcStoreICT(proc, 0, &ErrorCode);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HtsBindOutput(ctx, 0, ErrorMessage);
    err = CCallHProc(proc);
  }

  HtsAdoptBlock(ErrorMessage);
  err = CLIStoreOCTEnc(proc, 0, ErrorMessage, err, true);
  HcPostCall(proc, err);
  return err;
}

Herror T_get_current_hthread_id(Htuple* HThreadID)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(2146, &proc);
  if (err != H_MSG_OK)
    return err;

  ctx = ((HProcInstance*)proc)->ctx;
  HtsBindOutput(ctx, 0, HThreadID);
  err = CCallHProc(proc);

  HtsAdoptBlock(HThreadID);
  err = CLIStoreOCTEnc(proc, 0, HThreadID, err, true);
  HcPostCall(proc, err);
  return err;
}

/* wait_seconds / count_seconds plain + tuple flavours.  The shipped
   hdevenginecpp calls count_seconds() while starting HDevEngine; the generated
   stubs answered H_MSG_FAIL and startup stopped with the 21011 error.  opid
   315 = wait_seconds (1 real input), 323 = count_seconds (1 real output). */
Herror T_wait_seconds(const Htuple Seconds)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(315, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &Seconds);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  HcPostCall(proc, err);
  return err;
}

Herror wait_seconds(double Seconds)
{
  Htuple t = HCTUPLE_INITIALIZER;
  Herror err;

  F_create_tuple_d(&t, Seconds);
  err = T_wait_seconds(t);
  F_destroy_tuple(&t);
  return err;
}

Herror count_seconds(double *Seconds)
{
  Htuple out = HCTUPLE_INITIALIZER;
  Herror err;

  if (Seconds == NULL)
    return H_MSG_FAIL;
  err = T_count_seconds(&out);
  if (err == H_MSG_OK)
  {
    Hcpar* par = (out.capacity == 0) ? &out.val : &out.elem.cpar[0];

    *Seconds = (out.num > 0) ? par->par.d : 0.0;
  }
  F_destroy_tuple(&out);
  return err;
}

Herror T_get_keywords(const Htuple OperatorName, Htuple* Keywords)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(1117, &proc);
  if (err != H_MSG_OK)
    return err;

  err = HcStoreICT(proc, 0, &OperatorName);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HtsBindOutput(ctx, 0, Keywords);
    err = CCallHProc(proc);
  }

  HtsAdoptBlock(Keywords);
  err = CLIStoreOCTEnc(proc, 0, Keywords, err, true);
  HcPostCall(proc, err);
  return err;
}
/* ---- the string flavour of set_system -----------------------------------
 *
 * HALCON's C interface has two flavours: the tuple form (T_set_system) and the
 * plain string form.  hrun needs the string form, because turning
 * use_window_thread off for -W is `set_system ("use_window_thread", "false")` --
 * the same thing the shipped hrun achieves through HSystem::SetSystem.
 *
 * It was left as a generated { return H_MSG_FAIL; } placeholder, which is why a
 * host calling set_system got #5 (Operator failed) while the identical script
 * line worked: a script goes through the operator dispatch and never reaches
 * this layer.
 *
 * get_system is NOT implemented here on purpose.  The shipped signature is
 * `Herror get_system (const char *Query, Hlong *Information)` -- it answers an
 * integer, not a string -- and what it does for a string-valued parameter such
 * as use_window_thread has not been measured, so the generated placeholder
 * stays.  Reading such a parameter is only possible through the tuple form
 * (T_get_system) or from a script. */
Herror set_system(const char *SystemParameter, const char *Value)
{
  Htuple key = HCTUPLE_INITIALIZER;
  Htuple val = HCTUPLE_INITIALIZER;
  Herror err;

  if (SystemParameter == NULL || Value == NULL)
    return H_MSG_FAIL;
  F_create_tuple_s(&key, SystemParameter);
  F_create_tuple_s(&val, Value);
  err = T_set_system(key, val);
  F_destroy_tuple(&key);
  F_destroy_tuple(&val);
  return err;
}

/* T_get_system_info -- halconc @0x1800b4200.  Op wrapper around 2154 with one
   input tuple and one output tuple.  Ghidra reads the shipped body as

       HcPreCall(0x86a, &proc);
       HcStoreICTEnc();          <- the Query is stored in slot 0
       bind output in slot 0;
       CCallHProc(proc);
       HcStoreOCTEnc(); HcPostCall();

   and its two parameters are (Query, Information) -- which is also how HProto.h
   already declared it.  An earlier version of this file bound no input at all,
   so HDevelop's get_system_info('help_dir') reached the operator with an empty
   query: the operator then took its no-input branch, the Query tuple HDevelop
   had passed in was overwritten with the answer, and `Information` was never
   filled.  HDevelop therefore built an empty help language list and stopped with
   "Help Files Missing". */
static void HtsRcTuple(char const* what, Htuple* t)
{
  char const* path = getenv("HTS_RC_LOG");
  FILE*       f;

  if (path == NULL || path[0] == '\0' || t == NULL)
    return;
  f = fopen(path, "a");
  if (f == NULL)
    return;
  fprintf(f, "%s tuple num=%lld type=%d\n", what, (long long)t->num, (int)t->val.type);
  fclose(f);
}

static void HtsRcLog(char const* what, Herror err)
{
  char const* path = getenv("HTS_RC_LOG");
  FILE*       f;

  if (path == NULL || path[0] == '\0')
    return;
  f = fopen(path, "a");
  if (f == NULL)
    return;
  fprintf(f, "%s err=%d\n", what, (int)err);
  fclose(f);
}

Herror T_get_system_info(const Htuple Query, Htuple* SystemInfo)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  if (SystemInfo == NULL)
    return H_MSG_FAIL;

  err = HcPreCall(2154, &proc);
  if (err != H_MSG_OK)
    return err;

  err = HcStoreICT(proc, 0, &Query);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HtsBindOutput(ctx, 0, SystemInfo);
    err = CCallHProc(proc);
  }

  HtsAdoptBlock(SystemInfo);
  HtsRcTuple("gsi", SystemInfo);
  err = CLIStoreOCTEnc(proc, 0, SystemInfo, err, true);
  HtsRcLog("T_get_system_info", err);
  HcPostCall(proc, err);
  return err;
}

/* T_reset_obj_db -- halconc @0x18002c780.  Op wrapper around 319 with three
   input tuples (Ghidra: HcPreCall(0x13f) then HcStoreICT for slots 0/1/2 before
   CCallHProc) and no output.  hdevelop calls it once while starting up, right
   after the get_system_info queries; the generated stub answered H_MSG_FAIL and
   startup stopped with the 21011 dialog. */
Herror T_reset_obj_db(const Htuple DefaultImageWidth,
                      const Htuple DefaultImageHeight,
                      const Htuple DefaultChannels)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(319, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &DefaultImageWidth);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &DefaultImageHeight);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &DefaultChannels);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  HtsRcLog("T_reset_obj_db", err);
  HcPostCall(proc, err);
  return err;
}

Herror reset_obj_db(Hlong DefaultImageWidth, Hlong DefaultImageHeight,
                    Hlong DefaultChannels)
{
  Htuple w = HCTUPLE_INITIALIZER;
  Htuple h = HCTUPLE_INITIALIZER;
  Htuple c = HCTUPLE_INITIALIZER;
  Herror err;

  F_create_tuple_i(&w, DefaultImageWidth);
  F_create_tuple_i(&h, DefaultImageHeight);
  F_create_tuple_i(&c, DefaultChannels);
  err = T_reset_obj_db(w, h, c);
  F_destroy_tuple(&w);
  F_destroy_tuple(&h);
  F_destroy_tuple(&c);
  return err;
}

/* T_set_check -- op wrapper around 318.  hdevelop toggles it while starting up;
   the generated stub answered H_MSG_FAIL and the call appeared in
   HTS_STUB_LOG.  The halcon side already implements 318 as a no-op. */
Herror T_set_check(const Htuple Check)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(318, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &Check);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  HtsRcLog("T_set_check", err);
  HcPostCall(proc, err);
  return err;
}

Herror set_check(const char* Check)
{
  Htuple c = HCTUPLE_INITIALIZER;
  Herror err;

  if (Check == NULL)
    return H_MSG_FAIL;
  F_create_tuple_s(&c, Check);
  err = T_set_check(c);
  F_destroy_tuple(&c);
  return err;
}

/* Integer C variants of the two system queries.  HProto.h declares them as
   get_system(const char* Query, Hlong* Information) and
   get_system_info(const char* Query, Hlong* Information); the tuple layer is
   where the real work lives, so both forward and keep element 0. */
static Herror HtsSystemInt(const char* Query, Hlong* Information, bool info)
{
  Htuple q = HCTUPLE_INITIALIZER;
  Htuple out = HCTUPLE_INITIALIZER;
  Herror err;

  if (Query == NULL || Information == NULL)
    return H_MSG_FAIL;
  F_create_tuple_s(&q, Query);
  err = info ? T_get_system_info(q, &out) : T_get_system(q, &out);
  F_destroy_tuple(&q);
  if (err == H_MSG_OK)
  {
    if (out.num > 0)
    {
      int    type = (out.capacity == 0) ? out.val.type : out.elem.cpar[0].type;
      Hcpar* par  = (out.capacity == 0) ? &out.val : &out.elem.cpar[0];

      *Information = (type == 2) ? (Hlong)par->par.d : (Hlong)par->par.l;
    }
    else
    {
      *Information = 0;
    }
  }
  F_destroy_tuple(&out);
  return err;
}

Herror get_system(const char* Query, Hlong* Information)
{
  return HtsSystemInt(Query, Information, false);
}

Herror get_system_info(const char* Query, Hlong* Information)
{
  return HtsSystemInt(Query, Information, true);
}
