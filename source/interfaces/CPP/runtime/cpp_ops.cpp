/*****************************************************************************
 * cpp_ops.cpp -- operator forwarding bodies that have been implemented for
 * real, one per operator as the C layer gains the corresponding algorithm.
 *
 * Each body follows the five step pattern recovered from the shipped
 * halconcpp.dll (see docs/HANDOVER.md section 2):
 *
 *   PreCall(opid) -> Store/StoreEnc.. -> InitOutp -> CallProcedure
 *                 -> Load.. -> PostCall(H_MSG_OK)
 *
 * The opid is the operator id from
 * source/devtools/hengine/operatordb/op_signatures.c, which matches the
 * constant the shipped code loads (0x674 == 1652 == read_image).
 *****************************************************************************/

#include "halconcpp/HalconCpp.h"
#include "halconcpp/HalconAPI.h"



namespace HalconCpp
{

/* read_image: opid 1652, arguments "Oi" (output object, input control) */
void HImage::ReadImage(const HTuple& FileName)
{
  Hproc_handle proc = HalconAPI::PreCall(1652);

  HalconAPI::StoreEnc(proc, 0, FileName);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, this);
  HalconAPI::PostCall(proc, H_MSG_OK);
}


/* gen_rectangle1: opid 603, arguments "Oiiii" */
void HRegion::GenRectangle1(const HTuple& Row1, const HTuple& Column1,
                            const HTuple& Row2, const HTuple& Column2)
{
  Hproc_handle proc = HalconAPI::PreCall(603);

  HalconAPI::Store(proc, 0, Row1);
  HalconAPI::Store(proc, 1, Column1);
  HalconAPI::Store(proc, 2, Row2);
  HalconAPI::Store(proc, 3, Column2);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, this);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* gen_rectangle1, plain double convenience overload */
void HRegion::GenRectangle1(double Row1, double Column1, double Row2,
                            double Column2)
{
  GenRectangle1(HTuple(Row1), HTuple(Column1), HTuple(Row2), HTuple(Column2));
}

/* area_center: opid 1725, arguments "Iooo" */
HTuple HRegion::AreaCenter(HTuple* Row, HTuple* Column) const
{
  Hproc_handle proc = HalconAPI::PreCall(1725);
  HTuple       area;

  HalconAPI::Store(proc, 1, Key());
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &area);
  HalconAPI::Load(proc, 1, Row);
  HalconAPI::Load(proc, 2, Column);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return area;
}

/* gen_image_const: opid 607, arguments "Oiii" -- needed so the forwarding test
   can build a real HImage without reading a file. */
void HImage::GenImageConst(const HString& Type, Hlong Width, Hlong Height)
{
  Hproc_handle proc = HalconAPI::PreCall(607);

  HalconAPI::StoreEnc(proc, 0, Type);
  HalconAPI::Store(proc, 1, Width);
  HalconAPI::Store(proc, 2, Height);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, this);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* threshold: opid 453, arguments "IOii"
   (input object, output object, two input controls) */
HRegion HImage::Threshold(const HTuple& MinGray, const HTuple& MaxGray) const
{
  Hproc_handle proc = HalconAPI::PreCall(453);
  HRegion      region;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 0, MinGray);
  HalconAPI::Store(proc, 1, MaxGray);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &region);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return region;
}

/* threshold, plain double convenience overload */
HRegion HImage::Threshold(double MinGray, double MaxGray) const
{
  return Threshold(HTuple(MinGray), HTuple(MaxGray));
}

/* connection: opid 501, arguments "IO" */
HRegion HRegion::Connection() const
{
  Hproc_handle proc = HalconAPI::PreCall(501);
  HRegion      out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* select_shape: opid 1697, arguments "IOiiii"
   (input object, output object, feature list, operation, min, max) */
HRegion HRegion::SelectShape(const HTuple& Features, const HString& Operation,
                             const HTuple& Min, const HTuple& Max) const
{
  Hproc_handle proc = HalconAPI::PreCall(1697);
  HRegion      out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 0, Features);
  HalconAPI::StoreEnc(proc, 1, Operation);
  HalconAPI::Store(proc, 2, Min);
  HalconAPI::Store(proc, 3, Max);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* count_obj: opid 592, arguments "Io" (input object, one output control) */
Hlong HObject::CountObj() const
{
  Hproc_handle proc = HalconAPI::PreCall(592);
  Hlong        count = 0;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &count);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return count;
}

