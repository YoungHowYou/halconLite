/*****************************************************************************
 * hdevengine_program.cpp -- HDevProgram and HDevProgramCall
 *****************************************************************************
 *
 * A program is one parsed .hdev file (shared through ProgramCore); a call is one
 * execution context, i.e. one EngEngine, so two calls of the same program do not
 * see each other's variables -- that is the contract the two classes describe.
 *****************************************************************************/

extern "C" char const* HtsErrorText(int code);
#include "hdevengine_internal.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace HDevEngineCpp
{

using internal::CheckRun;
using internal::EngineState;
using internal::MainProcedure;
using internal::ProgramCore;

/* Every EngEngine the API hands out is shared, never owned by a single value.
   The shipped HDevProgram::Execute() returns a call and hrun then assigns it
   (sub_1400055C0 reaches the variables through 0x295C Execute followed by
   0x2971 operator=), so the execution context has to survive that assignment.
   A raw owning pointer cannot express this: copying either duplicated the
   engine (one pointer destroyed twice) or dropped it, and a dropped engine made
   GetCtrlVarCount() answer 0 so hrun printed nothing at all. Reference counting
   is the semantic the shipped DLL has -- the last holder destroys the engine. */
struct EngEngineDeleter
{
  void operator()(EngEngine* p) const
  {
    if (p != NULL)
      EngDestroy(p);
  }
};
typedef std::shared_ptr<EngEngine> EngEnginePtr;

class HDevProgram::Data
{
public:
  std::shared_ptr<ProgramCore> core;
  std::string                  name;   /* backing store for GetName() */
  std::string                  loaded_path; /* file LoadProgram last read */

  /* The variable table belongs to an execution context, so a program only
     reports variables when it is the one GetProgram() handed out after a run.
     Shared with the call that ran it, so both stay valid for as long as either
     is alive. */
  EngEnginePtr eng;

  Data() {}
  explicit Data(std::shared_ptr<ProgramCore> const& c) : core(c)
  {
    if (c)
      name = c->name;
  }
};

class HDevProgramCall::Data
{
public:
  std::shared_ptr<ProgramCore> core;
  EngEnginePtr                 eng;
  bool                         executed;

  Data() : executed(false) {}
  /* Copy and assignment keep the compiler defaults on purpose. The engine is
     reference counted, so a copy shares the execution context of its source --
     which is exactly what the shipped assignment has to do. */ 
};

namespace internal
{
std::shared_ptr<ProgramCore> ProgramCoreOf(HDevProgram const& prog)
{
  return prog.mData != NULL ? prog.mData->core : std::shared_ptr<ProgramCore>();
}
} // namespace internal

/* ------------------------------------------------------------- HDevProgram */

/* Parsing and line checking are separate on purpose.  The shipped hrun builds
   the program at 0x2365 and only sets ignore_unresolved_lines /
   ignore_invalid_lines at 0x269F and 0x26D4 -- i.e. AFTER the constructor has
   run -- and calls LoadProgram at 0x27EB, after both.  So the constructor must
   not check lines, or a script that uses a builtin the parser does not know
   (find, ord, sort, ...) fails before hrun ever gets to relax the attribute.
   CheckLines therefore only ever runs from LoadProgram. */
/* Absolute, with forward slashes: the shipped engine reports script paths that
   way even when hrun was handed a bare file name. */
static std::string ScriptPath(const char* file_name)
{
  char        full[_MAX_PATH];
  std::string p(file_name);

  if (_fullpath(full, file_name, sizeof(full)) != NULL)
    p = full;
  for (size_t i = 0; i < p.size(); i++)
    if (p[i] == '\\')
      p[i] = '/';
  return p;
}

static std::shared_ptr<ProgramCore> ParseProgram(const char* file_name)
{
  std::string                  why;
  std::shared_ptr<ProgramCore> core = internal::LoadProgram(file_name, &why);

  if (!core)
  {
    /* "Unable to open file '<path>' for reading" is what the shipped engine
       answers for a missing script (measured against bin/hrun.exe); the parser
       only knows "cannot open the script file" and cannot name the path.  The
       message already carries the path, so ThrowFileError must not append it
       again. */
    if (why == "cannot open the script file" && file_name != NULL)
      throw HDevEngineException(
          ("Unable to open file '" + ScriptPath(file_name) + "' for reading")
              .c_str(),
          HDevEngineException::ExceptionFile, "", -1, "", H_MSG_VOID,
          HalconCpp::HTuple());
    internal::ThrowFileError(file_name, why);
  }
  /* ExecProcedureName() reports "<proc> (<path>)" with forward slashes, which
     is what the shipped hrun prints in front of "@<line>". */
  if (core && file_name != NULL)
    core->path = ScriptPath(file_name);
  return core;
}

HDevProgram::HDevProgram(const char* file_name)
{
  mData = new Data();
  if (file_name != NULL)
  {
    mData->core = ParseProgram(file_name);
    mData->name = mData->core->name;
  }
}

HDevProgram::HDevProgram(const wchar_t* file_name)
{
  mData = new Data();
  if (file_name != NULL)
  {
    std::wstring w(file_name);
    std::string  narrow(w.begin(), w.end());

    mData->core = ParseProgram(narrow.c_str());
    mData->name = mData->core->name;
  }
}

HDevProgram::HDevProgram(const HDevProgram& prog)
{
  mData = new Data(*prog.mData);
}

HDevProgram::HDevProgram(const Data& data)
{
  mData = new Data(data);
}

HDevProgram& HDevProgram::operator=(const HDevProgram& prog)
{
  if (this != &prog)
    *mData = *prog.mData;
  return *this;
}

HDevProgram::~HDevProgram()
{
  delete mData;
  mData = NULL;
}

/* Register the process wide vectors a program declares.
 *
 * use_vector_variables.hdev begins with
 *
 *     global object vector(1) GObjectVector
 *     global tuple vector(2) GTupleVector
 *
 * and the example asks GetGlobalIconicVarDimension straight after LoadProgram,
 * before Execute, so the declarations have to exist at load time. The declared
 * number is the vector LENGTH, which is what the query answers back.
 */
static void HtsRegisterGlobalVectors(const char* file_name)
{
  FILE* f;
  char* buf;
  long  size;
  size_t got;
  char* at;

  if (file_name == NULL)
    return;
  f = fopen(file_name, "rb");
  if (f == NULL)
    return;
  if (fseek(f, 0, SEEK_END) != 0)
  {
    fclose(f);
    return;
  }
  size = ftell(f);
  if (size <= 0 || size > (long)(16 * 1024 * 1024))
  {
    fclose(f);
    return;
  }
  rewind(f);
  buf = (char*)malloc((size_t)size + 1);
  if (buf == NULL)
  {
    fclose(f);
    return;
  }
  got = fread(buf, 1, (size_t)size, f);
  fclose(f);
  buf[got] = '\0';

  /* One declaration per line: scanning line by line avoids depending on how a
     previous match advanced the cursor. */
  {
    char* line = buf;

    while (line != NULL && *line != '\0')
    {
      char* eol  = strchr(line, '\n');
      char* hit;
      char* p;
      int   is_object;
      long  len = 0;

      if (eol != NULL)
        *eol = '\0';
      hit = strstr(line, "global ");
      if (hit == NULL)
      {
        line = (eol != NULL) ? eol + 1 : NULL;
        continue;
      }
      p = hit + 7;
      while (*p == ' ' || *p == '\t')
        p++;
      if (strncmp(p, "object", 6) == 0)
      {
        is_object = 1;
        p += 6;
      }
      else if (strncmp(p, "tuple", 5) == 0)
      {
        is_object = 0;
        p += 5;
      }
      else
      {
        line = (eol != NULL) ? eol + 1 : NULL;
        continue;
      }
      while (*p == ' ' || *p == '\t')
        p++;
      if (strncmp(p, "vector", 6) == 0)
      {
        p += 6;
        if (*p == '(')
        {
          char* close = strchr(p, ')');

          if (close != NULL)
          {
            *close = '\0';
            len    = atol(p + 1);
            p      = close + 1;
          }
        }
        else
          len = 1;
      }
      while (*p == ' ' || *p == '\t')
        p++;
      {
        char* name = p;

        while ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
               (*p >= '0' && *p <= '9') || *p == '_')
          p++;
        if (p > name)
        {
          char        keep = *p;
          std::string var(name, (size_t)(p - name));

          *p = '\0';
          if (len < 1)
            len = 1;
          /* The number in `global object vector(n) NAME` is the vector's
             DIMENSION, not its length: the shipped GetGlobal*VarDimension reads
             mDimension, and GTupleVector is declared vector(2) so the example
             can write g_tuple_vector[1][0]. */
          /* Register the name in the interpreter too: it is what answers
             NAME.length() / NAME.at(i) and what lets an output vector formal
             share the global variable's tree. */
          EngDeclareGlobalVector(var.c_str(), is_object, (int)len);
          if (is_object)
            HDevEngine().SetGlobalIconicVarVector(
                var.c_str(), HalconCpp::HObjectVector((Hlong)len));
          else
            HDevEngine().SetGlobalCtrlVarVector(
                var.c_str(), HalconCpp::HTupleVector((Hlong)len));
          *p = keep;
        }
      }
      line = (eol != NULL) ? eol + 1 : NULL;
    }
  }
  free(buf);
}

