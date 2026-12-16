/*****************************************************************************
 * dictpro.c -- T_ interface binding: dict and handle operators (halconc.dll)
 *****************************************************************************
 *
 * Every wrapper follows the shape of T_get_param_types (interfaces/C/tpro.c):
 * HcPreCall -> HcStoreICT per input -> bind the output tuples -> CCallHProc ->
 * HtsAdoptBlock + CLIStoreOCT per output -> HcPostCall.
 *
 * The handle operators answer HANDLE_PAR tuples, so the outputs go through
 * HtsAdoptBlock like the system domain does.
 *
 *****************************************************************************/

#include <stdlib.h>

#include "HalconC.h"

#include "cproc_params.h"

extern void HtsAdoptBlock(Htuple* out);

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

/* ---- dict --------------------------------------------------------------- */

Herror T_create_dict(Htuple* DictHandle)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(2143, &proc);
  if (err != H_MSG_OK)
    return err;
  ctx = ((HProcInstance*)proc)->ctx;
  HtsBindOutput(ctx, 0, DictHandle);
  err = CCallHProc(proc);
  HtsAdoptBlock(DictHandle);
  err = CLIStoreOCTEnc(proc, 0, DictHandle, err, true);
  HcPostCall(proc, err);
  return err;
}

Herror T_set_dict_tuple(const Htuple DictHandle, const Htuple Key,
                        const Htuple Tuple)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2164, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &DictHandle);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Key);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Tuple);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  HcPostCall(proc, err);
  return err;
}

Herror T_get_dict_tuple(const Htuple DictHandle, const Htuple Key, Htuple* Tuple)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(2149, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &DictHandle);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Key);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HtsBindOutput(ctx, 0, Tuple);
    err = CCallHProc(proc);
  }
  HtsAdoptBlock(Tuple);
  err = CLIStoreOCTEnc(proc, 0, Tuple, err, true);
  HcPostCall(proc, err);
  return err;
}

Herror T_remove_dict_key(const Htuple DictHandle, const Htuple Key)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2159, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &DictHandle);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Key);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  HcPostCall(proc, err);
  return err;
}

Herror T_set_dict_tuple_at(const Htuple DictHandle, const Htuple Key,
                           const Htuple Index, const Htuple Value)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2266, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &DictHandle);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Key);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Index);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 3, &Value);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  HcPostCall(proc, err);
  return err;
}

Herror T_copy_dict(const Htuple DictHandle, const Htuple GenParamName,
                   const Htuple GenParamValue, Htuple* CopiedDictHandle)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(2142, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &DictHandle);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &GenParamName);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &GenParamValue);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HtsBindOutput(ctx, 0, CopiedDictHandle);
    err = CCallHProc(proc);
  }
  HtsAdoptBlock(CopiedDictHandle);
  err = CLIStoreOCTEnc(proc, 0, CopiedDictHandle, err, true);
  HcPostCall(proc, err);
  return err;
}

Herror T_get_dict_param(const Htuple DictHandle, const Htuple GenParamName,
                        const Htuple Key, Htuple* GenParamValue)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(2148, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &DictHandle);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &GenParamName);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Key);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HtsBindOutput(ctx, 0, GenParamValue);
    err = CCallHProc(proc);
  }
  HtsAdoptBlock(GenParamValue);
  err = CLIStoreOCTEnc(proc, 0, GenParamValue, err, true);
  HcPostCall(proc, err);
  return err;
}

Herror T_dict_to_json(const Htuple DictHandle, const Htuple GenParamName,
                      const Htuple GenParamValue, Htuple* JsonString)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(2256, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &DictHandle);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &GenParamName);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &GenParamValue);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HtsBindOutput(ctx, 0, JsonString);
    err = CCallHProc(proc);
  }
  HtsAdoptBlock(JsonString);
  err = CLIStoreOCTEnc(proc, 0, JsonString, err, true);
  HcPostCall(proc, err);
  return err;
}

Herror T_json_to_dict(const Htuple JsonString, const Htuple GenParamName,
                      const Htuple GenParamValue, Htuple* DictHandle)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(2260, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &JsonString);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &GenParamName);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &GenParamValue);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HtsBindOutput(ctx, 0, DictHandle);
    err = CCallHProc(proc);
  }
  HtsAdoptBlock(DictHandle);
  err = CLIStoreOCTEnc(proc, 0, DictHandle, err, true);
  HcPostCall(proc, err);
  return err;
}

Herror T_read_dict(const Htuple FileName, const Htuple GenParamName,
                   const Htuple GenParamValue, Htuple* DictHandle)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(2156, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &FileName);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &GenParamName);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &GenParamValue);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HtsBindOutput(ctx, 0, DictHandle);
    err = CCallHProc(proc);
  }
  HtsAdoptBlock(DictHandle);
  err = CLIStoreOCTEnc(proc, 0, DictHandle, err, true);
  HcPostCall(proc, err);
  return err;
}