/* get_error_text: opid 322, arguments "io" (one input, one output control)
   -- the only forwarding body here without an object parameter, which is also
   what exercises LoadEnc for a HString result. */
HString HSystem::GetErrorText(Hlong ErrorCode)
{
  Hproc_handle proc = HalconAPI::PreCall(322);
  HString      text;

  HalconAPI::Store(proc, 0, ErrorCode);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::LoadEnc(proc, 0, &text);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return text;
}

/* get_image_size: opid 627, arguments "Ioo" */
void HImage::GetImageSize(HTuple* Width, HTuple* Height) const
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

/* gen_empty_obj: opid 617, arguments "O" (an output object and nothing else) */
void HObject::GenEmptyObj()
{
  Hproc_handle proc = HalconAPI::PreCall(617);

  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, this);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* get_region_runs: opid 635, arguments "Iooo" */
void HRegion::GetRegionRuns(HTuple* Row, HTuple* ColumnBegin,
                            HTuple* ColumnEnd) const
{
  Hproc_handle proc = HalconAPI::PreCall(635);

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::InitOutp(proc, 2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, Row);
  HalconAPI::Load(proc, 1, ColumnBegin);
  HalconAPI::Load(proc, 2, ColumnEnd);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* gen_region_runs: opid 601, arguments "Oiii" */
void HRegion::GenRegionRuns(const HTuple& Row, const HTuple& ColumnBegin,
                            const HTuple& ColumnEnd)
{
  Hproc_handle proc = HalconAPI::PreCall(601);

  HalconAPI::Store(proc, 0, Row);
  HalconAPI::Store(proc, 1, ColumnBegin);
  HalconAPI::Store(proc, 2, ColumnEnd);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, this);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* copy_obj: opid 583, arguments "IOii" */
HObject HObject::CopyObj(Hlong Index, Hlong NumObj) const
{
  Hproc_handle proc = HalconAPI::PreCall(583);
  HObject      out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 0, Index);
  HalconAPI::Store(proc, 1, NumObj);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* The concrete classes redeclare copy_obj / concat_obj with their own return
   type, so each of them needs a body: calling `region.CopyObj(1, 1)` resolves
   to HRegion::CopyObj, not to HObject::CopyObj. Leaving the derived one to the
   generated stub silently answered an empty object.
   Index is 1-based -- measured, copy_obj with Index 0 answers 1302. */
HRegion HRegion::CopyObj(Hlong Index, Hlong NumObj) const
{
  Hproc_handle proc = HalconAPI::PreCall(583);
  HRegion      out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 0, Index);
  HalconAPI::Store(proc, 1, NumObj);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

HImage HImage::CopyObj(Hlong Index, Hlong NumObj) const
{
  Hproc_handle proc = HalconAPI::PreCall(583);
  HImage       out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 0, Index);
  HalconAPI::Store(proc, 1, NumObj);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

HRegion HRegion::ConcatObj(const HRegion& Objects2) const
{
  Hproc_handle proc = HalconAPI::PreCall(584);
  HRegion      out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Objects2);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

HImage HImage::ConcatObj(const HImage& Objects2) const
{
  Hproc_handle proc = HalconAPI::PreCall(584);
  HImage       out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Objects2);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* concat_obj: opid 584, arguments "IIO" -- the only body here with two input
   object parameters, so it pins the 1,2 numbering of the object class. */
HObject HObject::ConcatObj(const HObject& Objects2) const
{
  Hproc_handle proc = HalconAPI::PreCall(584);
  HObject      out;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 2, Objects2);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &out);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return out;
}