void HDevProgram::LoadProgram(const char* file_name)
{
  /* Loading the file a program already holds is a no-op in the shipped engine.
     error_handling shows it: case 3 loads fin_detection without a procedure
     path and gets the unresolved-line report, case 6 loads the same file again
     and the load succeeds -- the error it then raises is the uninitialised
     variable, not the line check. Re-parsing made the second load throw the
     same unresolved report, which escaped the case, ended the example and cut
     off every later case. */
  if (file_name != NULL && mData->core.get() != NULL &&
      mData->loaded_path == file_name)
    return;
  {
    std::shared_ptr<ProgramCore> core = ParseProgram(file_name);

    mData->core = core;
    mData->name = core->name;
    mData->loaded_path = file_name != NULL ? file_name : "";
    HtsRegisterGlobalVectors(file_name);
    internal::CheckLines(*core);
  }
}

void HDevProgram::LoadProgram(const wchar_t* file_name)
{
  if (file_name == NULL)
    return;
  {
    std::wstring w(file_name);
    std::string  narrow(w.begin(), w.end());

    LoadProgram(narrow.c_str());
  }
}

bool HDevProgram::IsLoaded() const { return mData != NULL && mData->core; }

const char* HDevProgram::GetName() const
{
  return mData != NULL ? mData->name.c_str() : "";
}

