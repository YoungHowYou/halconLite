/*****************************************************************************
 * cpp_img_methods.cpp -- machine generated HObject/HRegion/HImage member
 * bodies forwarding to their operators (the implicit *this is object
 * input 1).  See cpp_tuple_methods.cpp for the HTuple batch.
 ****************************************************************************/

#include "halconcpp/HalconCpp.h"
#include "halconcpp/HalconAPI.h"

namespace HalconCpp {
/* getobjclass: opid 594, "Io" */
HTuple HObject::GetObjClass() const
{
  Hproc_handle proc = HalconAPI::PreCall(594);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* union2: opid 482, "IIO" */
HRegion HRegion::Union2(const HRegion& Region2) const
{
  Hproc_handle proc = HalconAPI::PreCall(482);
  HRegion    out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Region2);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* union1: opid 483, "IO" */
HRegion HRegion::Union1() const
{
  Hproc_handle proc = HalconAPI::PreCall(483);
  HRegion    out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* intersection: opid 493, "IIO" */
HRegion HRegion::Intersection(const HRegion& Region2) const
{
  Hproc_handle proc = HalconAPI::PreCall(493);
  HRegion    out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Region2);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* fillup: opid 495, "IO" */
HRegion HRegion::FillUp() const
{
  Hproc_handle proc = HalconAPI::PreCall(495);
  HRegion    out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* difference: opid 503, "IIO" */
HRegion HRegion::Difference(const HRegion& Sub) const
{
  Hproc_handle proc = HalconAPI::PreCall(503);
  HRegion    out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Sub);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* complement: opid 504, "IO" */
HRegion HRegion::Complement() const
{
  Hproc_handle proc = HalconAPI::PreCall(504);
  HRegion    out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* overpaintregion: opid 577, "IIii" */
void HRegion::OverpaintRegion(const HImage& Image, const HTuple& Grayval, const HString& Type) const
{
  Hproc_handle proc = HalconAPI::PreCall(577);

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Image);
  HalconAPI::Store(proc, 0, Grayval);
  HalconAPI::StoreEnc(proc, 1, Type);
  HalconAPI::CallProcedure(proc);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* getregionpoints: opid 633, "Ioo" */
void HRegion::GetRegionPoints(HTuple* Rows, HTuple* Columns) const
{
  Hproc_handle proc = HalconAPI::PreCall(633);

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Rows);
  HalconAPI::Load(proc, 1, Columns);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* bottomhat: opid 753, "IIO" */
HRegion HRegion::BottomHat(const HRegion& StructElement) const
{
  Hproc_handle proc = HalconAPI::PreCall(753);
  HRegion    out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, StructElement);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* tophat: opid 754, "IIO" */
HRegion HRegion::TopHat(const HRegion& StructElement) const
{
  Hproc_handle proc = HalconAPI::PreCall(754);
  HRegion    out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, StructElement);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* closing: opid 762, "IIO" */
HRegion HRegion::Closing(const HRegion& StructElement) const
{
  Hproc_handle proc = HalconAPI::PreCall(762);
  HRegion    out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, StructElement);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* opening: opid 767, "IIO" */
HRegion HRegion::Opening(const HRegion& StructElement) const
{
  Hproc_handle proc = HalconAPI::PreCall(767);
  HRegion    out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, StructElement);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* momentsregioncentralinvar: opid 1688, "Ioooo" */
HTuple HRegion::MomentsRegionCentralInvar(HTuple* PSI2, HTuple* PSI3, HTuple* PSI4) const
{
  Hproc_handle proc = HalconAPI::PreCall(1688);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, PSI2);
  HalconAPI::Load(proc, 1, PSI3);
  HalconAPI::Load(proc, 2, PSI4);
  HalconAPI::Load(proc, 3, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* momentsregioncentralinvar: opid 1688, "Ioooo" */
double HRegion::MomentsRegionCentralInvar(double* PSI2, double* PSI3, double* PSI4) const
{
  Hproc_handle proc = HalconAPI::PreCall(1688);
  double     dout = 0.0;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, PSI2);
  HalconAPI::Load(proc, 1, PSI3);
  HalconAPI::Load(proc, 2, PSI4);
  HalconAPI::Load(proc, 3, &dout);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return dout;
}

/* momentsregioncentral: opid 1689, "Ioooo" */
HTuple HRegion::MomentsRegionCentral(HTuple* I2, HTuple* I3, HTuple* I4) const
{
  Hproc_handle proc = HalconAPI::PreCall(1689);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, I2);
  HalconAPI::Load(proc, 1, I3);
  HalconAPI::Load(proc, 2, I4);
  HalconAPI::Load(proc, 3, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* momentsregioncentral: opid 1689, "Ioooo" */
double HRegion::MomentsRegionCentral(double* I2, double* I3, double* I4) const
{
  Hproc_handle proc = HalconAPI::PreCall(1689);
  double     dout = 0.0;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, I2);
  HalconAPI::Load(proc, 1, I3);
  HalconAPI::Load(proc, 2, I4);
  HalconAPI::Load(proc, 3, &dout);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return dout;
}

/* smallestrectangle2: opid 1692, "Iooooo" */
void HRegion::SmallestRectangle2(HTuple* Row, HTuple* Column, HTuple* Phi, HTuple* Length1, HTuple* Length2) const
{
  Hproc_handle proc = HalconAPI::PreCall(1692);

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::InitOutp(proc, 4);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Row);
  HalconAPI::Load(proc, 1, Column);
  HalconAPI::Load(proc, 2, Phi);
  HalconAPI::Load(proc, 3, Length1);
  HalconAPI::Load(proc, 4, Length2);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* smallestrectangle2: opid 1692, "Iooooo" */
void HRegion::SmallestRectangle2(double* Row, double* Column, double* Phi, double* Length1, double* Length2) const
{
  Hproc_handle proc = HalconAPI::PreCall(1692);

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::InitOutp(proc, 4);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Row);
  HalconAPI::Load(proc, 1, Column);
  HalconAPI::Load(proc, 2, Phi);
  HalconAPI::Load(proc, 3, Length1);
  HalconAPI::Load(proc, 4, Length2);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* smallestrectangle1: opid 1693, "Ioooo" */
void HRegion::SmallestRectangle1(HTuple* Row1, HTuple* Column1, HTuple* Row2, HTuple* Column2) const
{
  Hproc_handle proc = HalconAPI::PreCall(1693);

  HalconAPI::Store(proc, 1, *this);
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

/* smallestrectangle1: opid 1693, "Ioooo" */
void HRegion::SmallestRectangle1(Hlong* Row1, Hlong* Column1, Hlong* Row2, Hlong* Column2) const
{
  Hproc_handle proc = HalconAPI::PreCall(1693);

  HalconAPI::Store(proc, 1, *this);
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

/* smallestcircle: opid 1694, "Iooo" */
void HRegion::SmallestCircle(HTuple* Row, HTuple* Column, HTuple* Radius) const
{
  Hproc_handle proc = HalconAPI::PreCall(1694);

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Row);
  HalconAPI::Load(proc, 1, Column);
  HalconAPI::Load(proc, 2, Radius);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* smallestcircle: opid 1694, "Iooo" */
void HRegion::SmallestCircle(double* Row, double* Column, double* Radius) const
{
  Hproc_handle proc = HalconAPI::PreCall(1694);

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Row);
  HalconAPI::Load(proc, 1, Column);
  HalconAPI::Load(proc, 2, Radius);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* regionfeatures: opid 1696, "Iio" */
HTuple HRegion::RegionFeatures(const HTuple& Features) const
{
  Hproc_handle proc = HalconAPI::PreCall(1696);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 0, Features);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* regionfeatures: opid 1696, "Iio" */
double HRegion::RegionFeatures(const HString& Features) const
{
  Hproc_handle proc = HalconAPI::PreCall(1696);
  double     dout = 0.0;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::StoreEnc(proc, 0, Features);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &dout);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return dout;
}

/* diameterregion: opid 1705, "Iooooo" */
void HRegion::DiameterRegion(HTuple* Row1, HTuple* Column1, HTuple* Row2, HTuple* Column2, HTuple* Diameter) const
{
  Hproc_handle proc = HalconAPI::PreCall(1705);

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::InitOutp(proc, 4);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Row1);
  HalconAPI::Load(proc, 1, Column1);
  HalconAPI::Load(proc, 2, Row2);
  HalconAPI::Load(proc, 3, Column2);
  HalconAPI::Load(proc, 4, Diameter);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* diameterregion: opid 1705, "Iooooo" */
void HRegion::DiameterRegion(Hlong* Row1, Hlong* Column1, Hlong* Row2, Hlong* Column2, double* Diameter) const
{
  Hproc_handle proc = HalconAPI::PreCall(1705);

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::InitOutp(proc, 4);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Row1);
  HalconAPI::Load(proc, 1, Column1);
  HalconAPI::Load(proc, 2, Row2);
  HalconAPI::Load(proc, 3, Column2);
  HalconAPI::Load(proc, 4, Diameter);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* testregionpoint: opid 1706, "Iiio" */
Hlong HRegion::TestRegionPoint(const HTuple& Row, const HTuple& Column) const
{
  Hproc_handle proc = HalconAPI::PreCall(1706);
  Hlong      lout = 0;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 0, Row);
  HalconAPI::Store(proc, 1, Column);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &lout);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return lout;
}

/* eccentricity: opid 1712, "Iooo" */
HTuple HRegion::Eccentricity(HTuple* Bulkiness, HTuple* StructureFactor) const
{
  Hproc_handle proc = HalconAPI::PreCall(1712);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Bulkiness);
  HalconAPI::Load(proc, 1, StructureFactor);
  HalconAPI::Load(proc, 2, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* eccentricity: opid 1712, "Iooo" */
double HRegion::Eccentricity(double* Bulkiness, double* StructureFactor) const
{
  Hproc_handle proc = HalconAPI::PreCall(1712);
  double     dout = 0.0;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Bulkiness);
  HalconAPI::Load(proc, 1, StructureFactor);
  HalconAPI::Load(proc, 2, &dout);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return dout;
}

/* eulernumber: opid 1713, "Io" */
HTuple HRegion::EulerNumber() const
{
  Hproc_handle proc = HalconAPI::PreCall(1713);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* orientationregion: opid 1714, "Io" */
HTuple HRegion::OrientationRegion() const
{
  Hproc_handle proc = HalconAPI::PreCall(1714);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* ellipticaxis: opid 1715, "Iooo" */
HTuple HRegion::EllipticAxis(HTuple* Rb, HTuple* Phi) const
{
  Hproc_handle proc = HalconAPI::PreCall(1715);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Rb);
  HalconAPI::Load(proc, 1, Phi);
  HalconAPI::Load(proc, 2, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* ellipticaxis: opid 1715, "Iooo" */
double HRegion::EllipticAxis(double* Rb, double* Phi) const
{
  Hproc_handle proc = HalconAPI::PreCall(1715);
  double     dout = 0.0;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Rb);
  HalconAPI::Load(proc, 1, Phi);
  HalconAPI::Load(proc, 2, &dout);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return dout;
}

/* convexity: opid 1718, "Io" */
HTuple HRegion::Convexity() const
{
  Hproc_handle proc = HalconAPI::PreCall(1718);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* contlength: opid 1719, "Io" */
HTuple HRegion::Contlength() const
{
  Hproc_handle proc = HalconAPI::PreCall(1719);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* connectandholes: opid 1720, "Ioo" */
HTuple HRegion::ConnectAndHoles(HTuple* NumHoles) const
{
  Hproc_handle proc = HalconAPI::PreCall(1720);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, NumHoles);
  HalconAPI::Load(proc, 1, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* connectandholes: opid 1720, "Ioo" */
Hlong HRegion::ConnectAndHoles(Hlong* NumHoles) const
{
  Hproc_handle proc = HalconAPI::PreCall(1720);
  Hlong      lout = 0;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, NumHoles);
  HalconAPI::Load(proc, 1, &lout);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return lout;
}

/* rectangularity: opid 1721, "Io" */
HTuple HRegion::Rectangularity() const
{
  Hproc_handle proc = HalconAPI::PreCall(1721);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* compactness: opid 1722, "Io" */
HTuple HRegion::Compactness() const
{
  Hproc_handle proc = HalconAPI::PreCall(1722);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* circularity: opid 1723, "Io" */
HTuple HRegion::Circularity() const
{
  Hproc_handle proc = HalconAPI::PreCall(1723);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* areaholes: opid 1724, "Io" */
HTuple HRegion::AreaHoles() const
{
  Hproc_handle proc = HalconAPI::PreCall(1724);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* areacenter: opid 1725, "Iooo" */
Hlong HRegion::AreaCenter(double* Row, double* Column) const
{
  Hproc_handle proc = HalconAPI::PreCall(1725);
  Hlong      lout = 0;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Row);
  HalconAPI::Load(proc, 1, Column);
  HalconAPI::Load(proc, 2, &lout);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return lout;
}

/* roundness: opid 1727, "Ioooo" */
HTuple HRegion::Roundness(HTuple* Sigma, HTuple* Roundness, HTuple* Sides) const
{
  Hproc_handle proc = HalconAPI::PreCall(1727);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Sigma);
  HalconAPI::Load(proc, 1, Roundness);
  HalconAPI::Load(proc, 2, Sides);
  HalconAPI::Load(proc, 3, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* roundness: opid 1727, "Ioooo" */
double HRegion::Roundness(double* Sigma, double* Roundness, double* Sides) const
{
  Hproc_handle proc = HalconAPI::PreCall(1727);
  double     dout = 0.0;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Sigma);
  HalconAPI::Load(proc, 1, Roundness);
  HalconAPI::Load(proc, 2, Sides);
  HalconAPI::Load(proc, 3, &dout);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return dout;
}

/* innerrectangle1: opid 1728, "Ioooo" */
void HRegion::InnerRectangle1(HTuple* Row1, HTuple* Column1, HTuple* Row2, HTuple* Column2) const
{
  Hproc_handle proc = HalconAPI::PreCall(1728);

  HalconAPI::Store(proc, 1, *this);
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

/* innerrectangle1: opid 1728, "Ioooo" */
void HRegion::InnerRectangle1(Hlong* Row1, Hlong* Column1, Hlong* Row2, Hlong* Column2) const
{
  Hproc_handle proc = HalconAPI::PreCall(1728);

  HalconAPI::Store(proc, 1, *this);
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

/* innercircle: opid 1729, "Iooo" */
void HRegion::InnerCircle(HTuple* Row, HTuple* Column, HTuple* Radius) const
{
  Hproc_handle proc = HalconAPI::PreCall(1729);

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Row);
  HalconAPI::Load(proc, 1, Column);
  HalconAPI::Load(proc, 2, Radius);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* innercircle: opid 1729, "Iooo" */
void HRegion::InnerCircle(double* Row, double* Column, double* Radius) const
{
  Hproc_handle proc = HalconAPI::PreCall(1729);

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Row);
  HalconAPI::Load(proc, 1, Column);
  HalconAPI::Load(proc, 2, Radius);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* grayfeatures: opid 1743, "IIio" */
HTuple HRegion::GrayFeatures(const HImage& Image, const HTuple& Features) const
{
  Hproc_handle proc = HalconAPI::PreCall(1743);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Image);
  HalconAPI::Store(proc, 0, Features);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* grayfeatures: opid 1743, "IIio" */
double HRegion::GrayFeatures(const HImage& Image, const HString& Features) const
{
  Hproc_handle proc = HalconAPI::PreCall(1743);
  double     dout = 0.0;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Image);
  HalconAPI::StoreEnc(proc, 0, Features);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &dout);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return dout;
}

/* minmaxgray: opid 1745, "IIiooo" */
void HRegion::MinMaxGray(const HImage& Image, const HTuple& Percent, HTuple* Min, HTuple* Max, HTuple* Range) const
{
  Hproc_handle proc = HalconAPI::PreCall(1745);

  HalconAPI::Store(proc, 1, *this);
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
HTuple HRegion::Intensity(const HImage& Image, HTuple* Deviation) const
{
  Hproc_handle proc = HalconAPI::PreCall(1746);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Image);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Deviation);
  HalconAPI::Load(proc, 1, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* intensity: opid 1746, "IIoo" */
double HRegion::Intensity(const HImage& Image, double* Deviation) const
{
  Hproc_handle proc = HalconAPI::PreCall(1746);
  double     dout = 0.0;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Image);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Deviation);
  HalconAPI::Load(proc, 1, &dout);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return dout;
}

/* grayhisto: opid 1750, "IIoo" */
HTuple HRegion::GrayHisto(const HImage& Image, HTuple* RelativeHisto) const
{
  Hproc_handle proc = HalconAPI::PreCall(1750);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Image);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, RelativeHisto);
  HalconAPI::Load(proc, 1, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* momentsgrayplane: opid 1755, "IIooooo" */
void HRegion::MomentsGrayPlane(const HImage& Image, HTuple* MRow, HTuple* MCol, HTuple* Alpha, HTuple* Beta, HTuple* Mean) const
{
  Hproc_handle proc = HalconAPI::PreCall(1755);

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Image);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::InitOutp(proc, 4);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, MRow);
  HalconAPI::Load(proc, 1, MCol);
  HalconAPI::Load(proc, 2, Alpha);
  HalconAPI::Load(proc, 3, Beta);
  HalconAPI::Load(proc, 4, Mean);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* momentsgrayplane: opid 1755, "IIooooo" */
void HRegion::MomentsGrayPlane(const HImage& Image, double* MRow, double* MCol, double* Alpha, double* Beta, double* Mean) const
{
  Hproc_handle proc = HalconAPI::PreCall(1755);

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Image);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::InitOutp(proc, 4);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, MRow);
  HalconAPI::Load(proc, 1, MCol);
  HalconAPI::Load(proc, 2, Alpha);
  HalconAPI::Load(proc, 3, Beta);
  HalconAPI::Load(proc, 4, Mean);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* ellipticaxisgray: opid 1757, "IIooo" */
HTuple HRegion::EllipticAxisGray(const HImage& Image, HTuple* Rb, HTuple* Phi) const
{
  Hproc_handle proc = HalconAPI::PreCall(1757);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Image);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Rb);
  HalconAPI::Load(proc, 1, Phi);
  HalconAPI::Load(proc, 2, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* ellipticaxisgray: opid 1757, "IIooo" */
double HRegion::EllipticAxisGray(const HImage& Image, double* Rb, double* Phi) const
{
  Hproc_handle proc = HalconAPI::PreCall(1757);
  double     dout = 0.0;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Image);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Rb);
  HalconAPI::Load(proc, 1, Phi);
  HalconAPI::Load(proc, 2, &dout);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return dout;
}

/* areacentergray: opid 1758, "IIooo" */
HTuple HRegion::AreaCenterGray(const HImage& Image, HTuple* Row, HTuple* Column) const
{
  Hproc_handle proc = HalconAPI::PreCall(1758);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Image);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Row);
  HalconAPI::Load(proc, 1, Column);
  HalconAPI::Load(proc, 2, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* areacentergray: opid 1758, "IIooo" */
double HRegion::AreaCenterGray(const HImage& Image, double* Row, double* Column) const
{
  Hproc_handle proc = HalconAPI::PreCall(1758);
  double     dout = 0.0;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Image);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Row);
  HalconAPI::Load(proc, 1, Column);
  HalconAPI::Load(proc, 2, &dout);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return dout;
}

/* heightwidthratio: opid 2113, "Iooo" */
HTuple HRegion::HeightWidthRatio(HTuple* Width, HTuple* Ratio) const
{
  Hproc_handle proc = HalconAPI::PreCall(2113);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Width);
  HalconAPI::Load(proc, 1, Ratio);
  HalconAPI::Load(proc, 2, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* heightwidthratio: opid 2113, "Iooo" */
Hlong HRegion::HeightWidthRatio(Hlong* Width, double* Ratio) const
{
  Hproc_handle proc = HalconAPI::PreCall(2113);
  Hlong      lout = 0;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Width);
  HalconAPI::Load(proc, 1, Ratio);
  HalconAPI::Load(proc, 2, &lout);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return lout;
}

/* overpaintregion: opid 577, "IIii" */
void HImage::OverpaintRegion(const HRegion& Region, const HTuple& Grayval, const HString& Type) const
{
  Hproc_handle proc = HalconAPI::PreCall(577);

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Region);
  HalconAPI::Store(proc, 0, Grayval);
  HalconAPI::StoreEnc(proc, 1, Type);
  HalconAPI::CallProcedure(proc);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* copyimage: opid 586, "IO" */
HImage HImage::CopyImage() const
{
  Hproc_handle proc = HalconAPI::PreCall(586);
  HImage     out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* getimagepointer3: opid 624, "Ioooooo" */
void HImage::GetImagePointer3(HTuple* PointerRed, HTuple* PointerGreen, HTuple* PointerBlue, HTuple* Type, HTuple* Width, HTuple* Height) const
{
  Hproc_handle proc = HalconAPI::PreCall(624);

  HalconAPI::Store(proc, 1, *this);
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

/* getimagepointer1: opid 625, "Ioooo" */
HTuple HImage::GetImagePointer1(HTuple* Type, HTuple* Width, HTuple* Height) const
{
  Hproc_handle proc = HalconAPI::PreCall(625);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Type);
  HalconAPI::Load(proc, 1, Width);
  HalconAPI::Load(proc, 2, Height);
  HalconAPI::Load(proc, 3, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* getimagetype: opid 626, "Io" */
HTuple HImage::GetImageType() const
{
  Hproc_handle proc = HalconAPI::PreCall(626);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* getimagesize: opid 627, "Ioo" */
void HImage::GetImageSize(Hlong* Width, Hlong* Height) const
{
  Hproc_handle proc = HalconAPI::PreCall(627);

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Width);
  HalconAPI::Load(proc, 1, Height);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* getimagetime: opid 628, "Ioooooooo" */
Hlong HImage::GetImageTime(Hlong* Second, Hlong* Minute, Hlong* Hour, Hlong* Day, Hlong* YDay, Hlong* Month, Hlong* Year) const
{
  Hproc_handle proc = HalconAPI::PreCall(628);
  Hlong      lout = 0;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::InitOutp(proc, 4);
  HalconAPI::InitOutp(proc, 5);
  HalconAPI::InitOutp(proc, 6);
  HalconAPI::InitOutp(proc, 7);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Second);
  HalconAPI::Load(proc, 1, Minute);
  HalconAPI::Load(proc, 2, Hour);
  HalconAPI::Load(proc, 3, Day);
  HalconAPI::Load(proc, 4, YDay);
  HalconAPI::Load(proc, 5, Month);
  HalconAPI::Load(proc, 6, Year);
  HalconAPI::Load(proc, 7, &lout);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return lout;
}

/* grayclosing: opid 782, "IIO" */
HImage HImage::GrayClosing(const HImage& SE) const
{
  Hproc_handle proc = HalconAPI::PreCall(782);
  HImage     out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, SE);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* grayopening: opid 783, "IIO" */
HImage HImage::GrayOpening(const HImage& SE) const
{
  Hproc_handle proc = HalconAPI::PreCall(783);
  HImage     out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, SE);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* decompose3: opid 1131, "IOOO" */
HImage HImage::Decompose3(HImage* Image2, HImage* Image3) const
{
  Hproc_handle proc = HalconAPI::PreCall(1131);
  HImage     out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, Image2);
  HalconAPI::Load(proc, 2, Image3);
  HalconAPI::Load(proc, 3, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* countchannels: opid 1133, "Io" */
HTuple HImage::CountChannels() const
{
  Hproc_handle proc = HalconAPI::PreCall(1133);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* changedomain: opid 1143, "IIO" */
HImage HImage::ChangeDomain(const HRegion& NewDomain) const
{
  Hproc_handle proc = HalconAPI::PreCall(1143);
  HImage     out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, NewDomain);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* reducedomain: opid 1146, "IIO" */
HImage HImage::ReduceDomain(const HRegion& Region) const
{
  Hproc_handle proc = HalconAPI::PreCall(1146);
  HImage     out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Region);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* fulldomain: opid 1147, "IO" */
HImage HImage::FullDomain() const
{
  Hproc_handle proc = HalconAPI::PreCall(1147);
  HImage     out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* getdomain: opid 1148, "IO" */
HRegion HImage::GetDomain() const
{
  Hproc_handle proc = HalconAPI::PreCall(1148);
  HRegion    out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* rgb1togray: opid 1575, "IO" */
HImage HImage::Rgb1ToGray() const
{
  Hproc_handle proc = HalconAPI::PreCall(1575);
  HImage     out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* absimage: opid 1605, "IO" */
HImage HImage::AbsImage() const
{
  Hproc_handle proc = HalconAPI::PreCall(1605);
  HImage     out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* invertimage: opid 1608, "IO" */
HImage HImage::InvertImage() const
{
  Hproc_handle proc = HalconAPI::PreCall(1608);
  HImage     out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* writeimage: opid 1649, "Iiii" */
void HImage::WriteImage(const HString& Format, const HTuple& FillColor, const HTuple& FileName) const
{
  Hproc_handle proc = HalconAPI::PreCall(1649);

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::StoreEnc(proc, 0, Format);
  HalconAPI::Store(proc, 1, FillColor);
  HalconAPI::Store(proc, 2, FileName);
  HalconAPI::CallProcedure(proc);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* minmaxgray: opid 1745, "IIiooo" */
void HImage::MinMaxGray(const HRegion& Regions, const HTuple& Percent, HTuple* Min, HTuple* Max, HTuple* Range) const
{
  Hproc_handle proc = HalconAPI::PreCall(1745);

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Regions);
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
HTuple HImage::Intensity(const HRegion& Regions, HTuple* Deviation) const
{
  Hproc_handle proc = HalconAPI::PreCall(1746);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Regions);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Deviation);
  HalconAPI::Load(proc, 1, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* intensity: opid 1746, "IIoo" */
double HImage::Intensity(const HRegion& Regions, double* Deviation) const
{
  Hproc_handle proc = HalconAPI::PreCall(1746);
  double     dout = 0.0;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Regions);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Deviation);
  HalconAPI::Load(proc, 1, &dout);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return dout;
}

/* grayhisto: opid 1750, "IIoo" */
HTuple HImage::GrayHisto(const HRegion& Region, HTuple* RelativeHisto) const
{
  Hproc_handle proc = HalconAPI::PreCall(1750);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Region);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, RelativeHisto);
  HalconAPI::Load(proc, 1, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* momentsgrayplane: opid 1755, "IIooooo" */
void HImage::MomentsGrayPlane(const HRegion& Regions, HTuple* MRow, HTuple* MCol, HTuple* Alpha, HTuple* Beta, HTuple* Mean) const
{
  Hproc_handle proc = HalconAPI::PreCall(1755);

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Regions);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::InitOutp(proc, 4);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, MRow);
  HalconAPI::Load(proc, 1, MCol);
  HalconAPI::Load(proc, 2, Alpha);
  HalconAPI::Load(proc, 3, Beta);
  HalconAPI::Load(proc, 4, Mean);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* momentsgrayplane: opid 1755, "IIooooo" */
void HImage::MomentsGrayPlane(const HRegion& Regions, double* MRow, double* MCol, double* Alpha, double* Beta, double* Mean) const
{
  Hproc_handle proc = HalconAPI::PreCall(1755);

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Regions);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::InitOutp(proc, 3);
  HalconAPI::InitOutp(proc, 4);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, MRow);
  HalconAPI::Load(proc, 1, MCol);
  HalconAPI::Load(proc, 2, Alpha);
  HalconAPI::Load(proc, 3, Beta);
  HalconAPI::Load(proc, 4, Mean);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* ellipticaxisgray: opid 1757, "IIooo" */
HTuple HImage::EllipticAxisGray(const HRegion& Regions, HTuple* Rb, HTuple* Phi) const
{
  Hproc_handle proc = HalconAPI::PreCall(1757);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Regions);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Rb);
  HalconAPI::Load(proc, 1, Phi);
  HalconAPI::Load(proc, 2, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* ellipticaxisgray: opid 1757, "IIooo" */
double HImage::EllipticAxisGray(const HRegion& Regions, double* Rb, double* Phi) const
{
  Hproc_handle proc = HalconAPI::PreCall(1757);
  double     dout = 0.0;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Regions);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Rb);
  HalconAPI::Load(proc, 1, Phi);
  HalconAPI::Load(proc, 2, &dout);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return dout;
}

/* areacentergray: opid 1758, "IIooo" */
HTuple HImage::AreaCenterGray(const HRegion& Regions, HTuple* Row, HTuple* Column) const
{
  Hproc_handle proc = HalconAPI::PreCall(1758);
  HTuple     res;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Regions);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Row);
  HalconAPI::Load(proc, 1, Column);
  HalconAPI::Load(proc, 2, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* areacentergray: opid 1758, "IIooo" */
double HImage::AreaCenterGray(const HRegion& Regions, double* Row, double* Column) const
{
  Hproc_handle proc = HalconAPI::PreCall(1758);
  double     dout = 0.0;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Regions);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Row);
  HalconAPI::Load(proc, 1, Column);
  HalconAPI::Load(proc, 2, &dout);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return dout;
}

/* read_image: opid 1652, "Oi" -- the four HImage::ReadImage overloads
 * load the decoded image into *this */
void HImage::ReadImage(const HString& FileName)
{
  Hproc_handle proc = HalconAPI::PreCall(1652);

  HalconAPI::StoreEnc(proc, 0, FileName);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, this);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

void HImage::ReadImage(const char* FileName)
{
  ReadImage(HString(FileName != NULL ? FileName : ""));
}

void HImage::ReadImage(const wchar_t* FileName)
{
  ReadImage(HString(FileName));
}


} /* namespace HalconCpp */
