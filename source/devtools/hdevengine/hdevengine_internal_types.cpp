/*****************************************************************************
 * hdevengine_internal_types.cpp -- bodies of the types the header hides
 *****************************************************************************
 *
 * The declarations are in hdevengine_internal.h so several translation units
 * can use them; this file only defines the members. Their decorated names match
 * baseline/hdevenginecpp.exports.txt (checked with tools/compare_exports.py).
 *****************************************************************************/

#include "hdevengine_internal.h"

namespace HDevEngineCpp
{

HDevParseError::HDevParseError() {}
HDevParseError::HDevParseError(const HDevParseError& e) : message(e.message) {}
HDevParseError::HDevParseError(const HDevParseErrorImpl& impl)
    : message(impl.message)
{
}
HDevParseError::~HDevParseError() {}
HDevParseError& HDevParseError::operator=(const HDevParseError& e)
{
  if (this != &e)
    message = e.message;
  return *this;
}

HDevParseErrors::HDevParseErrors() { mData = new Data(); }
HDevParseErrors::HDevParseErrors(const HDevParseErrors& e)
{
  mData = new Data(*e.mData);
}
HDevParseErrors::HDevParseErrors(const Data& data) { mData = new Data(data); }
HDevParseErrors::~HDevParseErrors()
{
  delete mData;
  mData = NULL;
}
HDevParseErrors& HDevParseErrors::operator=(const HDevParseErrors& e)
{
  if (this != &e)
    *mData = *e.mData;
  return *this;
}
void HDevParseErrors::add(const HDevParseError& e) { mData->items.push_back(e); }
const HDevParseError* HDevParseErrors::at(unsigned int i)
{
  return i < mData->items.size() ? &mData->items[i] : NULL;
}
void HDevParseErrors::eraseAll() { mData->items.clear(); }
size_t HDevParseErrors::size() { return mData->items.size(); }

/* Generating code from XML is the inverse of the HDevelop writer, which this
   tree does not implement; answering an empty object plus a diagnostic keeps
   the call well defined instead of silently producing something wrong. */
HDevProgram HDevProgramGenerator::GenerateProgram(HDevParseErrors& errors,
                                                  const char* xml)
{
  HDevParseError e;

  (void)xml;
  e.message = "generating a program from XML is not supported";
  errors.add(e);
  return HDevProgram();
}

HDevProcedure HDevProgramGenerator::GenerateProcedureFromXml(
    HDevParseErrors& errors, const char* xml)
{
  HDevParseError e;

  (void)xml;
  e.message = "generating a procedure from XML is not supported";
  errors.add(e);
  return HDevProcedure();
}

HDevProgramGenerator& HDevProgramGenerator::operator=(
    const HDevProgramGenerator&)
{
  return *this;
}
HDevProgramGenerator& HDevProgramGenerator::operator=(HDevProgramGenerator&&)
{
  return *this;
}

} // namespace HDevEngineCpp

/* The legacy hooks mirror HDevOperatorImplCpp: no window system here, so they
   report success and draw nothing (see hdevengine_operatorimpl.cpp). */
int HDevOperatorImpl::DevClearWindow(void) { return H_MSG_OK; }
int HDevOperatorImpl::DevCloseWindow(void) { return H_MSG_OK; }
int HDevOperatorImpl::DevDispText(Hctuple, Hctuple, Hctuple, Hctuple, Hctuple,
                                  Hctuple, Hctuple)
{
  return H_MSG_OK;
}
int HDevOperatorImpl::DevDisplay(Hobject) { return H_MSG_OK; }
int HDevOperatorImpl::DevGetWindow(Hctuple* win_id)
{
  if (win_id != NULL)
    *win_id = HCTUPLE_INITIALIZER;
  return H_MSG_OK;
}
int HDevOperatorImpl::DevOpenWindow(Hctuple, Hctuple, Hctuple, Hctuple, Hctuple,
                                    Hctuple* win_id)
{
  if (win_id != NULL)
    *win_id = HCTUPLE_INITIALIZER;
  return H_MSG_OK;
}
int HDevOperatorImpl::DevSetColor(Hctuple) { return H_MSG_OK; }
int HDevOperatorImpl::DevSetColored(Hctuple) { return H_MSG_OK; }
int HDevOperatorImpl::DevSetContourStyle(Hctuple) { return H_MSG_OK; }
int HDevOperatorImpl::DevSetDraw(Hctuple) { return H_MSG_OK; }
int HDevOperatorImpl::DevSetLineWidth(Hctuple) { return H_MSG_OK; }
int HDevOperatorImpl::DevSetLut(Hctuple) { return H_MSG_OK; }
int HDevOperatorImpl::DevSetPaint(Hctuple) { return H_MSG_OK; }
int HDevOperatorImpl::DevSetPart(Hctuple, Hctuple, Hctuple, Hctuple)
{
  return H_MSG_OK;
}
int HDevOperatorImpl::DevSetShape(Hctuple) { return H_MSG_OK; }
int HDevOperatorImpl::DevSetWindow(Hctuple) { return H_MSG_OK; }
int HDevOperatorImpl::DevSetWindowExtents(Hctuple, Hctuple, Hctuple, Hctuple)
{
  return H_MSG_OK;
}

HDevOperatorImpl::HDevOperatorImpl() {}
HDevOperatorImpl::HDevOperatorImpl(const HDevOperatorImpl&) {}
HDevOperatorImpl::~HDevOperatorImpl() {}
HDevOperatorImpl& HDevOperatorImpl::operator=(const HDevOperatorImpl&)
{
  return *this;
}