/* The parser records every procedure of the file, so "local" is all of them and
   "used" is the called subset -- which this build does not track separately. */
HalconCpp::HTuple HDevProgram::GetLocalProcedureNames() const
{
  HalconCpp::HTuple names;

  if (!IsLoaded())
    return names;
  for (int i = 0; i < EngProcCount(mData->core->prog); i++)
    names = names.TupleConcat(HalconCpp::HTuple(EngProcName(mData->core->prog, i)));
  return names;
}

HalconCpp::HTuple HDevProgram::GetUsedProcedureNames() const
{
  return HalconCpp::HTuple();
}

/* No JIT backend in this tree (see docs/HANDOVER.md): report false so the
   caller knows the procedures run through the interpreter. */
bool HDevProgram::CompileUsedProcedures() { return false; }

HDevProgramCall HDevProgram::CreateCall() const { return HDevProgramCall(*this); }

HDevProgramCall HDevProgram::Execute() const
{
  HDevProgramCall call(*this);

  call.Execute();
  return call;
}

/* Variable names belong to an execution context, not to the file, so a program
   that was never executed reports nothing here; HDevProgramCall has the real
   list once Execute() ran. */
HalconCpp::HTuple HDevProgram::GetIconicVarNames() const
{
  return HalconCpp::HTuple();
}

HalconCpp::HTuple HDevProgram::GetCtrlVarNames() const
{
  return HalconCpp::HTuple();
}

/* The shipped engine indexes these from 1 and treats index 0 as "no name":
   hrun walks 1..GetCtrlVarCount() inclusive (sub_1400055C0: "mov r8d, 1" then
   "cmp r8,[count] / jbe") and does NOT guard the walk -- whatever the count
   says gets named and read.  So the count has to be exactly the number of
   control variables: measured, the shipped DLL on smoke.hdev reports 11 and
   hrun prints 11 lines and exits 0.  Answering n+1 here made the shipped hrun
   name index n+1, GetCtrlVarName threw and the whole run exited -1, which is
   how this was found. */
