/*****************************************************************************
 * objpro.c -- C wrappers of the object handle operators
 *****************************************************************************
 *
 * Recovered from halconc.dll. The bodies differ only in which parameters they
 * bind:
 *
 *   T_count_obj      @0x18003f800  HcPreCall(592) -> HcStoreIO(1,Objects) ->
 *                                  HcInitOCT(0,Number) -> CCallHProc ->
 *                                  HcStoreOCT(0,Number,err) -> HcPostCall
 *   T_gen_empty_obj  @0x1800410c0  HcPreCall(617) -> CCallHProc ->
 *                                  HcStoreOO(1,EmptyObject,err)
 *   T_concat_obj     @0x18003f180  HcPreCall(584) -> HcStoreIO(1,a) ->
 *                                  HcStoreIO(2,b) -> CCallHProc ->
 *                                  HcStoreOO(1,ObjectsConcat,err)
 *   T_copy_obj       @0x18003f0c0  HcPreCall(583) -> HcStoreIO(1,Objects) ->
 *                                  HcStoreICT(0,Index) -> HcStoreICT(1,NumObj)
 *                                  -> CCallHProc -> HcStoreOO(1,out,err)
 *   T_clear_obj      @0x18003f240  HcPreCall(585) -> HcStoreIO(1,Objects) ->
 *                                  CCallHProc -> HcPostCall
 *
 * count_obj is the interesting one: it binds the caller's tuple as output slot
 * 0 through HcInitOCT *before* the call, which is how the operator body can
 * write the count without allocating anything.
 *
 *****************************************************************************/

#include "HalconC.h"

/* the dispatch entry lives in halcon.dll and is not part of HalconC.h */
extern Herror CCallHProc(Hproc_handle proc_handle);

Herror T_count_obj(const Hobject Objects, Htuple* Number)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(592, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreIO(proc, 1, Objects);
  if (err == H_MSG_OK)
  {
    HcInitOCT(proc, 0, Number);
    err = CCallHProc(proc);
  }
  err = HcStoreOCT(proc, 0, Number, err);
  HcPostCall(proc, err);
  return err;
}

Herror T_gen_empty_obj(Hobject* EmptyObject)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(617, &proc);
  if (err != H_MSG_OK)
    return err;
  err = CCallHProc(proc);
  err = HcStoreOO(proc, 1, EmptyObject, err);
  HcPostCall(proc, err);
  return err;
}

Herror T_concat_obj(const Hobject Objects1, const Hobject Objects2,
                    Hobject* ObjectsConcat)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(584, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreIO(proc, 1, Objects1);
  if (err == H_MSG_OK)
    err = HcStoreIO(proc, 2, Objects2);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  err = HcStoreOO(proc, 1, ObjectsConcat, err);
  HcPostCall(proc, err);
  return err;
}

Herror T_copy_obj(const Hobject Objects, Hobject* ObjectsSelected,
                  const Htuple Index, const Htuple NumObj)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(583, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreIO(proc, 1, Objects);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Index);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &NumObj);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  err = HcStoreOO(proc, 1, ObjectsSelected, err);
  HcPostCall(proc, err);
  return err;
}

/* union1(Region : RegionUnion : : ) -- halconc opid 483.  HDevelop calls it
   while it displays a region tuple; the generated placeholder answered
   H_MSG_FAIL, which the IDE reported as "error while displaying". */
/* change_domain(Image, NewDomain : ImageNew : : ) -- halconc opid 1143.
   HDevelop calls it (again through the plain prototype) while it displays a
   reduced image: it replaces the domain of the displayed copy. */
Herror T_change_domain(const Hobject Image, const Hobject NewDomain,
                       Hobject* ImageNew)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(1143, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreIO(proc, 1, Image);
  if (err == H_MSG_OK)
    err = HcStoreIO(proc, 2, NewDomain);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  err = HcStoreOO(proc, 1, ImageNew, err);
  HcPostCall(proc, err);
  return err;
}