Herror T_write_dict(const Htuple DictHandle, const Htuple FileName,
                    const Htuple GenParamName, const Htuple GenParamValue)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2167, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &DictHandle);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &FileName);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &GenParamName);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 3, &GenParamValue);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  HcPostCall(proc, err);
  return err;
}

/* T_get_dict_object @0x1800b3b80 / T_set_dict_object @0x1800b4980
 *
 * The object parameter is real:
 *
 *   get  HcPreCall(2147) -> HcStoreICT(0,DictHandle) -> HcStoreICTEnc(1,Key)
 *        -> CCallHProc -> HcStoreOO(1, Object, err) -> HcPostCall
 *   set  HcPreCall(2163) -> HcStoreIO(1,Object) -> HcStoreICT(0,DictHandle)
 *        -> HcStoreICTEnc(1,Key) -> CCallHProc -> HcPostCall
 *
 * Note the key is stored with the *Enc variant, and the input object is
 * parameter 1 of the object side (objects are 1-based, control parameters
 * 0-based, and the input and output sides count separately). */
Herror T_get_dict_object(Hobject* Object, const Htuple DictHandle, const Htuple Key)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2147, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &DictHandle);
  if (err == H_MSG_OK)
    err = HcStoreICTEnc(proc, 1, &Key);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  err = HcStoreOO(proc, 1, Object, err);
  HcPostCall(proc, err);
  return err;
}

Herror T_set_dict_object(const Hobject Object, const Htuple DictHandle, const Htuple Key)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2163, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreIO(proc, 1, Object);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &DictHandle);
  if (err == H_MSG_OK)
    err = HcStoreICTEnc(proc, 1, &Key);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  HcPostCall(proc, err);
  return err;
}

/* ---- generic handle ----------------------------------------------------- */

Herror T_clear_handle(const Htuple Handle)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2128, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &Handle);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  HcPostCall(proc, err);
  return err;
}

Herror T_handle_to_integer(const Htuple Handle, Htuple* CastedHandle)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(2130, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &Handle);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HtsBindOutput(ctx, 0, CastedHandle);
    err = CCallHProc(proc);
  }
  HtsAdoptBlock(CastedHandle);
  err = CLIStoreOCTEnc(proc, 0, CastedHandle, err, true);
  HcPostCall(proc, err);
  return err;
}

Herror T_integer_to_handle(const Htuple IntegerHandle, Htuple* Handle)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(2131, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &IntegerHandle);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HtsBindOutput(ctx, 0, Handle);
    err = CCallHProc(proc);
  }
  HtsAdoptBlock(Handle);
  err = CLIStoreOCTEnc(proc, 0, Handle, err, true);
  HcPostCall(proc, err);
  return err;
}

Herror T_tuple_is_valid_handle(const Htuple Handle, Htuple* IsValid)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(2137, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &Handle);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HtsBindOutput(ctx, 0, IsValid);
    err = CCallHProc(proc);
  }
  HtsAdoptBlock(IsValid);
  err = CLIStoreOCTEnc(proc, 0, IsValid, err, true);
  HcPostCall(proc, err);
  return err;
}

Herror T_serialize_handle(const Htuple Handle, Htuple* SerializedItem)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(2132, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &Handle);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HtsBindOutput(ctx, 0, SerializedItem);
    err = CCallHProc(proc);
  }
  HtsAdoptBlock(SerializedItem);
  err = CLIStoreOCTEnc(proc, 0, SerializedItem, err, true);
  HcPostCall(proc, err);
  return err;
}

Herror T_deserialize_handle(const Htuple SerializedItem, Htuple* Handle)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(2129, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &SerializedItem);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HtsBindOutput(ctx, 0, Handle);
    err = CCallHProc(proc);
  }
  HtsAdoptBlock(Handle);
  err = CLIStoreOCTEnc(proc, 0, Handle, err, true);
  HcPostCall(proc, err);
  return err;
}

Herror T_get_handle_param(const Htuple Handle, const Htuple GenParamName,
                          const Htuple Key, Htuple* GenParamValue)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(2152, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &Handle);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &GenParamName);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Key);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HtsBindOutput(ctx, 0, GenParamValue);
    err = CCallHProc(proc);
  }
  HtsAdoptBlock(GenParamValue);
  err = CLIStoreOCTEnc(proc, 0, GenParamValue, err, true);
  HcPostCall(proc, err);
  return err;
}

Herror T_get_handle_tuple(const Htuple Handle, const Htuple Key, Htuple* Tuple)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(2153, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &Handle);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Key);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HtsBindOutput(ctx, 0, Tuple);
    err = CCallHProc(proc);
  }
  HtsAdoptBlock(Tuple);
  err = CLIStoreOCTEnc(proc, 0, Tuple, err, true);
  HcPostCall(proc, err);
  return err;
}

Herror T_get_handle_object(Hobject* Object, const Htuple Handle, const Htuple Key)
{
  Hproc_handle proc = NULL;
  Herror       err;

  (void)Object;
  err = HcPreCall(2151, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &Handle);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Key);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  HcPostCall(proc, err);
  return err;
}