size_t HDevProgram::GetIconicVarCount() const { return 0; }

/* The variable table is indexed by a running sequence number, so destroying a
   local variable of a procedure call leaves a hole: EngVarName() answers NULL
   for it.  Count and name lookup therefore apply the SAME filter (not an
   iconic variable, and a name that exists), otherwise the count covered holes
   the walk could not name and hrun's 1..count loop threw "index of control
   variable out of range" on tests/hdev/procedure.hdev (measured: count 52 with
   holes, 11 real main variables). */
/* Both walks address the same 1-based sequence: the n-th control variable that
   actually has a name.  Addressing by engine sequence number instead disagreed
   as soon as a procedure call destroyed a local variable and left a hole in the
   table: tests/hdev/procedure.hdev then counted right but every caller variable
   read back empty. */
static char const* NthCtrlVarName(EngEngine* eng, size_t idx)
{
  int n;
  int i;
  int seen = 0;

  if (eng == NULL || idx == 0)
    return NULL;
  n = EngVarCount(eng);
  for (i = 0; i < n; i++)
  {
    char const* nm;

    if (EngVarIsObject(eng, i))
      continue;
    nm = EngVarName(eng, i);
    if (nm == NULL || nm[0] == 0)
      continue;
    if ((size_t)++seen == idx)
      return nm;
  }
  return NULL;
}

size_t HDevProgram::GetCtrlVarCount() const
{
  int n;
  int i;
  int ctrl = 0;

  if (mData == NULL || mData->eng.get() == NULL)
    return 0;
  n = EngVarCount(mData->eng.get());
  for (i = 0; i < n; i++)
  {
    char const* nm;

    if (EngVarIsObject(mData->eng.get(), i))
      continue;
    nm = EngVarName(mData->eng.get(), i);
    if (nm == NULL || nm[0] == '\0')
      continue;
    ctrl++;
  }
  return (size_t)ctrl;
}

const char* HDevProgram::GetIconicVarName(size_t) const { return ""; }

/* Only CONTROL variables are named here.  The shipped dump lists no iconic
   variable at all, and naming one made hrun print "Image : []" entries the
   shipped runtime does not have (measured on smoke.hdev: 11 compared
   variables with Image and Region reported EXTRA). */
const char* HDevProgram::GetCtrlVarName(size_t var_idx) const
{
  const char* nm = (mData != NULL)
                       ? NthCtrlVarName(mData->eng.get(), var_idx)
                       : NULL;

  if (nm != NULL)
    return nm;
  throw HDevEngineException("index of control variable out of range",
                            HDevEngineException::Exception, "", -1, "",
                            H_MSG_VOID, HalconCpp::HTuple());
}

int HDevProgram::GetIconicVarDimension(size_t) const { return 1; }

int HDevProgram::GetCtrlVarDimension(size_t) const { return 1; }

/* --------------------------------------------------------- HDevProgramCall */

HDevProgramCall::HDevProgramCall()
{
  mData = new Data();
}

HDevProgramCall::HDevProgramCall(const HDevProgram& prog)
{
  mData = new Data();
  mData->core = prog.mData != NULL ? prog.mData->core
                                   : std::shared_ptr<ProgramCore>();
  /* The variable table exists from here on, before any Execute: error_handling
     reads a variable of a program call that has never run and expects the
     "declared but not set" answer. Execute builds its own engine again, so this
     one only carries the declarations. */
  if (mData->core.get() != NULL)
  {
    char      err[256];
    EngEngine* eng;

    err[0] = '\0';
    eng    = EngCreate(mData->core->prog, err, (int)sizeof(err));
    if (eng != NULL)
    {
      EngPredeclareProgram(eng);
      mData->eng.reset(eng);
    }
  }
}

HDevProgramCall::HDevProgramCall(const HDevProgramCall& call)
{
  mData = new Data();
  *mData = *call.mData;
}

HDevProgramCall::HDevProgramCall(const Data& data)
{
  mData = new Data();
  *mData = data;
}

