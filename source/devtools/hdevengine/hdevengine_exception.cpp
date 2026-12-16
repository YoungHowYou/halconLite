/*****************************************************************************
 * hdevengine_exception.cpp -- HDevEngineException, HDevParseError(s)
 *****************************************************************************
 *
 * The exception carries exactly what the published interface exposes: a
 * message, a category, the position inside the HDevelop code and the HALCON
 * error code. CategoryText() answers the same strings the shipped DLL uses,
 * which are the ones HDevelop prints in front of the message.
 *****************************************************************************/

#include "hdevengine_internal.h"

#include <cstring>

namespace HDevEngineCpp
{

/* The nested Data types are declared inside each class by HDEV_PD, so they have
   to be defined here rather than in the header. */
class HDevEngineException::Data
{
public:
  std::string message;
  ExceptionCategory category;
  std::string exec_proc_name;
  int prog_line_num;
  std::string prog_line_name;
  Herror h_err_nr;
  HalconCpp::HTuple user_data;

  Data()
      : category(Exception), prog_line_num(-1), h_err_nr(H_MSG_VOID)
  {
  }
};

HDevEngineException::HDevEngineException(const char* message,
                                         ExceptionCategory category,
                                         const char* exec_proc_name,
                                         int prog_line_num,
                                         const char* prog_line_name,
                                         Herror h_err_nr,
                                         const HalconCpp::HTuple& user_data)
{
  mData = new Data();
  if (message != NULL)
    mData->message = message;
  mData->category = category;
  if (exec_proc_name != NULL)
    mData->exec_proc_name = exec_proc_name;
  mData->prog_line_num = prog_line_num;
  if (prog_line_name != NULL)
    mData->prog_line_name = prog_line_name;
  mData->h_err_nr   = h_err_nr;
  mData->user_data  = user_data;
}

HDevEngineException::HDevEngineException(const HDevEngineException& exc)
{
  mData = new Data(*exc.mData);
}

HDevEngineException::HDevEngineException(const Data& data)
{
  mData = new Data(data);
}

HDevEngineException& HDevEngineException::operator=(
    const HDevEngineException& exc)
{
  if (this != &exc)
    *mData = *exc.mData;
  return *this;
}

HDevEngineException::~HDevEngineException()
{
  delete mData;
  mData = NULL;
}

const char* HDevEngineException::Message() const
{
  return mData != NULL ? mData->message.c_str() : "";
}

HDevEngineException::ExceptionCategory HDevEngineException::Category() const
{
  return mData != NULL ? mData->category : Exception;
}

const char* HDevEngineException::CategoryText() const
{
  switch (Category())
  {
    /* The shipped strings, read off error_handling's own output:
         Error category: <0 : general HDevEngine exception>
         Error category: <2 : HALCON or HDevelop operator call failed>
         Error category: <3 : opening or reading of HDevelop program or procedure file failed> */
    case ExceptionInpNotInit: return "input parameters not initialized";
    case ExceptionCall:       return "LITE or HDevelop operator call failed";
    case ExceptionFile:       return "opening or reading of HDevelop program or procedure file failed";
    case Exception:
    default:                  return "general HDevEngine exception";
  }
}

const char* HDevEngineException::ExecProcedureName() const
{
  return mData != NULL ? mData->exec_proc_name.c_str() : "";
}

int HDevEngineException::ProgLineNum() const
{
  return mData != NULL ? mData->prog_line_num : -1;
}

const char* HDevEngineException::ProgLineName() const
{
  return mData != NULL ? mData->prog_line_name.c_str() : "";
}

Herror HDevEngineException::HalconErrorCode() const
{
  return mData != NULL ? mData->h_err_nr : H_MSG_VOID;
}

/* HDEPRECATED only adds __declspec(deprecated); the body is the same as
   HalconErrorCode(). The shipped DLL exports it, so it has to exist. */
Herror HDevEngineException::HalconErrNum() const { return HalconErrorCode(); }

HalconCpp::HTuple HDevEngineException::UserData() const
{
  return mData != NULL ? mData->user_data : HalconCpp::HTuple();
}

void HDevEngineException::UserData(HalconCpp::HTuple& user_Data) const
{
  user_Data = UserData();
}

} // namespace HDevEngineCpp
