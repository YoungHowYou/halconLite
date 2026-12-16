/*****************************************************************************
 * cpp_opset.cpp
 *****************************************************************************
 *
 * Free function forms of the operators (declared in HOperatorSet.h) that
 * hand-written method bodies in cpp_ops.cpp already cover as class methods.
 * Each body is the same five step forwarding sequence the methods use;
 * the opid and parameter layout come from the shipped signature table
 * (source/devtools/hengine/operatordb/op_signatures.c).
 *
 * Symbols listed in runtime/implemented.txt so the stub generator skips
 * them; every name below was verified against include/halconcpp/HOperatorSet.h.
 *
 ****************************************************************************/

#include "halconcpp/HalconCpp.h"
#include "halconcpp/HalconAPI.h"

namespace HalconCpp {

/* threshold: opid 453, "IOii" */
void Threshold(const HObject& Image, HObject* Region, const HTuple& MinGray,
               const HTuple& MaxGray)
{
  Hproc_handle proc = HalconAPI::PreCall(453);

  HalconAPI::Store(proc, 1, Image);
  HalconAPI::Store(proc, 0, MinGray);
  HalconAPI::Store(proc, 1, MaxGray);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, Region);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* union2: opid 482, "IIO" */
void Union2(const HObject& Region1, const HObject& Region2, HObject* RegionUnion)
{
  Hproc_handle proc = HalconAPI::PreCall(482);

  HalconAPI::Store(proc, 1, Region1);
  HalconAPI::Store(proc, 2, Region2);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionUnion);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* move_region: opid 491, "IOii" */
void MoveRegion(const HObject& Region, HObject* RegionMoved,
                const HTuple& Row, const HTuple& Column)
{
  Hproc_handle proc = HalconAPI::PreCall(491);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::Store(proc, 0, Row);
  HalconAPI::Store(proc, 1, Column);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionMoved);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* intersection: opid 493, "IIO" */
void Intersection(const HObject& Region1, const HObject& Region2,
                  HObject* RegionIntersection)
{
  Hproc_handle proc = HalconAPI::PreCall(493);

  HalconAPI::Store(proc, 1, Region1);
  HalconAPI::Store(proc, 2, Region2);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionIntersection);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* fill_up: opid 495, "IO" */
void FillUp(const HObject& Region, HObject* RegionFillUp)
{
  Hproc_handle proc = HalconAPI::PreCall(495);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionFillUp);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* clip_region: opid 499, "IOiiii" */
void ClipRegion(const HObject& Region, HObject* RegionClipped,
                const HTuple& Row1, const HTuple& Column1,
                const HTuple& Row2, const HTuple& Column2)
{
  Hproc_handle proc = HalconAPI::PreCall(499);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::Store(proc, 0, Row1);
  HalconAPI::Store(proc, 1, Column1);
  HalconAPI::Store(proc, 2, Row2);
  HalconAPI::Store(proc, 3, Column2);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionClipped);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* connection: opid 501, "IO" */
void Connection(const HObject& Region, HObject* ConnectedRegions)
{
  Hproc_handle proc = HalconAPI::PreCall(501);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ConnectedRegions);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* difference: opid 503, "IIO" */
void Difference(const HObject& Region, const HObject& Sub,
                HObject* RegionDifference)
{
  Hproc_handle proc = HalconAPI::PreCall(503);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::Store(proc, 2, Sub);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionDifference);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* complement: opid 504, "IO" */
void Complement(const HObject& Region, HObject* RegionComplement)
{
  Hproc_handle proc = HalconAPI::PreCall(504);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionComplement);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* shape_trans: opid 508, "IOi" */
void ShapeTrans(const HObject& Region, HObject* RegionTrans,
                const HTuple& Type)
{
  Hproc_handle proc = HalconAPI::PreCall(508);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::Store(proc, 0, Type);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionTrans);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* count_obj: opid 592, "Io" */
void CountObj(const HObject& Objects, HTuple* Number)
{
  Hproc_handle proc = HalconAPI::PreCall(592);

  HalconAPI::Store(proc, 1, Objects);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Number);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* gen_region_runs: opid 601, "Oiii" */
void GenRegionRuns(HObject* Region, const HTuple& Row, const HTuple& ColumnBegin,
                   const HTuple& ColumnEnd)
{
  Hproc_handle proc = HalconAPI::PreCall(601);

  HalconAPI::Store(proc, 0, Row);
  HalconAPI::Store(proc, 1, ColumnBegin);
  HalconAPI::Store(proc, 2, ColumnEnd);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, Region);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* gen_rectangle1: opid 603, "Oiiii" */
void GenRectangle1(HObject* Rectangle, const HTuple& Row1, const HTuple& Column1,
                   const HTuple& Row2, const HTuple& Column2)
{
  Hproc_handle proc = HalconAPI::PreCall(603);

  HalconAPI::Store(proc, 0, Row1);
  HalconAPI::Store(proc, 1, Column1);
  HalconAPI::Store(proc, 2, Row2);
  HalconAPI::Store(proc, 3, Column2);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, Rectangle);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* gen_circle: opid 611, "Oiii" */
void GenCircle(HObject* Circle, const HTuple& Row, const HTuple& Column,
               const HTuple& Radius)
{
  Hproc_handle proc = HalconAPI::PreCall(611);

  HalconAPI::Store(proc, 0, Row);
  HalconAPI::Store(proc, 1, Column);
  HalconAPI::Store(proc, 2, Radius);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, Circle);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* gen_empty_region: opid 618, "O" */
void GenEmptyRegion(HObject* EmptyRegion)
{
  Hproc_handle proc = HalconAPI::PreCall(618);

  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, EmptyRegion);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* get_image_size: opid 627, "Ioo" */
void GetImageSize(const HObject& Image, HTuple* Width, HTuple* Height)
{
  Hproc_handle proc = HalconAPI::PreCall(627);

  HalconAPI::Store(proc, 1, Image);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Width);
  HalconAPI::Load(proc, 1, Height);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* get_region_runs: opid 635, "Iooo" */
void GetRegionRuns(const HObject& Region, HTuple* Row, HTuple* ColumnBegin,
                   HTuple* ColumnEnd)
{
  Hproc_handle proc = HalconAPI::PreCall(635);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Row);
  HalconAPI::Load(proc, 1, ColumnBegin);
  HalconAPI::Load(proc, 2, ColumnEnd);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* boundary: opid 736, "IOi" */
void Boundary(const HObject& Region, HObject* RegionBorder,
              const HTuple& BoundaryType)
{
  Hproc_handle proc = HalconAPI::PreCall(736);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::Store(proc, 0, BoundaryType);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionBorder);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* closing_circle: opid 761, "IOi" */
void ClosingCircle(const HObject& Region, HObject* RegionClosing,
                   const HTuple& Radius)
{
  Hproc_handle proc = HalconAPI::PreCall(761);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::Store(proc, 0, Radius);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionClosing);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* opening_circle: opid 766, "IOi" */
void OpeningCircle(const HObject& Region, HObject* RegionOpening,
                   const HTuple& Radius)
{
  Hproc_handle proc = HalconAPI::PreCall(766);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::Store(proc, 0, Radius);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionOpening);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* erosion_circle: opid 771, "IOi" */
void ErosionCircle(const HObject& Region, HObject* RegionErosion,
                   const HTuple& Radius)
{
  Hproc_handle proc = HalconAPI::PreCall(771);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::Store(proc, 0, Radius);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionErosion);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* dilation_circle: opid 777, "IOi" */
void DilationCircle(const HObject& Region, HObject* RegionDilation,
                    const HTuple& Radius)
{
  Hproc_handle proc = HalconAPI::PreCall(777);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::Store(proc, 0, Radius);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionDilation);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* decompose3: opid 1131, "IOOO" */
void Decompose3(const HObject& MultiChannelImage, HObject* Image1,
                HObject* Image2, HObject* Image3)
{
  Hproc_handle proc = HalconAPI::PreCall(1131);

  HalconAPI::Store(proc, 1, MultiChannelImage);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, Image1);
  HalconAPI::Load(proc, 2, Image2);
  HalconAPI::Load(proc, 3, Image3);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* count_channels: opid 1133, "Io" */
void CountChannels(const HObject& MultiChannelImage, HTuple* Channels)
{
  Hproc_handle proc = HalconAPI::PreCall(1133);

  HalconAPI::Store(proc, 1, MultiChannelImage);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Channels);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* access_channel: opid 1135, "IOi" */
void AccessChannel(const HObject& MultiChannelImage, HObject* Image,
                   const HTuple& Channel)
{
  Hproc_handle proc = HalconAPI::PreCall(1135);

  HalconAPI::Store(proc, 1, MultiChannelImage);
  HalconAPI::Store(proc, 0, Channel);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, Image);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* reduce_domain: opid 1146, "IIO" */
void ReduceDomain(const HObject& Image, const HObject& Region,
                  HObject* ImageReduced)
{
  Hproc_handle proc = HalconAPI::PreCall(1146);

  HalconAPI::Store(proc, 1, Image);
  HalconAPI::Store(proc, 2, Region);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ImageReduced);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* mean_image: opid 1412, "IOii" */
void MeanImage(const HObject& Image, HObject* ImageMean,
               const HTuple& MaskWidth, const HTuple& MaskHeight)
{
  Hproc_handle proc = HalconAPI::PreCall(1412);

  HalconAPI::Store(proc, 1, Image);
  HalconAPI::Store(proc, 0, MaskWidth);
  HalconAPI::Store(proc, 1, MaskHeight);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ImageMean);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* rgb1_to_gray: opid 1575, "IO" */
void Rgb1ToGray(const HObject& RGBImage, HObject* GrayImage)
{
  Hproc_handle proc = HalconAPI::PreCall(1575);

  HalconAPI::Store(proc, 1, RGBImage);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, GrayImage);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* write_image: opid 1649, "Iiii" */
void WriteImage(const HObject& Image, const HTuple& Format,
                const HTuple& FillColor, const HTuple& FileName)
{
  Hproc_handle proc = HalconAPI::PreCall(1649);

  HalconAPI::Store(proc, 1, Image);
  HalconAPI::Store(proc, 0, Format);
  HalconAPI::Store(proc, 1, FillColor);
  HalconAPI::Store(proc, 2, FileName);
  HalconAPI::CallProcedure(proc);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* read_image: opid 1652, "Oi" */
void ReadImage(HObject* Image, const HTuple& FileName)
{
  Hproc_handle proc = HalconAPI::PreCall(1652);

  HalconAPI::Store(proc, 0, FileName);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, Image);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* smallest_rectangle1: opid 1693, "Ioooo" */
void SmallestRectangle1(const HObject& Regions, HTuple* Row1, HTuple* Column1,
                        HTuple* Row2, HTuple* Column2)
{
  Hproc_handle proc = HalconAPI::PreCall(1693);

  HalconAPI::Store(proc, 1, Regions);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Row1);
  HalconAPI::Load(proc, 1, Column1);
  HalconAPI::Load(proc, 2, Row2);
  HalconAPI::Load(proc, 3, Column2);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* select_shape: opid 1697, "IOiiii" */
void SelectShape(const HObject& Regions, HObject* SelectedRegions,
                 const HTuple& Features, const HTuple& Operation,
                 const HTuple& Min, const HTuple& Max)
{
  Hproc_handle proc = HalconAPI::PreCall(1697);

  HalconAPI::Store(proc, 1, Regions);
  HalconAPI::Store(proc, 0, Features);
  HalconAPI::Store(proc, 1, Operation);
  HalconAPI::Store(proc, 2, Min);
  HalconAPI::Store(proc, 3, Max);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, SelectedRegions);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* area_center: opid 1725, "Iooo" */
void AreaCenter(const HObject& Regions, HTuple* Area, HTuple* Row, HTuple* Column)
{
  Hproc_handle proc = HalconAPI::PreCall(1725);

  HalconAPI::Store(proc, 1, Regions);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Area);
  HalconAPI::Load(proc, 1, Row);
  HalconAPI::Load(proc, 2, Column);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* gray_features: opid 1743, "IIio" */
void GrayFeatures(const HObject& Regions, const HObject& Image,
                  const HTuple& Features, HTuple* Value)
{
  Hproc_handle proc = HalconAPI::PreCall(1743);

  HalconAPI::Store(proc, 1, Regions);
  HalconAPI::Store(proc, 2, Image);
  HalconAPI::Store(proc, 0, Features);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Value);
  HalconAPI::PostCall(proc, H_MSG_OK);
}


/* affine_trans_point_2d: opid 273, "iiioo" */
void AffineTransPoint2d(const HTuple& HomMat2D, const HTuple& Px,
                        const HTuple& Py, HTuple* Qx, HTuple* Qy)
{
  Hproc_handle proc = HalconAPI::PreCall(273);

  HalconAPI::Store(proc, 0, HomMat2D);
  HalconAPI::Store(proc, 1, Px);
  HalconAPI::Store(proc, 2, Py);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Qx);
  HalconAPI::Load(proc, 1, Qy);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* hom_mat2d_rotate: opid 283, "iiiio" */
void HomMat2dRotate(const HTuple& HomMat2D, const HTuple& Phi,
                    const HTuple& Px, const HTuple& Py,
                    HTuple* HomMat2DRotate)
{
  Hproc_handle proc = HalconAPI::PreCall(283);

  HalconAPI::Store(proc, 0, HomMat2D);
  HalconAPI::Store(proc, 1, Phi);
  HalconAPI::Store(proc, 2, Px);
  HalconAPI::Store(proc, 3, Py);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, HomMat2DRotate);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* hom_mat2d_translate: opid 287, "iiio" */
void HomMat2dTranslate(const HTuple& HomMat2D, const HTuple& Tx,
                       const HTuple& Ty, HTuple* HomMat2DTranslate)
{
  Hproc_handle proc = HalconAPI::PreCall(287);

  HalconAPI::Store(proc, 0, HomMat2D);
  HalconAPI::Store(proc, 1, Tx);
  HalconAPI::Store(proc, 2, Ty);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, HomMat2DTranslate);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* hom_mat2d_identity: opid 288, "o" */
void HomMat2dIdentity(HTuple* HomMat2DIdentity)
{
  Hproc_handle proc = HalconAPI::PreCall(288);

  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, HomMat2DIdentity);
  HalconAPI::PostCall(proc, H_MSG_OK);
}