/* get_grayval: opid 630, arguments "Iiio" */
HTuple HImage::GetGrayval(const HTuple& Row, const HTuple& Column) const
{
  Hproc_handle proc = HalconAPI::PreCall(630);
  HTuple       grayval;

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 0, Row);
  HalconAPI::Store(proc, 1, Column);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &grayval);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return grayval;
}

/* set_grayval: opid 574, arguments "Iiii" (no output at all) */
void HImage::SetGrayval(const HTuple& Row, const HTuple& Column,
                        const HTuple& Grayval) const
{
  Hproc_handle proc = HalconAPI::PreCall(574);

  HalconAPI::Store(proc, 1, *this);
  HalconAPI::Store(proc, 0, Row);
  HalconAPI::Store(proc, 1, Column);
  HalconAPI::Store(proc, 2, Grayval);
  HalconAPI::CallProcedure(proc);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

/* count_seconds: opid 323, arguments "o" -- no object, double result */
double HSystem::CountSeconds()
{
  Hproc_handle proc = HalconAPI::PreCall(323);
  double       seconds = 0.0;

  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &seconds);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return seconds;
}

/* distance_pp: opid 1370, arguments "iiiio" */
HTuple HMisc::DistancePp(const HTuple& Row1, const HTuple& Column1,
                         const HTuple& Row2, const HTuple& Column2)
{
  Hproc_handle proc = HalconAPI::PreCall(1370);
  HTuple       distance;

  HalconAPI::Store(proc, 0, Row1);
  HalconAPI::Store(proc, 1, Column1);
  HalconAPI::Store(proc, 2, Row2);
  HalconAPI::Store(proc, 3, Column2);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &distance);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return distance;
}

/* angle_lx: opid 1364, arguments "iiiio" */
HTuple HMisc::AngleLx(const HTuple& Row1, const HTuple& Column1,
                      const HTuple& Row2, const HTuple& Column2)
{
  Hproc_handle proc = HalconAPI::PreCall(1364);
  HTuple       angle;

  HalconAPI::Store(proc, 0, Row1);
  HalconAPI::Store(proc, 1, Column1);
  HalconAPI::Store(proc, 2, Row2);
  HalconAPI::Store(proc, 3, Column2);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &angle);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return angle;
}

/* set_system: opid 317, arguments "ii" (legacy procedural API entry).
 *
 * Needed because the string flavour is not a substitute: HALCON rejects
 * set_system ("height", "512") with #1202 "Wrong type of control parameter 2",
 * so a host that has to pass a number -- hrun does, with 512 at
 * sub_1400022C0 0x2841 -- must go through the tuple form to keep the element
 * type. */
void SetSystem(const HTuple& SystemParameter, const HTuple& Value)
{
  Hproc_handle proc = HalconAPI::PreCall(317);

  HalconAPI::StoreEnc(proc, 0, SystemParameter);
  HalconAPI::StoreEnc(proc, 1, Value);
  HalconAPI::CallProcedure(proc);
  HalconAPI::PostCall(proc, H_MSG_OK);
}


/*****************************************************************************
 * HSystem -- static wrappers around the set_system operator
 *
 * Recovered from docs/decomp/halconcpp.dll: all four overloads are the same
 * five step call with opid 317 (0x13d = set_system); the string forms use the
 * StoreEnc string overload instead of building an HTuple.  hrun relies on this
 * to set the default window size (512) and use_window_thread before a run.
 *****************************************************************************/