Herror T_union1(const Hobject Region, Hobject* RegionUnion)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(483, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreIO(proc, 1, Region);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  err = HcStoreOO(proc, 1, RegionUnion, err);
  HcPostCall(proc, err);
  return err;
}

Herror T_clear_obj(const Hobject Objects)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(585, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreIO(proc, 1, Objects);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  HcPostCall(proc, err);
  return err;
}

/* get_obj_class(Objects : : : Classes) -- halconc @0x18003fa00.
 *
 *   HcPreCall(594) -> HcStoreIO(1,Object) -> (bind output slot 0 as an empty
 *   tuple) -> CCallHProc -> HcStoreOCTEnc(0,Classes,err) -> HcPostCall
 *
 * The output slot is initialised *before* the call exactly like count_obj, so
 * the operator body can write the classes without allocating a tuple. */
Herror T_get_obj_class(const Hobject Object, Htuple* Class)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(594, &proc);
  if (err != H_MSG_OK)
    return err;
  err = HcStoreIO(proc, 1, Object);
  if (err == H_MSG_OK)
  {
    HcInitOCT(proc, 0, Class);
    err = CCallHProc(proc);
  }
  err = HcStoreOCT(proc, 0, Class, err);
  HcPostCall(proc, err);
  return err;
}

/* select_obj(Objects : ObjectSelected : Index : ) -- halconc @0x18003f480.
 *
 *   HcPreCall(587) -> HcStoreIO(1,Objects) -> HcStoreICT(0,Index) ->
 *   CCallHProc -> HcStoreOO(1,ObjectSelected,err) -> HcPostCall
 *
 * Index is 1-based; the body HtsOpSelectObj is registered for opid 587. */
Herror T_select_obj(const Hobject Objects, Hobject* ObjectSelected,
                    const Htuple Index)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(587, &proc);
  if (err == H_MSG_OK)
    err = HcStoreIO(proc, 1, Objects);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Index);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  if (err == H_MSG_OK)
    err = HcStoreOO(proc, 1, ObjectSelected, err);
  HcPostCall(proc, err);
  return err;
}

/* get_image_type(Image : : : Type) -- opid 626, body HtsOpGetImageType.
 * count_channels(MultiChannelImage : : : Channels) -- opid 1133,
 * body HtsOpCountChannels.  Both are object in, one control out, i.e. the
 * count_obj shape: bind the caller's tuple as output slot 0 before the call
 * and fetch it afterwards.  The generated placeholders made HDevelop's
 * variable inspection report HALCON 5 right after read_image. */
Herror T_get_image_type(const Hobject Image, Htuple* Type)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(626, &proc);
  if (err == H_MSG_OK)
    err = HcStoreIO(proc, 1, Image);
  if (err == H_MSG_OK)
  {
    HcInitOCT(proc, 0, Type);
    err = CCallHProc(proc);
  }
  err = HcStoreOCT(proc, 0, Type, err);
  HcPostCall(proc, err);
  return err;
}

Herror T_count_channels(const Hobject MultiChannelImage, Htuple* Channels)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(1133, &proc);
  if (err == H_MSG_OK)
    err = HcStoreIO(proc, 1, MultiChannelImage);
  if (err == H_MSG_OK)
  {
    HcInitOCT(proc, 0, Channels);
    err = CCallHProc(proc);
  }
  err = HcStoreOCT(proc, 0, Channels, err);
  HcPostCall(proc, err);
  return err;
}

/* smallest_rectangle1(Regions : : : Row1, Column1, Row2, Column2) -- opid 1693.
 * tuple_min(Tuple : : : Min) -- opid 120.
 *
 * select_shape('area') reaches both: it asks the region operators for the
 * feature value before it applies the bounds. */
