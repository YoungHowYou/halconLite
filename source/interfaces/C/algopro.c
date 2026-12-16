/*****************************************************************************
 * algopro.c -- T_ interface: image access, region and geometry operators
 *****************************************************************************
 *
 * Same binding shape as regionpro.c:
 *   object inputs   HcStoreIO(proc, par, object)      (1-based)
 *   object outputs  HcStoreOO(proc, par, &object, err) (1-based)
 *   control inputs  HcStoreICT(proc, par, &tuple)      (0-based)
 *   control outputs HcInitOCL / HcInitOCD + copy into caller tuples
 *
 *****************************************************************************/

#include "HalconC.h"

#include "cproc_params.h"

static void HtsSlotToTupleL(Hctuple* slot, Htuple* out)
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

static void HtsSlotToTupleD(Hctuple* slot, Htuple* out)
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
    F_set_d(out, slot->elem.d[i], i);
}

/* Copy an output slot into a caller tuple keeping its element type. The shipped
   T_get_grayval answers an INTEGER tuple for a byte image (verified against the
   shipped halconc.dll: type == INT_PAR), so reading through a fixed
   HtsSlotToTupleD is wrong -- it silently turned every result into a real. */
static void HtsSlotToTuple(Hctuple* slot, Htuple* out)
{
  if (out == NULL)
    return;
  *out = (Htuple)HCTUPLE_INITIALIZER;
  if (slot == NULL)
    return;
  if (slot->num <= 0)
  {
    F_create_tuple(out, 0);
    return;
  }
  F_copy_tuple(slot, out);
}

/* ---- image access ------------------------------------------------------- */

Herror T_get_image_size(const Hobject Image, Htuple* Width, Htuple* Height)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(627, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreIO(proc, 1, Image);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HcInitOCL(proc, 0);
    HcInitOCL(proc, 1);
    err = CCallHProc(proc);
    if (err == H_MSG_OK)
    {
      HtsSlotToTupleL(HProcOutParamSlot(ctx, 0), Width);
      HtsSlotToTupleL(HProcOutParamSlot(ctx, 1), Height);
    }
  }
  err = CLIStoreOCT(proc, 0, HProcOutParamSlot(((HProcInstance*)proc)->ctx, 0), err);
  err = CLIStoreOCT(proc, 1, HProcOutParamSlot(((HProcInstance*)proc)->ctx, 1), err);
  HcPostCall(proc, err);
  return err;
}

Herror T_get_grayval(const Hobject Image, const Htuple Row, const Htuple Column,
                     Htuple* Grayval)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(630, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreIO(proc, 1, Image);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Row);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Column);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HcInitOCD(proc, 0);
    err = CCallHProc(proc);
    if (err == H_MSG_OK)
      HtsSlotToTuple(HProcOutParamSlot(ctx, 0), Grayval);
  }
  err = CLIStoreOCT(proc, 0, HProcOutParamSlot(((HProcInstance*)proc)->ctx, 0), err);
  HcPostCall(proc, err);
  return err;
}

Herror T_set_grayval(const Hobject Image, const Htuple Row, const Htuple Column,
                     const Htuple Grayval)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(574, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreIO(proc, 1, Image);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Row);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Column);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Grayval);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  HcPostCall(proc, err);
  return err;
}

/* T_threshold was still a generated stub; the P4.3 segmentation examples need
   it, so it is bound here like the shipped wrapper. */
Herror T_threshold(const Hobject Image, Hobject* Region, const Htuple MinGray,
                   const Htuple MaxGray)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(453, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreIO(proc, 1, Image);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &MinGray);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &MaxGray);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  err = HcStoreOO(proc, 1, Region, err);
  HcPostCall(proc, err);
  return err;
}

/* ---- regions ------------------------------------------------------------ */