void HSystem::SetSystem(const HTuple& SystemParameter, const HTuple& Value)
{
  Hproc_handle proc = HalconAPI::PreCall(317);

  HalconAPI::StoreEnc(proc, 0, SystemParameter);
  HalconAPI::StoreEnc(proc, 1, Value);
  HalconAPI::CallProcedure(proc);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

void HSystem::SetSystem(const HString& SystemParameter, const HString& Value)
{
  Hproc_handle proc = HalconAPI::PreCall(317);

  HalconAPI::StoreEnc(proc, 0, SystemParameter);
  HalconAPI::StoreEnc(proc, 1, Value);
  HalconAPI::CallProcedure(proc);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

void HSystem::SetSystem(const char* SystemParameter, const char* Value)
{
  SetSystem(HString(SystemParameter != NULL ? SystemParameter : ""),
            HString(Value != NULL ? Value : ""));
}

void HSystem::SetSystem(const wchar_t* SystemParameter, const wchar_t* Value)
{
  SetSystem(HString(SystemParameter != NULL ? SystemParameter : L""),
            HString(Value != NULL ? Value : L""));
}

/* HSystem::GetSystem / GetSystemInfo -- the generated placeholders answered an
   empty HTuple, so a host asking for 'example_dir' got "" and every path it
   built from it was wrong.  The official HDevEngine examples do exactly that
   (HSystem::GetSystem("example_dir")), so this is load bearing.  GetSystemInfo
   shares the shipped body at 2154, which is a wrapper around the same table. */
static HTuple HtsSystemQuery(int opid, const HTuple& Query)
{
  HTuple       result;
  Hproc_handle proc = HalconAPI::PreCall(opid);

  HalconAPI::StoreEnc(proc, 0, Query);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::LoadEnc(proc, 0, &result);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return result;
}

HTuple HSystem::GetSystem(const HTuple& Query)
{
  return HtsSystemQuery(320, Query);
}

HTuple HSystem::GetSystem(const HString& Query)
{
  return HSystem::GetSystem(HTuple(Query));
}

HTuple HSystem::GetSystem(const char* Query)
{
  return HSystem::GetSystem(HString(Query != NULL ? Query : ""));
}

HTuple HSystem::GetSystem(const wchar_t* Query)
{
  return HSystem::GetSystem(HString(Query != NULL ? Query : L""));
}

HTuple HSystem::GetSystemInfo(const HTuple& Query)
{
  return HtsSystemQuery(2154, Query);
}

HTuple HSystem::GetSystemInfo(const HString& Query)
{
  return HSystem::GetSystemInfo(HTuple(Query));
}

HTuple HSystem::GetSystemInfo(const char* Query)
{
  return HSystem::GetSystemInfo(HString(Query != NULL ? Query : ""));
}

HTuple HSystem::GetSystemInfo(const wchar_t* Query)
{
  return HSystem::GetSystemInfo(HString(Query != NULL ? Query : L""));
}


/* ---- HFramegrabber ------------------------------------------------------
 * open_framegrabber (2031), grab_image (2027), close_framegrabber (2030).
 * The 'File' backend is implemented in source/hlib/image/framegrabber.c, so
 * these bodies only forward through the usual five step operator pattern.
 * Parameter indices are the documented open_framegrabber order:
 *   0 Name 1 HorRes 2 VerRes 3 ImageWidth 4 ImageHeight 5 StartRow
 *   6 StartColumn 7 Field 8 BitsPerChannel 9 ColorSpace 10 Generic
 *   11 ExternalTrigger 12 CameraType 13 Device 14 Port 15 LineIn
 * The acquisition handle is the only output, so it lands in control slot 0.
 */
static void HtsFramegrabberOpen(HFramegrabber* self, const HString& Name,
                                Hlong HorizontalResolution,
                                Hlong VerticalResolution, Hlong ImageWidth,
                                Hlong ImageHeight, Hlong StartRow,
                                Hlong StartColumn, const HString& Field,
                                const HTuple& BitsPerChannel,
                                const HTuple& ColorSpace, const HTuple& Generic,
                                const HString& ExternalTrigger,
                                const HTuple& CameraType, const HTuple& Device,
                                const HTuple& Port, const HTuple& LineIn)
{
  Hproc_handle proc = HalconAPI::PreCall(2031);

  HalconAPI::Store(proc, 0, Name);
  HalconAPI::Store(proc, 1, HorizontalResolution);
  HalconAPI::Store(proc, 2, VerticalResolution);
  HalconAPI::Store(proc, 3, ImageWidth);
  HalconAPI::Store(proc, 4, ImageHeight);
  HalconAPI::Store(proc, 5, StartRow);
  HalconAPI::Store(proc, 6, StartColumn);
  HalconAPI::Store(proc, 7, Field);
  HalconAPI::Store(proc, 8, BitsPerChannel);
  HalconAPI::Store(proc, 9, ColorSpace);
  HalconAPI::Store(proc, 10, Generic);
  HalconAPI::Store(proc, 11, ExternalTrigger);
  HalconAPI::Store(proc, 12, CameraType);
  HalconAPI::Store(proc, 13, Device);
  HalconAPI::Store(proc, 14, Port);
  HalconAPI::Store(proc, 15, LineIn);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, (HHandle*)self);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

HFramegrabber::HFramegrabber(const HHandle& handle) : HHandle(handle) {}

HFramegrabber::HFramegrabber(Hlong handle) : HHandle(handle) {}

HFramegrabber::HFramegrabber(const HString& Name, Hlong HorizontalResolution,
                             Hlong VerticalResolution, Hlong ImageWidth,
                             Hlong ImageHeight, Hlong StartRow,
                             Hlong StartColumn, const HString& Field,
                             const HTuple& BitsPerChannel,
                             const HTuple& ColorSpace, const HTuple& Generic,
                             const HString& ExternalTrigger,
                             const HTuple& CameraType, const HTuple& Device,
                             const HTuple& Port, const HTuple& LineIn)
    : HHandle()
{
  HtsFramegrabberOpen(this, Name, HorizontalResolution, VerticalResolution,
                      ImageWidth, ImageHeight, StartRow, StartColumn, Field,
                      BitsPerChannel, ColorSpace, Generic, ExternalTrigger,
                      CameraType, Device, Port, LineIn);
}

HFramegrabber::HFramegrabber(const HString& Name, Hlong HorizontalResolution,
                             Hlong VerticalResolution, Hlong ImageWidth,
                             Hlong ImageHeight, Hlong StartRow,
                             Hlong StartColumn, const HString& Field,
                             Hlong BitsPerChannel, const HString& ColorSpace,
                             double Generic, const HString& ExternalTrigger,
                             const HString& CameraType, const HString& Device,
                             Hlong Port, Hlong LineIn)
    : HHandle()
{
  HtsFramegrabberOpen(this, Name, HorizontalResolution, VerticalResolution,
                      ImageWidth, ImageHeight, StartRow, StartColumn, Field,
                      HTuple(BitsPerChannel), HTuple(ColorSpace),
                      HTuple(Generic), ExternalTrigger, HTuple(CameraType),
                      HTuple(Device), HTuple(Port), HTuple(LineIn));
}

HFramegrabber::HFramegrabber(const char* Name, Hlong HorizontalResolution,
                             Hlong VerticalResolution, Hlong ImageWidth,
                             Hlong ImageHeight, Hlong StartRow,
                             Hlong StartColumn, const char* Field,
                             Hlong BitsPerChannel, const char* ColorSpace,
                             double Generic, const char* ExternalTrigger,
                             const char* CameraType, const char* Device,
                             Hlong Port, Hlong LineIn)
    : HHandle()
{
  HtsFramegrabberOpen(this, HString(Name), HorizontalResolution,
                      VerticalResolution, ImageWidth, ImageHeight, StartRow,
                      StartColumn, HString(Field), HTuple(BitsPerChannel),
                      HTuple(ColorSpace), HTuple(Generic),
                      HString(ExternalTrigger), HTuple(CameraType),
                      HTuple(Device), HTuple(Port), HTuple(LineIn));
}

#ifdef _WIN32
HFramegrabber::HFramegrabber(const wchar_t* Name, Hlong HorizontalResolution,
                             Hlong VerticalResolution, Hlong ImageWidth,
                             Hlong ImageHeight, Hlong StartRow,
                             Hlong StartColumn, const wchar_t* Field,
                             Hlong BitsPerChannel, const wchar_t* ColorSpace,
                             double Generic, const wchar_t* ExternalTrigger,
                             const wchar_t* CameraType, const wchar_t* Device,
                             Hlong Port, Hlong LineIn)
    : HHandle()
{
  HtsFramegrabberOpen(this, HString(Name), HorizontalResolution,
                      VerticalResolution, ImageWidth, ImageHeight, StartRow,
                      StartColumn, HString(Field), HTuple(BitsPerChannel),
                      HTuple(ColorSpace), HTuple(Generic),
                      HString(ExternalTrigger), HTuple(CameraType),
                      HTuple(Device), HTuple(Port), HTuple(LineIn));
}
#endif

void HFramegrabber::OpenFramegrabber(const HString& Name,
                                     Hlong HorizontalResolution,
                                     Hlong VerticalResolution, Hlong ImageWidth,
                                     Hlong ImageHeight, Hlong StartRow,
                                     Hlong StartColumn, const HString& Field,
                                     const HTuple& BitsPerChannel,
                                     const HTuple& ColorSpace,
                                     const HTuple& Generic,
                                     const HString& ExternalTrigger,
                                     const HTuple& CameraType,
                                     const HTuple& Device, const HTuple& Port,
                                     const HTuple& LineIn)
{
  HtsFramegrabberOpen(this, Name, HorizontalResolution, VerticalResolution,
                      ImageWidth, ImageHeight, StartRow, StartColumn, Field,
                      BitsPerChannel, ColorSpace, Generic, ExternalTrigger,
                      CameraType, Device, Port, LineIn);
}

void HFramegrabber::OpenFramegrabber(const HString& Name,
                                     Hlong HorizontalResolution,
                                     Hlong VerticalResolution, Hlong ImageWidth,
                                     Hlong ImageHeight, Hlong StartRow,
                                     Hlong StartColumn, const HString& Field,
                                     Hlong BitsPerChannel,
                                     const HString& ColorSpace, double Generic,
                                     const HString& ExternalTrigger,
                                     const HString& CameraType,
                                     const HString& Device, Hlong Port,
                                     Hlong LineIn)
{
  HtsFramegrabberOpen(this, Name, HorizontalResolution, VerticalResolution,
                      ImageWidth, ImageHeight, StartRow, StartColumn, Field,
                      HTuple(BitsPerChannel), HTuple(ColorSpace),
                      HTuple(Generic), ExternalTrigger, HTuple(CameraType),
                      HTuple(Device), HTuple(Port), HTuple(LineIn));
}

void HFramegrabber::OpenFramegrabber(const char* Name,
                                     Hlong HorizontalResolution,
                                     Hlong VerticalResolution, Hlong ImageWidth,
                                     Hlong ImageHeight, Hlong StartRow,
                                     Hlong StartColumn, const char* Field,
                                     Hlong BitsPerChannel,
                                     const char* ColorSpace, double Generic,
                                     const char* ExternalTrigger,
                                     const char* CameraType, const char* Device,
                                     Hlong Port, Hlong LineIn)
{
  HtsFramegrabberOpen(this, HString(Name), HorizontalResolution,
                      VerticalResolution, ImageWidth, ImageHeight, StartRow,
                      StartColumn, HString(Field), HTuple(BitsPerChannel),
                      HTuple(ColorSpace), HTuple(Generic),
                      HString(ExternalTrigger), HTuple(CameraType),
                      HTuple(Device), HTuple(Port), HTuple(LineIn));
}

#ifdef _WIN32
void HFramegrabber::OpenFramegrabber(const wchar_t* Name,
                                     Hlong HorizontalResolution,
                                     Hlong VerticalResolution, Hlong ImageWidth,
                                     Hlong ImageHeight, Hlong StartRow,
                                     Hlong StartColumn, const wchar_t* Field,
                                     Hlong BitsPerChannel,
                                     const wchar_t* ColorSpace, double Generic,
                                     const wchar_t* ExternalTrigger,
                                     const wchar_t* CameraType,
                                     const wchar_t* Device, Hlong Port,
                                     Hlong LineIn)
{
  HtsFramegrabberOpen(this, HString(Name), HorizontalResolution,
                      VerticalResolution, ImageWidth, ImageHeight, StartRow,
                      StartColumn, HString(Field), HTuple(BitsPerChannel),
                      HTuple(ColorSpace), HTuple(Generic),
                      HString(ExternalTrigger), HTuple(CameraType),
                      HTuple(Device), HTuple(Port), HTuple(LineIn));
}
#endif

HImage HFramegrabber::GrabImage() const
{
  Hproc_handle proc = HalconAPI::PreCall(2027);
  HImage       image;

  HalconAPI::Store(proc, 0, *(const HHandle*)this);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &image);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return image;
}

void HFramegrabber::CloseFramegrabber() const
{
  Hproc_handle proc = HalconAPI::PreCall(2030);

  HalconAPI::Store(proc, 0, *(const HHandle*)this);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::PostCall(proc, H_MSG_OK);
}


/* ---- HImage constructors and convert_image_type -------------------------
 * The generated placeholders answered with empty objects, so
 *     HImage Image("fabrik");
 *     HImage ImageUint2 = Image.ConvertImageType("uint2");
 * handed an unset object to every following operator. use_jit_compiler and
 * use_debug_server both failed with "input parameter 'Image' has not been set"
 * for exactly that reason.
 *
 * The file name constructors forward to ReadImage (opid 1652, implemented
 * above); convert_image_type is opid 1465 with signature "IOi".
 */

HImage::HImage(const HObject& object) : HObject(object) {}

HImage::HImage(Hkey key, bool copy) : HObject(key, copy) {}

HImage::HImage(const HTuple& FileName) : HObject()
{
  ReadImage(FileName);
}

HImage::HImage(const HString& FileName) : HObject()
{
  ReadImage(FileName);
}

HImage::HImage(const char* FileName) : HObject()
{
  ReadImage(HTuple(FileName));
}

#ifdef _WIN32
HImage::HImage(const wchar_t* FileName) : HObject()
{
  ReadImage(HTuple(HString(FileName)));
}
#endif

/* gen_image1 (606) over a caller supplied pixel block, "Oiiii". */
static void HtsGenImage1(HImage* self, const HString& Type, Hlong Width,
                         Hlong Height, void* PixelPointer)
{
  Hproc_handle proc = HalconAPI::PreCall(606);

  HalconAPI::StoreEnc(proc, 0, Type);
  HalconAPI::Store(proc, 1, Width);
  HalconAPI::Store(proc, 2, Height);
  HalconAPI::Store(proc, 3, (Hlong)(intptr_t)PixelPointer);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, self);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

HImage::HImage(const HString& Type, Hlong Width, Hlong Height,
               void* PixelPointer) : HObject()
{
  HtsGenImage1(this, Type, Width, Height, PixelPointer);
}

HImage::HImage(const char* Type, Hlong Width, Hlong Height,
               void* PixelPointer) : HObject()
{
  HtsGenImage1(this, HString(Type), Width, Height, PixelPointer);
}

#ifdef _WIN32
HImage::HImage(const wchar_t* Type, Hlong Width, Hlong Height,
               void* PixelPointer) : HObject()
{
  HtsGenImage1(this, HString(Type), Width, Height, PixelPointer);
}
#endif

HImage::HImage(const HString& Type, Hlong Width, Hlong Height) : HObject()
{
  GenImageConst(Type, Width, Height);
}

HImage::HImage(const char* Type, Hlong Width, Hlong Height) : HObject()
{
  GenImageConst(HString(Type), Width, Height);
}

#ifdef _WIN32
HImage::HImage(const wchar_t* Type, Hlong Width, Hlong Height) : HObject()
{
  GenImageConst(HString(Type), Width, Height);
}
#endif

HImage HImage::ConvertImageType(const HString& NewType) const
{
  Hproc_handle proc = HalconAPI::PreCall(1465);
  HImage       result;

  HalconAPI::Store(proc, 1, Key());
  HalconAPI::StoreEnc(proc, 0, NewType);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, &result);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return result;
}

