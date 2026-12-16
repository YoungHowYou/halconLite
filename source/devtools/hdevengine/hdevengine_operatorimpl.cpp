/*****************************************************************************
 * hdevengine_operatorimpl.cpp -- HDevOperatorImplCpp
 *****************************************************************************
 *
 * These virtuals are the hook HDevelop uses to draw dev_* operators. This tree
 * has no window system, so every one of them reports success without drawing
 * anything: a script that calls dev_display must keep running, and the shipped
 * runtime behaves the same way when no window is open. The alternative --
 * returning H_MSG_FAIL -- would abort every script that draws, which is worse
 * than showing nothing.
 *****************************************************************************/

#include "hdevengine_internal.h"

namespace HDevEngineCpp
{

class HDevOperatorImplCpp::Data
{
public:
  int unused;
  Data() : unused(0) {}
};

HDevOperatorImplCpp::HDevOperatorImplCpp() { mData = new Data(); }

HDevOperatorImplCpp::HDevOperatorImplCpp(const HDevOperatorImplCpp& impl)
{
  mData = new Data(*impl.mData);
}

HDevOperatorImplCpp::HDevOperatorImplCpp(const Data& data)
{
  mData = new Data(data);
}

HDevOperatorImplCpp& HDevOperatorImplCpp::operator=(
    const HDevOperatorImplCpp& impl)
{
  if (this != &impl)
    *mData = *impl.mData;
  return *this;
}

HDevOperatorImplCpp::~HDevOperatorImplCpp()
{
  delete mData;
  mData = NULL;
}

int HDevOperatorImplCpp::DevClearWindow() { return H_MSG_OK; }

int HDevOperatorImplCpp::DevCloseWindow() { return H_MSG_OK; }

int HDevOperatorImplCpp::DevSetWindow(const HalconCpp::HTuple&) { return H_MSG_OK; }

int HDevOperatorImplCpp::DevGetWindow(HalconCpp::HTuple* win_id)
{
  if (win_id != NULL)
    *win_id = HalconCpp::HTuple();
  return H_MSG_OK;
}

int HDevOperatorImplCpp::DevDisplay(const HalconCpp::HObject&) { return H_MSG_OK; }

int HDevOperatorImplCpp::DevDispText(const HalconCpp::HTuple&,
                                     const HalconCpp::HTuple&,
                                     const HalconCpp::HTuple&,
                                     const HalconCpp::HTuple&,
                                     const HalconCpp::HTuple&,
                                     const HalconCpp::HTuple&,
                                     const HalconCpp::HTuple&)
{
  return H_MSG_OK;
}

int HDevOperatorImplCpp::DevSetWindowExtents(const HalconCpp::HTuple&,
                                             const HalconCpp::HTuple&,
                                             const HalconCpp::HTuple&,
                                             const HalconCpp::HTuple&)
{
  return H_MSG_OK;
}

int HDevOperatorImplCpp::DevSetDraw(const HalconCpp::HTuple&) { return H_MSG_OK; }

int HDevOperatorImplCpp::DevSetContourStyle(const HalconCpp::HTuple&)
{
  return H_MSG_OK;
}

int HDevOperatorImplCpp::DevSetShape(const HalconCpp::HTuple&) { return H_MSG_OK; }

int HDevOperatorImplCpp::DevSetColored(const HalconCpp::HTuple&)
{
  return H_MSG_OK;
}

int HDevOperatorImplCpp::DevSetColor(const HalconCpp::HTuple&) { return H_MSG_OK; }

int HDevOperatorImplCpp::DevSetLut(const HalconCpp::HTuple&) { return H_MSG_OK; }

int HDevOperatorImplCpp::DevSetPaint(const HalconCpp::HTuple&) { return H_MSG_OK; }

int HDevOperatorImplCpp::DevSetPart(const HalconCpp::HTuple&,
                                    const HalconCpp::HTuple&,
                                    const HalconCpp::HTuple&,
                                    const HalconCpp::HTuple&)
{
  return H_MSG_OK;
}

int HDevOperatorImplCpp::DevSetLineWidth(const HalconCpp::HTuple&)
{
  return H_MSG_OK;
}

int HDevOperatorImplCpp::DevOpenWindow(const HalconCpp::HTuple&,
                                       const HalconCpp::HTuple&,
                                       const HalconCpp::HTuple&,
                                       const HalconCpp::HTuple&,
                                       const HalconCpp::HTuple&,
                                       HalconCpp::HTuple* win_id)
{
  if (win_id != NULL)
    *win_id = HalconCpp::HTuple();
  return H_MSG_OK;
}

} // namespace HDevEngineCpp