/* gen_image_proto: opid 578, "IOi" */
void GenImageProto(const HObject& Image, HObject* ImageCleared,
                   const HTuple& Grayval)
{
  Hproc_handle proc = HalconAPI::PreCall(578);

  HalconAPI::Store(proc, 1, Image);
  HalconAPI::Store(proc, 0, Grayval);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ImageCleared);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* copy_obj: opid 583, "IOii" */
void CopyObj(const HObject& Objects, HObject* ObjectsSelected,
             const HTuple& Index, const HTuple& NumObj)
{
  Hproc_handle proc = HalconAPI::PreCall(583);

  HalconAPI::Store(proc, 1, Objects);
  HalconAPI::Store(proc, 0, Index);
  HalconAPI::Store(proc, 1, NumObj);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ObjectsSelected);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* concat_obj: opid 584, "IIO" */
void ConcatObj(const HObject& Objects1, const HObject& Objects2,
               HObject* ObjectsConcat)
{
  Hproc_handle proc = HalconAPI::PreCall(584);

  HalconAPI::Store(proc, 1, Objects1);
  HalconAPI::Store(proc, 2, Objects2);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ObjectsConcat);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* select_obj: opid 587, "IOi" */
void SelectObj(const HObject& Objects, HObject* ObjectSelected,
               const HTuple& Index)
{
  Hproc_handle proc = HalconAPI::PreCall(587);

  HalconAPI::Store(proc, 1, Objects);
  HalconAPI::Store(proc, 0, Index);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ObjectSelected);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* gen_rectangle2: opid 602, "Oiiiii" */