HDevProgramCall& HDevProgramCall::operator=(const HDevProgramCall& call)
{
  if (this != &call)
    *mData = *call.mData;
  return *this;
}

HDevProgramCall::~HDevProgramCall()
{
  delete mData;
  mData = NULL;
}

/* The shipped hrun calls this to reach the variables of a finished run
   (sub_1400055C0: GetProgram() then GetCtrlVarCount/GetCtrlVarName), so it has
   to hand back the same core AND the execution context the call owns.  It used
   to return a default constructed program, which made GetCtrlVarCount answer 0
   for everything. */
HDevProgram HDevProgramCall::GetProgram() const
{
  HDevProgram prog;

  if (mData != NULL)
  {
    prog.mData->core = mData->core;
    prog.mData->eng  = mData->eng;
    if (mData->core)
      prog.mData->name = mData->core->name;
  }
  return prog;
}

static char const* HtsEngineErrorText(int code)
{
  char const* table = HtsErrorText(code);
  static char dynamic_text[1024];

  if (table != NULL && table[0] != 0)
    return table;
  dynamic_text[0] = 0;
  if (HErrText((Herror)code, dynamic_text) == H_MSG_OK && dynamic_text[0] != 0)
    return dynamic_text;
  return NULL;
}

/* The engine builds Exception[2] from this lookup.  The runtime table has no
   entry for the extension package code 31000, so fall back to HErrText -- which
   the runtime fills from the package's HSetErrText. */
void HDevProgramCall::Execute()
{
  char      err[256];
  EngEngine* eng;
  if (mData == NULL || !mData->core)
    return;
  mData->eng.reset();
  err[0] = '\0';
  eng = EngCreate(mData->core->prog, err, (int)sizeof(err));
  if (eng == NULL)
    throw HDevEngineException(err[0] != '\0' ? err : "cannot create the engine",
                              HDevEngineException::Exception, "", -1, "",
                              H_MSG_VOID, HalconCpp::HTuple());
  /* Install the runtime's error text table: leaving it NULL made every failure
     detail read "LITE operator error" instead of the real message, which the
     shipped hrun prints. */
/* The engine builds Exception[2] from this lookup.  The runtime table has no
     entry for the extension package's code 31000, and the package puts its own
     reason into the proc error-text slot, so fall back to HErrText -- without
     this a failing semseg_predict only ever said "unknown extension error". */
  EngSetErrorTextLookup(HtsEngineErrorText);

  /* Globals are visible to the program, matching HDevelop. */
  {
    EngineState& s = EngineState::Get();

    for (size_t i = 0; i < s.global_tuples.size(); i++)
      EngSetTuple(eng, s.global_tuples[i].first.c_str(),
                  &s.global_tuples[i].second.GetHctupleRef());
    for (size_t i = 0; i < s.global_objects.size(); i++)
      EngSetObject(eng, s.global_objects[i].first.c_str(),
                   s.global_objects[i].second.Key());
  }

  mData->eng = EngEnginePtr(eng, EngEngineDeleter());
  {
    const char* main_proc = MainProcedure(*mData->core);

    mData->executed = true;
    /* A file without a "main" procedure runs nothing and is not an error:
       measured, `hrun -d <script with only init/cleanup/Worker>` prints nothing
       and exits 0.  Calling EngRun("") instead answered "procedure not found". */
    if (main_proc != NULL && main_proc[0] != '\0')
    {
      Herror result = EngRun(eng, main_proc);

      CheckRun(result, eng, main_proc,
               mData->core ? mData->core->path.c_str() : "");
    }
  }
}

void HDevProgramCall::SetWaitForDebugConnection(bool) {}

void HDevProgramCall::Reset()
{
  if (mData == NULL)
    return;
  mData->eng.reset();
  mData->executed = false;
}

namespace
{
/* "ignore_invalid_results" (default true) turns the uninitialised-variable
   exception off; error_handling sets it to false before reading a variable that
   was never assigned. */
bool HtsIgnoreInvalidResults()
{
  HalconCpp::HTuple v;

  if (!EngineState::Get().FindAttribute("ignore_invalid_results", &v))
    return true;
  if (v.Length() == 0)
    return true;
  if (v[0].Type() == HalconCpp::eTupleTypeString)
  {
    const char* s = v[0].C();

    return s != NULL && (s[0] == 't' || s[0] == 'T' || s[0] == '1');
  }
  return v[0].L() != 0;
}
} // namespace