HImage HImage::ConvertImageType(const char* NewType) const
{
  return ConvertImageType(HString(NewType));
}

#ifdef _WIN32
HImage HImage::ConvertImageType(const wchar_t* NewType) const
{
  return ConvertImageType(HString(NewType));
}
#endif

/* The binary arithmetic operators HDevelop code applies to HTuple values, e.g.
   `(T2 - T1) * 1000.0` in test_jit_speedup.hdev. They are tuple_add (216),
   tuple_sub (215), tuple_mult (214) and tuple_div (213), so they answer exactly
   what the interpreter answers for the same expression. */
static HTuple HtsTupleBinary(int opid, const HTuple& val1, const HTuple& val2)
{
  HTuple       result;
  Hproc_handle proc = HalconAPI::PreCall(opid);

  HalconAPI::StoreEnc(proc, 0, val1);
  HalconAPI::StoreEnc(proc, 1, val2);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::LoadEnc(proc, 0, &result);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return result;
}

HTuple operator+(const HTuple& val1, const HTuple& val2)
{
  return HtsTupleBinary(216, val1, val2);
}

HTuple operator-(const HTuple& val1, const HTuple& val2)
{
  return HtsTupleBinary(215, val1, val2);
}

HTuple operator*(const HTuple& val1, const HTuple& val2)
{
  return HtsTupleBinary(214, val1, val2);
}