Herror T_gen_rectangle1(Hobject* Rectangle, const Htuple Row1, const Htuple Column1,
                        const Htuple Row2, const Htuple Column2)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(603, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &Row1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Column1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Row2);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 3, &Column2);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  err = HcStoreOO(proc, 1, Rectangle, err);
  HcPostCall(proc, err);
  return err;
}

/* T_gen_region_runs -- three input control tuples, one output object. No
   control output, so the wrapper is the plain store/call/store shape. */
Herror T_gen_region_runs(Hobject* Region, const Htuple Row,
                         const Htuple ColumnBegin, const Htuple ColumnEnd)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(601, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &Row);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &ColumnBegin);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &ColumnEnd);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  err = HcStoreOO(proc, 1, Region, err);
  HcPostCall(proc, err);
  return err;
}

/* T_area_center @0x180035?? -- three output control parameters.
 *
 * HcInitOCT binds all three caller tuples before the call, exactly like
 * T_count_obj binds its single one: the shipped body writes element by element
 * into tuples the caller already owns. Control parameters are 0-based
 * (Area=0, Row=1, Column=2). */
Herror T_area_center(const Hobject Regions, Htuple* Area, Htuple* Row,
                     Htuple* Column)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(1725, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreIO(proc, 1, Regions);
  if (err == H_MSG_OK)
  {
    HcInitOCT(proc, 0, Area);
    HcInitOCT(proc, 1, Row);
    HcInitOCT(proc, 2, Column);
    err = CCallHProc(proc);
  }
  err = HcStoreOCT(proc, 0, Area, err);
  if (err == H_MSG_OK)
    err = HcStoreOCT(proc, 1, Row, err);
  if (err == H_MSG_OK)
    err = HcStoreOCT(proc, 2, Column, err);
  HcPostCall(proc, err);
  return err;
}

Herror T_connection(const Hobject Region, Hobject* ConnectedRegions)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(501, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreIO(proc, 1, Region);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  err = HcStoreOO(proc, 1, ConnectedRegions, err);
  HcPostCall(proc, err);
  return err;
}

Herror T_select_shape(const Hobject Regions, Hobject* SelectedRegions,
                      const Htuple Features, const Htuple Operation,
                      const Htuple Min, const Htuple Max)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(1697, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreIO(proc, 1, Regions);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Features);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Operation);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Min);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 3, &Max);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  err = HcStoreOO(proc, 1, SelectedRegions, err);
  HcPostCall(proc, err);
  return err;
}

/* ---- geometry ----------------------------------------------------------- */

Herror T_distance_pp(const Htuple Row1, const Htuple Column1, const Htuple Row2,
                     const Htuple Column2, Htuple* Distance)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(1370, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &Row1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Column1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Row2);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 3, &Column2);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HcInitOCD(proc, 0);
    err = CCallHProc(proc);
    if (err == H_MSG_OK)
      HtsSlotToTupleD(HProcOutParamSlot(ctx, 0), Distance);
  }
  err = CLIStoreOCT(proc, 0, HProcOutParamSlot(((HProcInstance*)proc)->ctx, 0), err);
  HcPostCall(proc, err);
  return err;
}

Herror T_angle_lx(const Htuple Row1, const Htuple Column1, const Htuple Row2,
                  const Htuple Column2, Htuple* Angle)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(1364, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &Row1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Column1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Row2);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 3, &Column2);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HcInitOCD(proc, 0);
    err = CCallHProc(proc);
    if (err == H_MSG_OK)
      HtsSlotToTupleD(HProcOutParamSlot(ctx, 0), Angle);
  }
  err = CLIStoreOCT(proc, 0, HProcOutParamSlot(((HProcInstance*)proc)->ctx, 0), err);
  HcPostCall(proc, err);
  return err;
}

/* ---- homogeneous matrices ----------------------------------------------- */