void HtsThrowIfUninitialised(EngEngine* eng, char const* prog_name,
                             char const* var_name, bool iconic)
{
  if (eng == NULL || var_name == NULL)
    return;
  if (EngVarState(eng, var_name) != 1)
    return; /* either unknown or already set */
  if (HtsIgnoreInvalidResults())
    return;
  {
    std::string msg = "In program call '";

    msg += prog_name != NULL ? prog_name : "";
    msg += "' accessing an uninitialized ";
    msg += iconic ? "iconic" : "control";
    msg += " variable: var_name=";
    msg += var_name;
    throw HDevEngineException(msg.c_str(), HDevEngineException::Exception, "",
                              -1, "", 4, HalconCpp::HTuple());
  }
}

HalconCpp::HObject HDevProgramCall::GetIconicVarObject(size_t var_idx)
{
  if (mData == NULL || mData->eng.get() == NULL)
    return HalconCpp::HObject();
  {
    const char* name = EngVarName(mData->eng.get(), (int)var_idx - 1);
    HalconCpp::HObject obj;

    if (name != NULL)
    {
      Hobject key = 0;

      if (EngGetObject(mData->eng.get(), name, &key))
        obj.SetKey(key, false);
    }
    return obj;
  }
}

HalconCpp::HObject HDevProgramCall::GetIconicVarObject(const char* var_name)
{
  HalconCpp::HObject obj;

  if (mData == NULL || mData->eng.get() == NULL || var_name == NULL)
    return obj;
  {
    Hobject key = 0;

    if (EngGetObject(mData->eng.get(), var_name, &key))
    {
      obj.SetKey(key, false);
      return obj;
    }
    HtsThrowIfUninitialised(mData->eng.get(),
                            mData->core.get() != NULL ? mData->core->name.c_str()
                                                      : "",
                            var_name, true);
  }
  return obj;
}

HalconCpp::HObjectVector HDevProgramCall::GetIconicVarVector(size_t var_idx)
{
  (void)var_idx;
  return HalconCpp::HObjectVector((Hlong)0);
}