HTuple operator/(const HTuple& val1, const HTuple& val2)
{
  return HtsTupleBinary(213, val1, val2);
}

/* count_seconds (opid 323) -- the one output control parameter. use_jit_compiler
   measures every procedure with CountSeconds, so an empty stub left all of its
   timing columns blank. */
void CountSeconds(HTuple* Seconds)
{
  HTuple       value;
  Hproc_handle proc = HalconAPI::PreCall(323);

  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::LoadEnc(proc, 0, &value);
  HalconAPI::PostCall(proc, H_MSG_OK);
  if (Seconds != NULL)
    *Seconds = value;
}

/* HDict::CreateDict -- opid 2143. The generated stub answered with an empty
 * body, so the handle stayed 0 and every caller that passed the dict on (the
 * HDevEngineCpp control parameters do) handed the runtime an invalid handle.
 * The body follows the shape every other handle-producing wrapper uses. */
void HDict::CreateDict()
{
  Hproc_handle proc = HalconAPI::PreCall(2143);

  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, (HHandle*)this);
  HalconAPI::PostCall(proc, H_MSG_OK);
}


/* gen_image1 / gen_image3 -- opid 606 / 605.
 *
 * The pixel pointer travels as a control value (the address of the caller's
 * buffer); the runtime copies it, so the caller may release the buffer right
 * after the call. Needed by hosts that build an HObject from a cv::Mat, e.g.
 * the MLDefectDetection integration. */