Herror T_smallest_rectangle1(const Hobject Regions, Htuple* Row1,
                             Htuple* Column1, Htuple* Row2, Htuple* Column2)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(1693, &proc);
  if (err == H_MSG_OK)
    err = HcStoreIO(proc, 1, Regions);
  if (err == H_MSG_OK)
  {
    HcInitOCT(proc, 0, Row1);
    HcInitOCT(proc, 1, Column1);
    HcInitOCT(proc, 2, Row2);
    HcInitOCT(proc, 3, Column2);
    err = CCallHProc(proc);
  }
  err = HcStoreOCT(proc, 0, Row1, err);
  err = HcStoreOCT(proc, 1, Column1, err);
  err = HcStoreOCT(proc, 2, Row2, err);
  err = HcStoreOCT(proc, 3, Column2, err);
  HcPostCall(proc, err);
  return err;
}

Herror T_tuple_min(const Htuple Tuple, Htuple* Min)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(120, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
  {
    HcInitOCT(proc, 0, Min);
    err = CCallHProc(proc);
  }
  err = HcStoreOCT(proc, 0, Min, err);
  HcPostCall(proc, err);
  return err;
}

Herror T_tuple_max(const Htuple Tuple, Htuple* Max)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(119, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
  {
    HcInitOCT(proc, 0, Max);
    err = CCallHProc(proc);
  }
  err = HcStoreOCT(proc, 0, Max, err);
  HcPostCall(proc, err);
  return err;
}

/* obj_to_integer(Objects : : Index, Number : SurrogateTuple) -- halconc
 * @0x18003efc0.  Output slot 0 is bound before the call, exactly like
 * count_obj. */
Herror T_obj_to_integer(const Hobject Objects, const Htuple Index,
                        const Htuple Number, Htuple* SurrogateTuple)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(582, &proc);
  if (err == H_MSG_OK)
    err = HcStoreIO(proc, 1, Objects);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Index);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Number);
  if (err == H_MSG_OK)
  {
    HcInitOCT(proc, 0, SurrogateTuple);
    err = CCallHProc(proc);
  }
  err = HcStoreOCT(proc, 0, SurrogateTuple, err);
  HcPostCall(proc, err);
  return err;
}

/* test_region_point / access_channel / smallest_rectangle1_xld.
   Same shape as the shipped bindings: objects go in slot 1, control
   parameters from 0, outputs from 0. */
Herror T_test_region_point(const Hobject Regions, const Htuple Row,
                           const Htuple Column, Htuple* IsInside)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(1706, &proc);
  if (err == H_MSG_OK)
    err = HcStoreIO(proc, 1, Regions);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Row);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Column);
  if (err == H_MSG_OK)
  {
    HcInitOCT(proc, 0, IsInside);
    err = CCallHProc(proc);
  }
  err = HcStoreOCT(proc, 0, IsInside, err);
  HcPostCall(proc, err);
  return err;
}

Herror T_access_channel(const Hobject MultiChannelImage, Hobject* Image,
                        const Htuple Channel)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(1135, &proc);
  if (err == H_MSG_OK)
    err = HcStoreIO(proc, 1, MultiChannelImage);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Channel);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  if (err == H_MSG_OK)
    err = HcStoreOO(proc, 1, Image, err);
  HcPostCall(proc, err);
  return err;
}

Herror T_smallest_rectangle1_xld(const Hobject XLD, Htuple* Row1,
                                 Htuple* Column1, Htuple* Row2,
                                 Htuple* Column2)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(1681, &proc);
  if (err == H_MSG_OK)
    err = HcStoreIO(proc, 1, XLD);
  if (err == H_MSG_OK)
  {
    HcInitOCT(proc, 0, Row1);
    HcInitOCT(proc, 1, Column1);
    HcInitOCT(proc, 2, Row2);
    HcInitOCT(proc, 3, Column2);
    err = CCallHProc(proc);
  }
  err = HcStoreOCT(proc, 0, Row1, err);
  err = HcStoreOCT(proc, 1, Column1, err);
  err = HcStoreOCT(proc, 2, Row2, err);
  err = HcStoreOCT(proc, 3, Column2, err);
  HcPostCall(proc, err);
  return err;
}