HalconCpp::HObjectVector HDevProgramCall::GetIconicVarVector(const char* var_name)
{
  /* Recovered shape of the shipped body (HDevProgramCall::GetIconicVarVector
     @0x18004b680 and its fill helper @0x180058600):
        dim = variable dimension
        HObjectVector result(dim);
        AssertDimension(result, dim);
        result.Clear();
        fill result[i].O() from the last index down
     Building the result with the variable's dimension and clearing before the
     fill is what keeps the vector's dimension and its element count in step. */
  HalconCpp::HObjectVector out((Hlong)1);

  if (mData == NULL || mData->eng.get() == NULL || var_name == NULL)
    return out;
  {
    int dim = EngVectorDim(mData->eng.get(), var_name);

    if (dim < 1)
      return out;
    {
      HalconCpp::HObjectVector result((Hlong)dim);

      result.AssertDimension(dim);
      result.Clear();
      {
        int n = EngReadObjectVectorKeys(mData->eng.get(), var_name, NULL, 0);

        if (n > 0)
        {
          std::vector<Hkey> keys((size_t)n, (Hkey)NULL);

          EngReadObjectVectorKeys(mData->eng.get(), var_name, &keys[0], n);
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

HalconCpp::HTuple HDevProgramCall::GetCtrlVarTuple(size_t var_idx)
{
  HalconCpp::HTuple value;

  if (mData == NULL || mData->eng.get() == NULL)
  {
    /* an empty program holds no variables, so every index is out of range;
       the shipped engine raises this instead of answering an empty tuple */
    char msg[256];

    snprintf(msg, sizeof(msg),
             "In program '' index of iconic variable out of range: idx=%d",
             (int)var_idx);
    throw HDevEngineException(msg, HDevEngineException::Exception, "", -1, "",
                              4);
  }
  {
    const char* name = NthCtrlVarName(mData->eng.get(), var_idx);

    if (name == NULL)
    {
      /* the shipped engine reports an out of range index instead of answering
         an empty tuple; error_handling case 2 relies on the exception */
      char msg[256];

      snprintf(msg, sizeof(msg),
               "In program '' index of iconic variable out of range: idx=%d",
               (int)var_idx);
      throw HDevEngineException(msg, HDevEngineException::Exception, "", -1,
                                "", 4);
    }
    {
      Htuple tmp = HCTUPLE_INITIALIZER;

      /* HTuple(tmp, true) takes ownership, so destroying tmp afterwards freed
         the very block the returned tuple points at and every value came back
         empty.  Only the failed case needs the cleanup. */
      if (EngGetTuple(mData->eng.get(), name, &tmp))
        value = HalconCpp::HTuple(tmp, true);
      else
        F_destroy_tuple(&tmp);
    }
  }
  return value;
}

HalconCpp::HTuple HDevProgramCall::GetCtrlVarTuple(const char* var_name)
{
  HalconCpp::HTuple value;

  if (mData == NULL || mData->eng.get() == NULL || var_name == NULL)
    return value;
  {
    Htuple tmp = HCTUPLE_INITIALIZER;

    if (EngGetTuple(mData->eng.get(), var_name, &tmp))
      value = HalconCpp::HTuple(tmp, true);
    else if (EngVarState(mData->eng.get(), var_name) == 1)
      HtsThrowIfUninitialised(mData->eng.get(),
                              mData->core.get() != NULL
                                  ? mData->core->name.c_str()
                                  : "",
                              var_name, false);
    else
    {
      /* An unknown name throws, it does not answer an empty tuple: hrun relies
         on the exception for "no ctrl variable found (error #4)" and for
         -c "not defined (error #4)".  The wording is the shipped one. */
      F_destroy_tuple(&tmp);
      {
        std::string msg = "no ctrl variable with name='";

        msg += var_name;
        msg += "' in main procedure found";
        throw HDevEngineException(msg.c_str(), HDevEngineException::Exception,
                                  "", -1, "", 4, HalconCpp::HTuple());
      }
    }
  }
  return value;
}

HalconCpp::HTupleVector HDevProgramCall::GetCtrlVarVector(size_t var_idx)
{
  (void)var_idx;
  return HalconCpp::HTupleVector((Hlong)0);
}

HalconCpp::HTupleVector HDevProgramCall::GetCtrlVarVector(const char* var_name)
{
  /* Same shape as GetIconicVarVector: the variable's dimension decides the
     result's dimension, the result is cleared, then filled from the last index
     down. GTupleVector is declared dimension="2", so a fixed 1 here would put
     the dimension and the contents out of step. */
  HalconCpp::HTupleVector out((Hlong)1);

  if (mData == NULL || mData->eng.get() == NULL || var_name == NULL)
    return out;
  {
    int dim = EngVectorDim(mData->eng.get(), var_name);

    if (dim < 1)
      return out;
    {
      HalconCpp::HTupleVector result((Hlong)dim);

      result.AssertDimension(dim);
      result.Clear();
      {
        int n = EngReadTupleVectorTuples(mData->eng.get(), var_name, NULL, 0);

        if (n > 0)
        {
          std::vector<Htuple> raw((size_t)n);

          EngReadTupleVectorTuples(mData->eng.get(), var_name, &raw[0], n);
          for (int i = n - 1; i >= 0; i--)
          {
            HalconCpp::HTuple t(raw[(size_t)i], true);

            if (dim == 1)
              result[i].T() = t;
            else
            {
              /* Multi dimensional: the leaf tuples are wrapped in their own
                 1 dimensional sub vector, matching the fill recursion. */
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

void HDevProgramCall::GetCtrlVarTuple(size_t var_idx, HalconCpp::HTuple* tuple)
{
  if (tuple != NULL)
    *tuple = GetCtrlVarTuple(var_idx);
}

void HDevProgramCall::GetCtrlVarTuple(const char* var_name,
                                      HalconCpp::HTuple* tuple)
{
  if (tuple != NULL)
    *tuple = GetCtrlVarTuple(var_name);
}

} // namespace HDevEngineCpp