void GenImage1(HObject* Image, const HTuple& Type, const HTuple& Width,
               const HTuple& Height, const HTuple& PixelPointer)
{
  Hproc_handle proc = HalconAPI::PreCall(606);

  HalconAPI::Store(proc, 0, Type);
  HalconAPI::Store(proc, 1, Width);
  HalconAPI::Store(proc, 2, Height);
  HalconAPI::Store(proc, 3, PixelPointer);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, (HObjectBase*)Image);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

void GenImage3(HObject* ImageRGB, const HTuple& Type, const HTuple& Width,
               const HTuple& Height, const HTuple& PixelPointerRed,
               const HTuple& PixelPointerGreen, const HTuple& PixelPointerBlue)
{
  Hproc_handle proc = HalconAPI::PreCall(605);

  HalconAPI::Store(proc, 0, Type);
  HalconAPI::Store(proc, 1, Width);
  HalconAPI::Store(proc, 2, Height);
  HalconAPI::Store(proc, 3, PixelPointerRed);
  HalconAPI::Store(proc, 4, PixelPointerGreen);
  HalconAPI::Store(proc, 5, PixelPointerBlue);
  HalconAPI::InitOutp(proc, 1);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 1, (HObjectBase*)ImageRGB);
  HalconAPI::PostCall(proc, H_MSG_OK);
}

} // namespace HalconCpp