void GenRectangle2(HObject* Rectangle, const HTuple& Row, const HTuple& Column,
                   const HTuple& Phi, const HTuple& Length1,
                   const HTuple& Length2)
{
  Hproc_handle proc = HalconAPI::PreCall(602);

  HalconAPI::Store(proc, 0, Row);
  HalconAPI::Store(proc, 1, Column);
  HalconAPI::Store(proc, 2, Phi);
  HalconAPI::Store(proc, 3, Length1);
  HalconAPI::Store(proc, 4, Length2);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, Rectangle);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* gen_image_const: opid 607, "Oiii" */
void GenImageConst(HObject* Image, const HTuple& Type, const HTuple& Width,
                   const HTuple& Height)
{
  Hproc_handle proc = HalconAPI::PreCall(607);

  HalconAPI::StoreEnc(proc, 0, Type);
  HalconAPI::Store(proc, 1, Width);
  HalconAPI::Store(proc, 2, Height);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, Image);
  HalconAPI::PostCall(proc, H_MSG_OK);
}


/* get_image_pointer3: opid 624, "Ioooooo" */
void GetImagePointer3(const HObject& ImageRGB, HTuple* PointerRed,
                      HTuple* PointerGreen, HTuple* PointerBlue, HTuple* Type,
                      HTuple* Width, HTuple* Height)
{
  Hproc_handle proc = HalconAPI::PreCall(624);

  HalconAPI::Store(proc, 1, ImageRGB);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::InitOutp(proc, 4);
  HalconAPI::InitOutp(proc, 5);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, PointerRed);
  HalconAPI::Load(proc, 1, PointerGreen);
  HalconAPI::Load(proc, 2, PointerBlue);
  HalconAPI::Load(proc, 3, Type);
  HalconAPI::Load(proc, 4, Width);
  HalconAPI::Load(proc, 5, Height);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* get_image_pointer1: opid 625, "Ioooo" */
