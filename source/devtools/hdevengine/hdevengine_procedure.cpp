/*****************************************************************************
 * hdevengine_procedure.cpp -- HDevProcedure and HDevProcedureCall
 *****************************************************************************
 *
 * A procedure is one named scope of a parsed file; its signature comes straight
 * from the .hdev interface block the parser recorded. A call is one execution
 * context plus the input/output parameter slots the caller fills and reads.
 *****************************************************************************/

#include "hdevengine_internal.h"
#include "hprocpath.h"

#include <cstring>

namespace HDevEngineCpp
{

using internal::CheckRun;
using internal::MainProcedure;
using internal::ParamDesc;
using internal::ProcedureParams;
using internal::ProgramCore;

class HDevProcedure::Data
{
public:
  std::shared_ptr<ProgramCore> core;
  std::string                  name;
  std::string                  short_desc;
  std::vector<ParamDesc>       params;

  Data() {}
};

class HDevProcedureCall::Data
{
public:
  std::shared_ptr<ProgramCore> core;
  std::string                  proc_name;
  std::vector<ParamDesc>       params;
  mutable EngEngine*           eng;
  bool                         executed;

  Data() : eng(NULL), executed(false) {}

  /* SetInput* runs before Execute, so the engine has to exist by then: the
     interpreter keeps the injected values in its own variable store and a
     later EngCreate would start from an empty scope (measured: without this
     the inputs of HDevProcedureCall were silently dropped). */
  EngEngine* Engine() const
  {
    char err[256];

    if (eng != NULL)
      return eng;
    if (!core)
      return NULL;
    err[0] = '\0';
    eng = EngCreate(core->prog, err, (int)sizeof(err));
    return eng;
  }
  ~Data()
  {
    if (eng != NULL)
      EngDestroy(eng);
  }
  Data(const Data& other)
      : core(other.core), proc_name(other.proc_name), params(other.params),
        eng(NULL), executed(false)
  {
  }
  Data& operator=(const Data& other)
  {
    if (this != &other)
    {
      if (eng != NULL)
      {
        EngDestroy(eng);
        eng = NULL;
      }
      core      = other.core;
      proc_name = other.proc_name;
      params    = other.params;
      executed  = false;
    }
    return *this;
  }
};

/* Collect the parameter names of one kind into the tuple the API returns. */
static HalconCpp::HTuple NamesOfKind(std::vector<ParamDesc> const& params,
                                     char kind)
{
  HalconCpp::HTuple out;

  for (size_t i = 0; i < params.size(); i++)
    if (params[i].kind == kind)
      out = out.TupleConcat(HalconCpp::HTuple(params[i].name.c_str()));
  return out;
}

static int CountOfKind(std::vector<ParamDesc> const& params, char kind)
{
  int n = 0;

  for (size_t i = 0; i < params.size(); i++)
    if (params[i].kind == kind)
      n++;
  return n;
}

static const char* NameOfKind(std::vector<ParamDesc> const& params, char kind,
                              int idx1based)
{
  int seen = 0;

  for (size_t i = 0; i < params.size(); i++)
    if (params[i].kind == kind && ++seen == idx1based)
      return params[i].name.c_str();
  return "";
}

/* ----------------------------------------------------------- HDevProcedure */

HDevProcedure::HDevProcedure(const char* proc_name)
{
  mData = new Data();
  if (proc_name != NULL)
    LoadProcedure(proc_name);
}

HDevProcedure::HDevProcedure(const char* prog_name, const char* proc_name)
{
  mData = new Data();
  LoadProcedure(prog_name, proc_name);
}

HDevProcedure::HDevProcedure(const HDevProgram& prog, const char* proc_name)
{
  mData = new Data();
  LoadProcedure(prog, proc_name);
}

HDevProcedure::HDevProcedure(const wchar_t* prog_name, const char* proc_name)
{
  mData = new Data();
  LoadProcedure(prog_name, proc_name);
}

HDevProcedure::HDevProcedure(const HDevProcedure& proc)
{
  mData = new Data(*proc.mData);
}

HDevProcedure::HDevProcedure(const Data& data)
{
  mData = new Data(data);
}

HDevProcedure& HDevProcedure::operator=(const HDevProcedure& proc)
{
  if (this != &proc)
    *mData = *proc.mData;
  return *this;
}

HDevProcedure::~HDevProcedure()
{
  delete mData;
  mData = NULL;
}

/* Loading an external procedure follows the shipped order: first the procedure
   path is walked for <name>.hdvp and then for a *.hdpl library that declares
   the name (hprocpath.c documents how each rule was measured), and only then
   the older <dir>/<name>.hdev form, which is how a procedure that lives in a
   plain program file is reached. */
void HDevProcedure::LoadProcedure(const char* proc_name)
{
  std::vector<std::string> const& paths = internal::EngineState::Get().procedure_paths;
  std::string                    why;
  std::string                    joined;

  if (proc_name == NULL)
    return;

  for (size_t i = 0; i < paths.size(); i++)
  {
    if (!joined.empty())
      joined += ';';
    joined += paths[i];
  }
  if (!joined.empty())
  {
    char file[HTS_MAX_PROC_PATH];
    if (HtsFindProcedureFile(joined.c_str(), proc_name, file,
                             (int)sizeof(file)))
    {
      std::shared_ptr<ProgramCore> found =
          internal::LoadProgramPartial(file, &why);

      if (found)
      {
        bool declares = false;

        for (int k = 0; k < EngProcCount(found->prog); k++)
        {
          const char* name = EngProcName(found->prog, k);

          if (name != NULL && strcmp(name, proc_name) == 0)
          {
            declares = true;
            break;
          }
        }
        if (declares)
        {
          mData->core = found;
          mData->name = proc_name;
          ProcedureParams(*found, proc_name, &mData->params);
          return;
        }
      }
    }
  }

  for (size_t i = 0; i < paths.size(); i++)
  {
    std::string file = paths[i];

    if (!file.empty() && file[file.size() - 1] != '\\' &&
        file[file.size() - 1] != '/')
      file += "\\";
    file += proc_name;
    if (file.size() < 5 || file.compare(file.size() - 5, 5, ".hdev") != 0)
      file += ".hdev";

    std::shared_ptr<ProgramCore> core = internal::LoadProgram(file.c_str(), &why);

    if (core)
    {
      mData->core  = core;
      mData->name  = proc_name;
      ProcedureParams(*core, MainProcedure(*core), &mData->params);
      return;
    }
  }
  internal::ThrowFileError(proc_name, why.empty() ? "procedure not found" : why);
}

void HDevProcedure::LoadProcedure(const char* prog_name, const char* proc_name)
{
  std::shared_ptr<ProgramCore> core;
  std::string                  why;

  if (proc_name == NULL)
    return;
  core = internal::LoadProgram(prog_name, &why);
  if (!core)
    internal::ThrowFileError(prog_name, why);
  mData->core = core;
  mData->name = proc_name;
  ProcedureParams(*core, proc_name, &mData->params);
}

void HDevProcedure::LoadProcedure(const HDevProgram& prog, const char* proc_name)
{
  if (proc_name == NULL)
    return;
  mData->core = internal::ProgramCoreOf(prog);
  mData->name = proc_name;
  if (!mData->core)
    return;
  if (!EngHasProcedure(mData->core->prog, proc_name))
  {
    /* A program can name a procedure it does not define. exec_procedures loads
       fin_detection.hdev, which only declares main, and then asks for
       detect_fin -- an external procedure from the engine's procedure path.
       Fall back to that path before reporting a local miss, which is what the
       shipped runtime does. A name no path provides still reaches the local
       miss below, so hrun's -t validation keeps its behaviour. */
    std::shared_ptr<ProgramCore> program_core = mData->core;

    mData->core.reset();
    try
    {
      LoadProcedure(proc_name);
    }
    catch (...)
    {
      mData->core.reset();
    }
    if (mData->core)
      return;
    mData->core = program_core;
    mData->name = proc_name;

    /* The shipped runtime answers, on stdout with two leading spaces and exit
       -1:
         Error #4 in init@-1: No local procedure 'init' found in program 't1'
       hrun relies on this exception to validate -t before it starts a thread,
       so the message and the -1 line number have to match. */
    std::string base = mData->core->name;
    size_t      sep  = base.find_last_of("/\\");
    std::string msg;

    if (sep != std::string::npos)
      base = base.substr(sep + 1);
    {
      size_t dot = base.find_last_of('.');

      if (dot != std::string::npos)
        base = base.substr(0, dot);
    }
    msg  = "No local procedure '";
    msg += proc_name;
    msg += "' found in program '";
    msg += base;
    msg += "'";
    throw HDevEngineException(msg.c_str(), HDevEngineException::Exception,
                              proc_name, -1, "", 4, HalconCpp::HTuple());
  }
  ProcedureParams(*mData->core, proc_name, &mData->params);
}

void HDevProcedure::LoadProcedure(const wchar_t* prog_name,
                                  const char* proc_name)
{
  if (prog_name == NULL)
    return;
  {
    std::wstring w(prog_name);
    std::string  narrow(w.begin(), w.end());

    LoadProcedure(narrow.c_str(), proc_name);
  }
}

bool HDevProcedure::IsLoaded() const { return mData != NULL && mData->core; }

const char* HDevProcedure::GetName() const
{
  return mData != NULL ? mData->name.c_str() : "";
}

const char* HDevProcedure::GetShortDescription() const
{
  return mData != NULL ? mData->short_desc.c_str() : "";
}

HalconCpp::HTuple HDevProcedure::GetUsedProcedureNames() const
{
  return HalconCpp::HTuple();
}

bool HDevProcedure::CompileUsedProcedures() { return false; }

HDevProcedureCall HDevProcedure::CreateCall() const
{
  return HDevProcedureCall(*this);
}

HalconCpp::HTuple HDevProcedure::GetInputIconicParamNames() const
{
  return mData != NULL ? NamesOfKind(mData->params, 'I') : HalconCpp::HTuple();
}

HalconCpp::HTuple HDevProcedure::GetOutputIconicParamNames() const
{
  return mData != NULL ? NamesOfKind(mData->params, 'O') : HalconCpp::HTuple();
}

HalconCpp::HTuple HDevProcedure::GetInputCtrlParamNames() const
{
  return mData != NULL ? NamesOfKind(mData->params, 'i') : HalconCpp::HTuple();
}

HalconCpp::HTuple HDevProcedure::GetOutputCtrlParamNames() const
{
  return mData != NULL ? NamesOfKind(mData->params, 'o') : HalconCpp::HTuple();
}

int HDevProcedure::GetInputIconicParamCount() const
{
  return mData != NULL ? CountOfKind(mData->params, 'I') : 0;
}

int HDevProcedure::GetOutputIconicParamCount() const
{
  return mData != NULL ? CountOfKind(mData->params, 'O') : 0;
}

int HDevProcedure::GetInputCtrlParamCount() const
{
  return mData != NULL ? CountOfKind(mData->params, 'i') : 0;
}

int HDevProcedure::GetOutputCtrlParamCount() const
{
  return mData != NULL ? CountOfKind(mData->params, 'o') : 0;
}

const char* HDevProcedure::GetInputIconicParamName(int par_idx) const
{
  return mData != NULL ? NameOfKind(mData->params, 'I', par_idx) : "";
}

const char* HDevProcedure::GetOutputIconicParamName(int par_idx) const
{
  return mData != NULL ? NameOfKind(mData->params, 'O', par_idx) : "";
}

const char* HDevProcedure::GetInputCtrlParamName(int par_idx) const
{
  return mData != NULL ? NameOfKind(mData->params, 'i', par_idx) : "";
}

const char* HDevProcedure::GetOutputCtrlParamName(int par_idx) const
{
  return mData != NULL ? NameOfKind(mData->params, 'o', par_idx) : "";
}

/* A parameter is a single value unless the interface declares it as a vector.
   The parser records the kind only, so the dimension is always 1 here. */
/* The declared dimension of the idx1-th parameter of one kind, or 0 when there
   is no such parameter. use_vector_variables declares
   InputObjectVector/OutputObjectVector dimension="1" and
   InputTupleVector/OutputTupleVector dimension="2"; answering a fixed 1 made the
   example build HTupleVector(1) and then index [1][0], which raises. */
static int ParamDimension(std::vector<internal::ParamDesc> const* params,
                          char kind, int idx1)
{
  int n = 0;

  if (params == NULL || idx1 < 1)
    return 0;
  for (size_t i = 0; i < params->size(); i++)
    if ((*params)[i].kind == kind)
    {
      n++;
      if (n == idx1)
        return (*params)[i].dim;
    }
  return 0;
}

int HDevProcedure::GetInputIconicParamDimension(int idx) const
{
  return ParamDimension(mData != NULL ? &mData->params : NULL, 'I', idx);
}

int HDevProcedure::GetOutputIconicParamDimension(int idx) const
{
  return ParamDimension(mData != NULL ? &mData->params : NULL, 'O', idx);
}

int HDevProcedure::GetInputCtrlParamDimension(int idx) const
{
  return ParamDimension(mData != NULL ? &mData->params : NULL, 'i', idx);
}

int HDevProcedure::GetOutputCtrlParamDimension(int idx) const
{
  return ParamDimension(mData != NULL ? &mData->params : NULL, 'o', idx);
}

HalconCpp::HTuple HDevProcedure::GetInfo(const char*) const
{
  return HalconCpp::HTuple();
}

HalconCpp::HTuple HDevProcedure::GetParamInfo(const char*, const char*) const
{
  return HalconCpp::HTuple();
}

HalconCpp::HTuple HDevProcedure::GetInputIconicParamInfo(int, const char*) const
{
  return HalconCpp::HTuple();
}
HalconCpp::HTuple HDevProcedure::GetOutputIconicParamInfo(int, const char*) const
{
  return HalconCpp::HTuple();
}
HalconCpp::HTuple HDevProcedure::GetInputCtrlParamInfo(int, const char*) const
{
  return HalconCpp::HTuple();
}
HalconCpp::HTuple HDevProcedure::GetOutputCtrlParamInfo(int, const char*) const
{
  return HalconCpp::HTuple();
}

HalconCpp::HTuple HDevProcedure::QueryInfo() const { return HalconCpp::HTuple(); }

HalconCpp::HTuple HDevProcedure::QueryParamInfo() const
{
  return HalconCpp::HTuple();
}

/* ------------------------------------------------------- HDevProcedureCall */

HDevProcedureCall::HDevProcedureCall() { mData = new Data(); }

HDevProcedureCall::HDevProcedureCall(const HDevProcedure& proc)
{
  mData = new Data();
  if (proc.mData != NULL)
  {
    mData->core      = proc.mData->core;
    mData->proc_name = proc.mData->name;
    mData->params    = proc.mData->params;
  }
}

HDevProcedureCall::HDevProcedureCall(const HDevProcedureCall& call)
{
  mData = new Data(*call.mData);
}

HDevProcedureCall::HDevProcedureCall(const Data& data) { mData = new Data(data); }

HDevProcedureCall& HDevProcedureCall::operator=(const HDevProcedureCall& call)
{
  if (this != &call)
    *mData = *call.mData;
  return *this;
}

HDevProcedureCall::~HDevProcedureCall()
{
  delete mData;
  mData = NULL;
}

HDevProcedure HDevProcedureCall::GetProcedure() const
{
  HDevProcedure proc;

  if (mData != NULL)
  {
    proc.mData->core = mData->core;
    proc.mData->name = mData->proc_name;
    proc.mData->params = mData->params;
  }
  return proc;
}

void HDevProcedureCall::Execute()
{
  EngEngine* eng;

  if (mData == NULL || !mData->core)
    return;
  /* the engine that SetInput* filled is reused; Reset removes it */
  eng = mData->Engine();
  if (eng == NULL)
    throw HDevEngineException("cannot create the engine",
                              HDevEngineException::Exception, "", -1, "",
                              H_MSG_VOID, HalconCpp::HTuple());
  /* Measured: HCenExecuteProcedureCall on a call whose inputs were never set
     answers -1, while an unguarded EngRun silently evaluates the undefined
     formal parameters as empty values and reports success. */
  for (size_t k = 0; k < mData->params.size(); k++)
  {
    const ParamDesc& p = mData->params[k];
    bool             defined;

    if (p.kind != 'I' && p.kind != 'i')
      continue;
    /* A vector formal is supplied with SetInputIconicParamVector /
       SetInputCtrlParamVector and does not name a single object or tuple. */
    if (p.dim > 0)
      continue;
    if (p.kind == 'I')
    {
      Hobject obj = NULL;

      defined = EngGetObject(eng, p.name.c_str(), &obj) && obj != NULL;
    }
    else
    {
      Htuple tup = HCTUPLE_INITIALIZER;

      defined = EngGetTuple(eng, p.name.c_str(), &tup);
      if (defined)
        F_destroy_tuple(&tup);
    }
    if (!defined)
    {
      std::string msg = "input parameter '";

      msg += p.name;
      msg += "' has not been set";
      throw HDevEngineException(msg.c_str(), HDevEngineException::Exception, "",
                                -1, "", (Herror)-1, HalconCpp::HTuple());
    }
  }
  {
    Herror result = EngRun(eng, mData->proc_name.c_str());

    mData->executed = true;
    CheckRun(result, eng, mData->proc_name.c_str(),
                   mData->core ? mData->core->path.c_str() : "");
  }
}

void HDevProcedureCall::SetWaitForDebugConnection(bool) {}

void HDevProcedureCall::Reset()
{
  if (mData == NULL)
    return;
  if (mData->eng != NULL)
  {
    EngDestroy(mData->eng);
    mData->eng = NULL;
  }
  mData->executed = false;
}

void HDevProcedureCall::SetInputIconicParamObject(
    int par_idx, const HalconCpp::HObject& obj)
{
  const char* name = mData != NULL ? NameOfKind(mData->params, 'I', par_idx) : "";

  SetInputIconicParamObject(name, obj);
}

void HDevProcedureCall::SetInputIconicParamObject(
    const char* par_name, const HalconCpp::HObject& obj)
{
  if (mData == NULL || par_name == NULL || mData->Engine() == NULL)
    return;
  /* The engine stores the key in its variable table and releases it in
     EngDestroy (clear_obj). Handing over the caller's raw key made the engine
     release an object the caller still owned: after the frames died the
     caller's HObject referred to a freed key (GetImageSize raised, the
     destructor crashed 0xC0000409). The vector form below always copied;
     this scalar form now does too. */
  EngSetObject(mData->Engine(), par_name, obj.CopyKey());
}

void HDevProcedureCall::SetInputIconicParamVector(
    int par_idx, const HalconCpp::HObjectVector& vector)
{
  const char* name = mData != NULL ? NameOfKind(mData->params, 'I', par_idx) : "";

  SetInputIconicParamVector(name, vector);
}

void HDevProcedureCall::SetInputIconicParamVector(
    const char* par_name, const HalconCpp::HObjectVector& vector)
{
  /* Without a live engine the input has to be buffered; the interpreter only
     accepts a value once a call exists. */
  if (mData == NULL || par_name == NULL || mData->Engine() == NULL)
    return;
  {
    Hlong n = vector.Length();
    std::vector<Hkey> keys((size_t)(n > 0 ? n : 1), (Hkey)NULL);

    for (Hlong i = 0; i < n; i++)
    {
      HalconCpp::HObject const& obj = vector[i].O();

      keys[(size_t)i] = obj.CopyKey();
    }
    EngSetNamedObjectVector(par_name, &keys[0], (int)n, (int)vector.Dimension());
  }
}

void HDevProcedureCall::SetInputCtrlParamTuple(int par_idx,
                                               const HalconCpp::HTuple& tuple)
{
  const char* name = mData != NULL ? NameOfKind(mData->params, 'i', par_idx) : "";

  SetInputCtrlParamTuple(name, tuple);
}

void HDevProcedureCall::SetInputCtrlParamTuple(const char* par_name,
                                               const HalconCpp::HTuple& tuple)
{
  if (mData == NULL || par_name == NULL || mData->Engine() == NULL)
    return;
  EngSetTuple(mData->Engine(), par_name, &tuple.GetHctupleRef());
}

void HDevProcedureCall::SetInputCtrlParamVector(
    int par_idx, const HalconCpp::HTupleVector& vector)
{
  const char* name = mData != NULL ? NameOfKind(mData->params, 'i', par_idx) : "";

  SetInputCtrlParamVector(name, vector);
}

void HDevProcedureCall::SetInputCtrlParamVector(
    const char* par_name, const HalconCpp::HTupleVector& vector)
{
  if (mData == NULL || par_name == NULL || mData->Engine() == NULL)
    return;
  {
    Hlong n = vector.Length();
    std::vector<HalconCpp::HTuple> tups((size_t)(n > 0 ? n : 1));
    std::vector<Htuple>            raw((size_t)(n > 0 ? n : 1));

    for (Hlong i = 0; i < n; i++)
    {
      HalconCpp::HTupleVector const& sub = vector[i];

      tups[(size_t)i] = sub.Length() > 0 ? sub[0].T() : HalconCpp::HTuple();
    }
    for (Hlong i = 0; i < n; i++)
      raw[(size_t)i] = (Htuple)tups[(size_t)i].GetHctupleRef();
    EngSetNamedTupleVector(par_name, &raw[0], (int)n,
                           (int)vector.Dimension());
  }
}

HalconCpp::HObject HDevProcedureCall::GetOutputIconicParamObject(
    int par_idx) const
{
  return GetOutputIconicParamObject(
      mData != NULL ? NameOfKind(mData->params, 'O', par_idx) : "");
}

HalconCpp::HObject HDevProcedureCall::GetOutputIconicParamObject(
    const char* par_name) const
{
  HalconCpp::HObject obj;

  if (mData == NULL || mData->Engine() == NULL || par_name == NULL)
    return obj;
  {
    Hobject key = 0;

    if (EngGetObject(mData->Engine(), par_name, &key))
      /* The engine frame's key belongs to the engine's database. The caller
         owns the HObject it gets back, so take a reference of its own -- the
         shipped binding hands out an owned copy the same way. Handing over the
         raw key (copy = false) made the caller's destructor release a key in
         its own database, which crashed once a large multi-channel result was
         freed. */
      obj.SetKey(key, true);
  }
  return obj;
}

/* Read a procedure's output vector out of the engine frame.
   The shipped bodies build the result with the parameter's declared dimension
   and fill it; answering a dimension 0 vector instead made the caller's
   `for (i < out.Length())` loop over a leaf and index it, which raises
   HVectorAccessException outside any handler and terminates the process. */
HalconCpp::HObjectVector HDevProcedureCall::GetOutputIconicParamVector(
    int par_idx) const
{
  return GetOutputIconicParamVector(
      mData != NULL ? NameOfKind(mData->params, 'O', par_idx) : "");
}

HalconCpp::HObjectVector HDevProcedureCall::GetOutputIconicParamVector(
    const char* par_name) const
{
  HalconCpp::HObjectVector out((Hlong)1);

  if (mData == NULL || mData->Engine() == NULL || par_name == NULL)
    return out;
  {
    int dim = EngVectorDim(mData->Engine(), par_name);

    if (dim < 1)
      return out;
    {
      HalconCpp::HObjectVector result((Hlong)dim);

      result.AssertDimension(dim);
      result.Clear();
      {
        int n = EngReadObjectVectorKeys(mData->Engine(), par_name, NULL, 0);

        if (n > 0)
        {
          std::vector<Hkey> keys((size_t)n, (Hkey)NULL);

          EngReadObjectVectorKeys(mData->Engine(), par_name, &keys[0], n);
          for (int i = n - 1; i >= 0; i--)
          {
            HalconCpp::HObject obj;

            if (keys[(size_t)i] != NULL)
              obj.SetKey(keys[(size_t)i], true);
            result[i].O() = obj;
          }
        }
      }
      return result;
    }
  }
}

HalconCpp::HTuple HDevProcedureCall::GetOutputCtrlParamTuple(int par_idx) const
{
  return GetOutputCtrlParamTuple(
      mData != NULL ? NameOfKind(mData->params, 'o', par_idx) : "");
}

HalconCpp::HTuple HDevProcedureCall::GetOutputCtrlParamTuple(
    const char* par_name) const
{
  HalconCpp::HTuple value;

  if (mData == NULL || mData->Engine() == NULL || par_name == NULL)
    return value;
  {
    Htuple tmp = HCTUPLE_INITIALIZER;

    if (EngGetTuple(mData->Engine(), par_name, &tmp))
      value = HalconCpp::HTuple(tmp, true);
    F_destroy_tuple(&tmp);
  }
  return value;
}

HalconCpp::HTupleVector HDevProcedureCall::GetOutputCtrlParamVector(
    int par_idx) const
{
  return GetOutputCtrlParamVector(
      mData != NULL ? NameOfKind(mData->params, 'o', par_idx) : "");
}

HalconCpp::HTupleVector HDevProcedureCall::GetOutputCtrlParamVector(
    const char* par_name) const
{
  HalconCpp::HTupleVector out((Hlong)1);

  if (mData == NULL || mData->Engine() == NULL || par_name == NULL)
    return out;
  {
    int dim = EngVectorDim(mData->Engine(), par_name);

    if (dim < 1)
      return out;
    {
      HalconCpp::HTupleVector result((Hlong)dim);

      result.AssertDimension(dim);
      result.Clear();
      {
        int n = EngReadTupleVectorTuples(mData->Engine(), par_name, NULL, 0);

        if (n > 0)
        {
          std::vector<Htuple> raw((size_t)n);

          EngReadTupleVectorTuples(mData->Engine(), par_name, &raw[0], n);
          for (int i = n - 1; i >= 0; i--)
          {
            HalconCpp::HTuple t(raw[(size_t)i], true);

            if (dim == 1)
              result[i].T() = t;
            else
            {
              HalconCpp::HTupleVector sub((Hlong)(dim - 1));

              sub.AssertDimension(dim - 1);
              sub.Clear();
              sub[0].T() = t;
              result[i] = sub;
            }
          }
          for (int i = 0; i < n; i++)
            F_destroy_tuple(&raw[(size_t)i]);
        }
      }
      return result;
    }
  }
}

void HDevProcedureCall::GetOutputCtrlParamTuple(int par_idx,
                                                HalconCpp::HTuple* tuple) const
{
  if (tuple != NULL)
    *tuple = GetOutputCtrlParamTuple(par_idx);
}

void HDevProcedureCall::GetOutputCtrlParamTuple(const char* par_name,
                                                HalconCpp::HTuple* tuple) const
{
  if (tuple != NULL)
    *tuple = GetOutputCtrlParamTuple(par_name);
}

} // namespace HDevEngineCpp
