/*****************************************************************************
 * regionpro.c -- T_ interface: region operators (halconc.dll)
 *****************************************************************************
 *
 * T_get_region_runs @0x180042d80
 *
 *   0x180042d90  ecx = 0x27b (635)
 *   0x180042da0  HcPreCall(635, &proc)
 *   0x180042db7  HcStoreIO(proc, 1, Region)
 *   0x180042e26  bind output control parameter 0 (ctx+0x668 index 0)
 *   ...         same for 1 and 2
 *   0x180042e??  CCallHProc(proc)
 *   0x180042dce  HcStoreOCT(proc, 0, Row,         err)   // 0x180001700
 *   0x180042de3  HcStoreOCT(proc, 1, ColumnBegin, err)
 *   0x180042df8  HcStoreOCT(proc, 2, ColumnEnd,   err)
 *   0x180042e04  HcPostCall(proc, err)
 *
 * HalconLite difference: the shipped runtime binds the caller tuples directly
 * and lets the operator allocate the element arrays, which is only safe because
 * both of its DLLs share one heap. Here the operator writes into the inline
 * context slots (HcInitOCL) and this wrapper copies the values into caller
 * tuples allocated by this module; CLIStoreOCT then releases the operator
 * blocks on the halcon side.
 *
 *****************************************************************************/

#include "HalconC.h"

#include "cproc_params.h"

/* Copy an inline long slot into a caller tuple. */
static void HtsSlotToTuple(Hctuple* slot, Htuple* out)
{
  Hlong i;

  if (out == NULL)
    return;
  if (slot->num <= 0)
  {
    F_create_tuple(out, 0);
    return;
  }
  F_create_tuple(out, slot->num);
  for (i = 0; i < slot->num; i++)
    F_set_i(out, slot->elem.l[i], i);
}

Herror T_get_region_runs(const Hobject Region, Htuple* Row, Htuple* ColumnBegin,
                         Htuple* ColumnEnd)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(635, &proc);
  if (err != H_MSG_OK)
    return err;

  err = HcStoreIO(proc, 1, Region);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HcInitOCL(proc, 0);
    HcInitOCL(proc, 1);
    HcInitOCL(proc, 2);

    err = CCallHProc(proc);
    if (err == H_MSG_OK)
    {
      HtsSlotToTuple(HProcOutParamSlot(ctx, 0), Row);
      HtsSlotToTuple(HProcOutParamSlot(ctx, 1), ColumnBegin);
      HtsSlotToTuple(HProcOutParamSlot(ctx, 2), ColumnEnd);
    }
  }

  /* Hand the inline slots back so the operator allocated blocks are released. */
  err = CLIStoreOCT(proc, 0, HProcOutParamSlot(((HProcInstance*)proc)->ctx, 0),
                    err);
  err = CLIStoreOCT(proc, 1, HProcOutParamSlot(((HProcInstance*)proc)->ctx, 1),
                    err);
  err = CLIStoreOCT(proc, 2, HProcOutParamSlot(((HProcInstance*)proc)->ctx, 2),
                    err);
  HcPostCall(proc, err);
  return err;
}

/* T_gen_image_const @0x180040680
 *
 *   HcPreCall(607, &proc);                       // 0x25f == gen_image_const
 *   HcStoreICT(proc, 0, &Type);
 *   HcStoreICT(proc, 1, &Width);
 *   HcStoreICT(proc, 2, &Height);
 *   CCallHProc(proc);
 *   HcStoreOO(proc, 1, Image, err);
 *   HcPostCall(proc, err);
 */
Herror T_gen_image_const(Hobject* Image, const Htuple Type,
                         const Htuple Width, const Htuple Height)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(607, &proc);
  if (err != H_MSG_OK)
    return err;

  err = HcStoreICT(proc, 0, &Type);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Width);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Height);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);

  err = HcStoreOO(proc, 1, Image, err);
  HcPostCall(proc, err);
  return err;
}