void GetImagePointer1(const HObject& Image, HTuple* Pointer, HTuple* Type,
                      HTuple* Width, HTuple* Height)
{
  Hproc_handle proc = HalconAPI::PreCall(625);

  HalconAPI::Store(proc, 1, Image);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Pointer);
  HalconAPI::Load(proc, 1, Type);
  HalconAPI::Load(proc, 2, Width);
  HalconAPI::Load(proc, 3, Height);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* sort_region: opid 723, "IOiii" */
void SortRegion(const HObject& Regions, HObject* SortedRegions,
                const HTuple& SortMode, const HTuple& Order,
                const HTuple& RowOrCol)
{
  Hproc_handle proc = HalconAPI::PreCall(723);

  HalconAPI::Store(proc, 1, Regions);
  HalconAPI::StoreEnc(proc, 0, SortMode);
  HalconAPI::StoreEnc(proc, 1, Order);
  HalconAPI::StoreEnc(proc, 2, RowOrCol);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, SortedRegions);
  HalconAPI::PostCall(proc, H_MSG_OK);
}


/* closing_rectangle1: opid 759, "IOii" */
void ClosingRectangle1(const HObject& Region, HObject* RegionClosing,
                       const HTuple& Width, const HTuple& Height)
{
  Hproc_handle proc = HalconAPI::PreCall(759);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::Store(proc, 0, Width);
  HalconAPI::Store(proc, 1, Height);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionClosing);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* opening_rectangle1: opid 765, "IOii" */