Herror T_hom_mat2d_identity(Htuple* HomMat2DIdentity)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(288, &proc);
  if (err != H_MSG_OK)
    return err;
  ctx = ((HProcInstance*)proc)->ctx;
  HcInitOCD(proc, 0);
  err = CCallHProc(proc);
  if (err == H_MSG_OK)
    HtsSlotToTupleD(HProcOutParamSlot(ctx, 0), HomMat2DIdentity);
  err = CLIStoreOCT(proc, 0, HProcOutParamSlot(((HProcInstance*)proc)->ctx, 0), err);
  HcPostCall(proc, err);
  return err;
}

Herror T_hom_mat2d_translate(const Htuple HomMat2D, const Htuple Tx,
                             const Htuple Ty, Htuple* HomMat2DTranslate)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(287, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &HomMat2D);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Tx);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Ty);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HcInitOCD(proc, 0);
    err = CCallHProc(proc);
    if (err == H_MSG_OK)
      HtsSlotToTupleD(HProcOutParamSlot(ctx, 0), HomMat2DTranslate);
  }
  err = CLIStoreOCT(proc, 0, HProcOutParamSlot(((HProcInstance*)proc)->ctx, 0), err);
  HcPostCall(proc, err);
  return err;
}

Herror T_hom_mat2d_rotate(const Htuple HomMat2D, const Htuple Phi,
                          const Htuple Px, const Htuple Py,
                          Htuple* HomMat2DRotate)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(283, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &HomMat2D);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Phi);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Px);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 3, &Py);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HcInitOCD(proc, 0);
    err = CCallHProc(proc);
    if (err == H_MSG_OK)
      HtsSlotToTupleD(HProcOutParamSlot(ctx, 0), HomMat2DRotate);
  }
  err = CLIStoreOCT(proc, 0, HProcOutParamSlot(((HProcInstance*)proc)->ctx, 0), err);
  HcPostCall(proc, err);
  return err;
}

Herror T_affine_trans_point_2d(const Htuple HomMat2D, const Htuple Px,
                               const Htuple Py, Htuple* Qx, Htuple* Qy)
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;

  err = HcPreCall(273, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreICT(proc, 0, &HomMat2D);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Px);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Py);
  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    HcInitOCD(proc, 0);
    HcInitOCD(proc, 1);
    err = CCallHProc(proc);
    if (err == H_MSG_OK)
    {
      HtsSlotToTupleD(HProcOutParamSlot(ctx, 0), Qx);
      HtsSlotToTupleD(HProcOutParamSlot(ctx, 1), Qy);
    }
  }
  err = CLIStoreOCT(proc, 0, HProcOutParamSlot(((HProcInstance*)proc)->ctx, 0), err);
  err = CLIStoreOCT(proc, 1, HProcOutParamSlot(((HProcInstance*)proc)->ctx, 1), err);
  HcPostCall(proc, err);
  return err;
}
/* T_dilation_rectangle1 (opid 776): one input object, two control inputs, one
 * output object. The IDE calls it while hit-testing a click against a region:
 * it dilates the region so that a click slightly beside the boundary still
 * counts, so a placeholder here makes region selection silently impossible. */
Herror T_dilation_rectangle1(const Hobject Region, Hobject* RegionDilation,
                             const Htuple Width, const Htuple Height)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(776, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreIO(proc, 0, &Region);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Width);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Height);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  err = HcStoreOO(proc, 1, RegionDilation, err);
  HcPostCall(proc, err);
  return err;
}

/* T_crop_contours_xld (opid 14): the IDE hit-tests a click against an XLD by
 * cropping the contours to a small rectangle around the pointer. */
Herror T_crop_contours_xld(const Hobject Contours, Hobject* CroppedContours,
                           const Htuple Row1, const Htuple Col1,
                           const Htuple Row2, const Htuple Col2,
                           const Htuple CloseContours)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(14, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreIO(proc, 0, &Contours);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Row1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Col1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Row2);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 3, &Col2);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 4, &CloseContours);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  err = HcStoreOO(proc, 1, CroppedContours, err);
  HcPostCall(proc, err);
  return err;
}
