/*****************************************************************************
 * messagepro.c -- T_ interface binding: message and queue operators (halconc)
 *****************************************************************************
 *
 * Same shape as the dict wrappers (interfaces/C/dictpro.c).
 *
 *****************************************************************************/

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

static Herror HtsCallWithOutputs(int opid, Htuple const* const* inputs,
                                 int ninputs, Htuple** outputs, int noutputs)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;
  int           i;

  err = HcPreCall(opid, &proc);
  if (err != H_MSG_OK)
    return err;
  for (i = 0; i < ninputs && err == H_MSG_OK; i++)
    err = HcStoreICT(proc, i, inputs[i]);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    for (i = 0; i < noutputs; i++)
      HtsBindOutput(ctx, i, outputs[i]);
    err = CCallHProc(proc);
  }
  for (i = 0; i < noutputs; i++)
  {
    HtsAdoptBlock(outputs[i]);
    err = CLIStoreOCTEnc(proc, i, outputs[i], err, true);
  }
  HcPostCall(proc, err);
  return err;
}

static Herror HtsCallVoid(int opid, Htuple const* const* inputs, int ninputs)
{
  Hproc_handle proc = NULL;
  Herror       err;
  int          i;

  err = HcPreCall(opid, &proc);
  if (err != H_MSG_OK)
    return err;
  for (i = 0; i < ninputs && err == H_MSG_OK; i++)
    err = HcStoreICT(proc, i, inputs[i]);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  HcPostCall(proc, err);
  return err;
}

/* ---- message ------------------------------------------------------------ */

Herror T_create_message(Htuple* MessageHandle)
{
  Htuple const* in[1];
  Htuple*       out[1];

  (void)in;
  out[0] = MessageHandle;
  return HtsCallWithOutputs(541, in, 0, out, 1);
}

Herror T_clear_message(const Htuple MessageHandle)
{
  Htuple const* in[1];

  in[0] = &MessageHandle;
  return HtsCallVoid(540, in, 1);
}

Herror T_set_message_tuple(const Htuple MessageHandle, const Htuple Key,
                           const Htuple TupleData)
{
  Htuple const* in[3];

  in[0] = &MessageHandle;
  in[1] = &Key;
  in[2] = &TupleData;
  return HtsCallVoid(539, in, 3);
}

Herror T_get_message_tuple(const Htuple MessageHandle, const Htuple Key,
                           Htuple* TupleData)
{
  Htuple const* in[2];
  Htuple*       out[1];

  in[0] = &MessageHandle;
  in[1] = &Key;
  out[0] = TupleData;
  return HtsCallWithOutputs(538, in, 2, out, 1);
}

Herror T_get_message_param(const Htuple MessageHandle, const Htuple GenParamName,
                           const Htuple Key, Htuple* GenParamValue)
{
  Htuple const* in[3];
  Htuple*       out[1];

  in[0] = &MessageHandle;
  in[1] = &GenParamName;
  in[2] = &Key;
  out[0] = GenParamValue;
  return HtsCallWithOutputs(534, in, 3, out, 1);
}

Herror T_set_message_param(const Htuple MessageHandle, const Htuple GenParamName,
                           const Htuple Key, const Htuple GenParamValue)
{
  Htuple const* in[4];

  in[0] = &MessageHandle;
  in[1] = &GenParamName;
  in[2] = &Key;
  in[3] = &GenParamValue;
  return HtsCallVoid(535, in, 4);
}

/* T_get_message_obj @0x18003cac0 / T_set_message_obj @0x18003cb80
 *
 * Same shape as the dict pair: the input object is HcStoreIO(1,...) and the
 * output is HcStoreOO(1,...), the key goes through HcStoreICTEnc. */
Herror T_get_message_obj(Hobject* ObjectData, const Htuple MessageHandle,
                         const Htuple Key)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(536, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &MessageHandle);
  if (err == H_MSG_OK)
    err = HcStoreICTEnc(proc, 1, &Key);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  err = HcStoreOO(proc, 1, ObjectData, err);
  HcPostCall(proc, err);
  return err;
}

Herror T_set_message_obj(const Hobject ObjectData, const Htuple MessageHandle,
                         const Htuple Key)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(537, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreIO(proc, 1, ObjectData);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &MessageHandle);
  if (err == H_MSG_OK)
    err = HcStoreICTEnc(proc, 1, &Key);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  HcPostCall(proc, err);
  return err;
}

Herror T_read_message(const Htuple FileName, const Htuple GenParamName,
                      const Htuple GenParamValue, Htuple* MessageHandle)
{
  Htuple const* in[3];
  Htuple*       out[1];

  in[0] = &FileName;
  in[1] = &GenParamName;
  in[2] = &GenParamValue;
  out[0] = MessageHandle;
  return HtsCallWithOutputs(2158, in, 3, out, 1);
}

Herror T_write_message(const Htuple MessageHandle, const Htuple FileName,
                       const Htuple GenParamName, const Htuple GenParamValue)
{
  Htuple const* in[4];

  in[0] = &MessageHandle;
  in[1] = &FileName;
  in[2] = &GenParamName;
  in[3] = &GenParamValue;
  return HtsCallVoid(2169, in, 4);
}

/* ---- message queue ------------------------------------------------------ */

Herror T_create_message_queue(Htuple* QueueHandle)
{
  Htuple* out[1];

  out[0] = QueueHandle;
  return HtsCallWithOutputs(533, NULL, 0, out, 1);
}

Herror T_clear_message_queue(const Htuple QueueHandle)
{
  Htuple const* in[1];

  in[0] = &QueueHandle;
  return HtsCallVoid(532, in, 1);
}

Herror T_enqueue_message(const Htuple QueueHandle, const Htuple MessageHandle,
                         const Htuple GenParamName, const Htuple GenParamValue)
{
  Htuple const* in[4];

  in[0] = &QueueHandle;
  in[1] = &MessageHandle;
  in[2] = &GenParamName;
  in[3] = &GenParamValue;
  return HtsCallVoid(531, in, 4);
}

Herror T_dequeue_message(const Htuple QueueHandle, const Htuple GenParamName,
                         const Htuple GenParamValue, Htuple* MessageHandle)
{
  Htuple const* in[3];
  Htuple*       out[1];

  in[0] = &QueueHandle;
  in[1] = &GenParamName;
  in[2] = &GenParamValue;
  out[0] = MessageHandle;
  return HtsCallWithOutputs(530, in, 3, out, 1);
}

Herror T_get_message_queue_param(const Htuple QueueHandle, const Htuple GenParamName,
                                 Htuple* GenParamValue)
{
  Htuple const* in[2];
  Htuple*       out[1];

  in[0] = &QueueHandle;
  in[1] = &GenParamName;
  out[0] = GenParamValue;
  return HtsCallWithOutputs(528, in, 2, out, 1);
}

Herror T_set_message_queue_param(const Htuple QueueHandle, const Htuple GenParamName,
                                 const Htuple GenParamValue)
{
  Htuple const* in[3];

  in[0] = &QueueHandle;
  in[1] = &GenParamName;
  in[2] = &GenParamValue;
  return HtsCallVoid(529, in, 3);
}