void OpeningRectangle1(const HObject& Region, HObject* RegionOpening,
                       const HTuple& Width, const HTuple& Height)
{
  Hproc_handle proc = HalconAPI::PreCall(765);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::Store(proc, 0, Width);
  HalconAPI::Store(proc, 1, Height);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionOpening);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* erosion_rectangle1: opid 770, "IOii" */
void ErosionRectangle1(const HObject& Region, HObject* RegionErosion,
                       const HTuple& Width, const HTuple& Height)
{
  Hproc_handle proc = HalconAPI::PreCall(770);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::Store(proc, 0, Width);
  HalconAPI::Store(proc, 1, Height);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionErosion);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* dilation_rectangle1: opid 776, "IOii" */
void DilationRectangle1(const HObject& Region, HObject* RegionDilation,
                        const HTuple& Width, const HTuple& Height)
{
  Hproc_handle proc = HalconAPI::PreCall(776);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::Store(proc, 0, Width);
  HalconAPI::Store(proc, 1, Height);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionDilation);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* crop_rectangle1: opid 1140, "IOiiii" */
void CropRectangle1(const HObject& Image, HObject* ImagePart,
                    const HTuple& Row1, const HTuple& Column1,
                    const HTuple& Row2, const HTuple& Column2)
{
  Hproc_handle proc = HalconAPI::PreCall(1140);

  HalconAPI::Store(proc, 1, Image);
  HalconAPI::Store(proc, 0, Row1);
  HalconAPI::Store(proc, 1, Column1);
  HalconAPI::Store(proc, 2, Row2);
  HalconAPI::Store(proc, 3, Column2);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ImagePart);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* crop_part: opid 1141, "IOiiii" */
void CropPart(const HObject& Image, HObject* ImagePart, const HTuple& Row,
              const HTuple& Column, const HTuple& Width, const HTuple& Height)
{
  Hproc_handle proc = HalconAPI::PreCall(1141);

  HalconAPI::Store(proc, 1, Image);
  HalconAPI::Store(proc, 0, Row);
  HalconAPI::Store(proc, 1, Column);
  HalconAPI::Store(proc, 2, Width);
  HalconAPI::Store(proc, 3, Height);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ImagePart);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* change_domain: opid 1143, "IIO" */
void ChangeDomain(const HObject& Image, const HObject& NewDomain,
                  HObject* ImageNew)
{
  Hproc_handle proc = HalconAPI::PreCall(1143);

  HalconAPI::Store(proc, 1, Image);
  HalconAPI::Store(proc, 2, NewDomain);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ImageNew);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* full_domain: opid 1147, "IO" */
void FullDomain(const HObject& Image, HObject* ImageFull)
{
  Hproc_handle proc = HalconAPI::PreCall(1147);

  HalconAPI::Store(proc, 1, Image);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ImageFull);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* get_domain: opid 1148, "IO" */
void GetDomain(const HObject& Image, HObject* Domain)
{
  Hproc_handle proc = HalconAPI::PreCall(1148);

  HalconAPI::Store(proc, 1, Image);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, Domain);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* angle_lx: opid 1364, "iiiio" */
void AngleLx(const HTuple& Row1, const HTuple& Column1, const HTuple& Row2,
             const HTuple& Column2, HTuple* Angle)
{
  Hproc_handle proc = HalconAPI::PreCall(1364);

  HalconAPI::Store(proc, 0, Row1);
  HalconAPI::Store(proc, 1, Column1);
  HalconAPI::Store(proc, 2, Row2);
  HalconAPI::Store(proc, 3, Column2);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Angle);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* distance_pp: opid 1370, "iiiio" */
void DistancePp(const HTuple& Row1, const HTuple& Column1, const HTuple& Row2,
                const HTuple& Column2, HTuple* Distance)
{
  Hproc_handle proc = HalconAPI::PreCall(1370);

  HalconAPI::Store(proc, 0, Row1);
  HalconAPI::Store(proc, 1, Column1);
  HalconAPI::Store(proc, 2, Row2);
  HalconAPI::Store(proc, 3, Column2);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Distance);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* convert_image_type: opid 1465, "IOi" */
void ConvertImageType(const HObject& Image, HObject* ImageConverted,
                      const HTuple& NewType)
{
  Hproc_handle proc = HalconAPI::PreCall(1465);

  HalconAPI::Store(proc, 1, Image);
  HalconAPI::StoreEnc(proc, 0, NewType);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ImageConverted);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* sobel_amp: opid 1554, "IOii" */
void SobelAmp(const HObject& Image, HObject* EdgeAmplitude,
              const HTuple& FilterType, const HTuple& Size)
{
  Hproc_handle proc = HalconAPI::PreCall(1554);

  HalconAPI::Store(proc, 1, Image);
  HalconAPI::StoreEnc(proc, 0, FilterType);
  HalconAPI::Store(proc, 1, Size);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, EdgeAmplitude);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* sub_image: opid 1600, "IIOii" */
void SubImage(const HObject& ImageMinuend, const HObject& ImageSubtrahend,
              HObject* ImageSub, const HTuple& Mult, const HTuple& Add)
{
  Hproc_handle proc = HalconAPI::PreCall(1600);

  HalconAPI::Store(proc, 1, ImageMinuend);
  HalconAPI::Store(proc, 2, ImageSubtrahend);
  HalconAPI::Store(proc, 0, Mult);
  HalconAPI::Store(proc, 1, Add);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ImageSub);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* scale_image: opid 1601, "IOii" */
void ScaleImage(const HObject& Image, HObject* ImageScaled,
                const HTuple& Mult, const HTuple& Add)
{
  Hproc_handle proc = HalconAPI::PreCall(1601);

  HalconAPI::Store(proc, 1, Image);
  HalconAPI::Store(proc, 0, Mult);
  HalconAPI::Store(proc, 1, Add);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ImageScaled);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* div_image: opid 1602, "IIOii" */
void DivImage(const HObject& Image1, const HObject& Image2,
              HObject* ImageResult, const HTuple& Mult, const HTuple& Add)
{
  Hproc_handle proc = HalconAPI::PreCall(1602);

  HalconAPI::Store(proc, 1, Image1);
  HalconAPI::Store(proc, 2, Image2);
  HalconAPI::Store(proc, 0, Mult);
  HalconAPI::Store(proc, 1, Add);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ImageResult);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* mult_image: opid 1603, "IIOii" */
void MultImage(const HObject& Image1, const HObject& Image2,
               HObject* ImageResult, const HTuple& Mult, const HTuple& Add)
{
  Hproc_handle proc = HalconAPI::PreCall(1603);

  HalconAPI::Store(proc, 1, Image1);
  HalconAPI::Store(proc, 2, Image2);
  HalconAPI::Store(proc, 0, Mult);
  HalconAPI::Store(proc, 1, Add);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ImageResult);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* add_image: opid 1604, "IIOii" */
void AddImage(const HObject& Image1, const HObject& Image2,
              HObject* ImageResult, const HTuple& Mult, const HTuple& Add)
{
  Hproc_handle proc = HalconAPI::PreCall(1604);

  HalconAPI::Store(proc, 1, Image1);
  HalconAPI::Store(proc, 2, Image2);
  HalconAPI::Store(proc, 0, Mult);
  HalconAPI::Store(proc, 1, Add);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ImageResult);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* abs_image: opid 1605, "IO" */
void AbsImage(const HObject& Image, HObject* ImageAbs)
{
  Hproc_handle proc = HalconAPI::PreCall(1605);

  HalconAPI::Store(proc, 1, Image);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ImageAbs);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* invert_image: opid 1608, "IO" */
void InvertImage(const HObject& Image, HObject* ImageInvert)
{
  Hproc_handle proc = HalconAPI::PreCall(1608);

  HalconAPI::Store(proc, 1, Image);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ImageInvert);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* affine_trans_image: opid 1617, "IOiii" */
void AffineTransImage(const HObject& Image, HObject* ImageAffineTrans,
                      const HTuple& HomMat2D, const HTuple& Interpolation,
                      const HTuple& AdaptImageSize)
{
  Hproc_handle proc = HalconAPI::PreCall(1617);

  HalconAPI::Store(proc, 1, Image);
  HalconAPI::Store(proc, 0, HomMat2D);
  HalconAPI::StoreEnc(proc, 1, Interpolation);
  HalconAPI::Store(proc, 2, AdaptImageSize);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ImageAffineTrans);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* region_features: opid 1696, "Iio" */
void RegionFeatures(const HObject& Regions, const HTuple& Features,
                    HTuple* Value)
{
  Hproc_handle proc = HalconAPI::PreCall(1696);

  HalconAPI::Store(proc, 1, Regions);
  HalconAPI::StoreEnc(proc, 0, Features);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Value);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* min_max_gray: opid 1745, "IIiooo" */
void MinMaxGray(const HObject& Regions, const HObject& Image,
                const HTuple& Percent, HTuple* Min, HTuple* Max, HTuple* Range)
{
  Hproc_handle proc = HalconAPI::PreCall(1745);

  HalconAPI::Store(proc, 1, Regions);
  HalconAPI::Store(proc, 2, Image);
  HalconAPI::Store(proc, 0, Percent);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Min);
  HalconAPI::Load(proc, 1, Max);
  HalconAPI::Load(proc, 2, Range);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* intensity: opid 1746, "IIoo" */
void Intensity(const HObject& Regions, const HObject& Image, HTuple* Mean,
               HTuple* Deviation)
{
  Hproc_handle proc = HalconAPI::PreCall(1746);

  HalconAPI::Store(proc, 1, Regions);
  HalconAPI::Store(proc, 2, Image);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Mean);
  HalconAPI::Load(proc, 1, Deviation);
  HalconAPI::PostCall(proc, H_MSG_OK);
}


/* mirror_region: opid 489, "IOii" */
void MirrorRegion(const HObject& Region, HObject* RegionMirror,
                  const HTuple& Mode, const HTuple& WidthHeight)
{
  Hproc_handle proc = HalconAPI::PreCall(489);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::StoreEnc(proc, 0, Mode);
  HalconAPI::Store(proc, 1, WidthHeight);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionMirror);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* zoom_region: opid 490, "IOii" */
void ZoomRegion(const HObject& Region, HObject* RegionZoom,
                const HTuple& ScaleWidth, const HTuple& ScaleHeight)
{
  Hproc_handle proc = HalconAPI::PreCall(490);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::Store(proc, 0, ScaleWidth);
  HalconAPI::Store(proc, 1, ScaleHeight);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionZoom);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* transpose_region: opid 739, "IOii" */
void TransposeRegion(const HObject& Region, HObject* Transposed,
                     const HTuple& Row, const HTuple& Column)
{
  Hproc_handle proc = HalconAPI::PreCall(739);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::Store(proc, 0, Row);
  HalconAPI::Store(proc, 1, Column);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, Transposed);
  HalconAPI::PostCall(proc, H_MSG_OK);
}


/* gen_ellipse: opid 609, "Oiiiii" */
void GenEllipse(HObject* Ellipse, const HTuple& Row, const HTuple& Column,
                const HTuple& Phi, const HTuple& Radius1,
                const HTuple& Radius2)
{
  Hproc_handle proc = HalconAPI::PreCall(609);

  HalconAPI::Store(proc, 0, Row);
  HalconAPI::Store(proc, 1, Column);
  HalconAPI::Store(proc, 2, Phi);
  HalconAPI::Store(proc, 3, Radius1);
  HalconAPI::Store(proc, 4, Radius2);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, Ellipse);
  HalconAPI::PostCall(proc, H_MSG_OK);
}


/* affine_trans_region: opid 488, "IOii" */
void AffineTransRegion(const HObject& Region, HObject* RegionAffineTrans,
                       const HTuple& HomMat2D, const HTuple& Interpolate)
{
  Hproc_handle proc = HalconAPI::PreCall(488);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::Store(proc, 0, HomMat2D);
  HalconAPI::StoreEnc(proc, 1, Interpolate);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionAffineTrans);
  HalconAPI::PostCall(proc, H_MSG_OK);
}


/* gray_opening_rect: opid 1459, "IOii" */
void GrayOpeningRect(const HObject& Image, HObject* ImageOpening,
                     const HTuple& MaskHeight, const HTuple& MaskWidth)
{
  Hproc_handle proc = HalconAPI::PreCall(1459);

  HalconAPI::Store(proc, 1, Image);
  HalconAPI::Store(proc, 0, MaskHeight);
  HalconAPI::Store(proc, 1, MaskWidth);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ImageOpening);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* gray_closing_rect: opid 1458, "IOii" */
void GrayClosingRect(const HObject& Image, HObject* ImageClosing,
                     const HTuple& MaskHeight, const HTuple& MaskWidth)
{
  Hproc_handle proc = HalconAPI::PreCall(1458);

  HalconAPI::Store(proc, 1, Image);
  HalconAPI::Store(proc, 0, MaskHeight);
  HalconAPI::Store(proc, 1, MaskWidth);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ImageClosing);
  HalconAPI::PostCall(proc, H_MSG_OK);
}


/* paint_region: opid 576, "IIOii" */
void PaintRegion(const HObject& Region, const HObject& Image,
                 HObject* ImageResult, const HTuple& Grayval,
                 const HTuple& Type)
{
  Hproc_handle proc = HalconAPI::PreCall(576);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::Store(proc, 2, Image);
  HalconAPI::Store(proc, 0, Grayval);
  HalconAPI::Store(proc, 1, Type);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, ImageResult);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* gen_checker_region: opid 612, "Oiiii" */
void GenCheckerRegion(HObject* RegionChecker, const HTuple& WidthRegion,
                      const HTuple& HeightRegion, const HTuple& WidthPattern,
                      const HTuple& HeightPattern)
{
  Hproc_handle proc = HalconAPI::PreCall(612);

  HalconAPI::Store(proc, 0, WidthRegion);
  HalconAPI::Store(proc, 1, HeightRegion);
  HalconAPI::Store(proc, 2, WidthPattern);
  HalconAPI::Store(proc, 3, HeightPattern);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionChecker);
  HalconAPI::PostCall(proc, H_MSG_OK);
}


/* fill_up_shape: opid 496, "IOiii" */
void FillUpShape(const HObject& Region, HObject* RegionFillUp,
                 const HTuple& Feature, const HTuple& AreaMin,
                 const HTuple& AreaMax)
{
  Hproc_handle proc = HalconAPI::PreCall(496);

  HalconAPI::Store(proc, 1, Region);
  HalconAPI::Store(proc, 0, Feature);
  HalconAPI::Store(proc, 1, AreaMin);
  HalconAPI::Store(proc, 2, AreaMax);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, RegionFillUp);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

} /* namespace HalconCpp */
