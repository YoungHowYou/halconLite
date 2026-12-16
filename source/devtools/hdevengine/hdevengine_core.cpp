/*****************************************************************************
 * hdevengine_core.cpp -- shared plumbing of the HDevEngineCpp API
 *****************************************************************************
 *
 * The parser and interpreter live in source/devtools/hengine. This file is the
 * glue: load a .hdev once per file, expose the procedure signature the HDevelop
 * interface block declares, and turn an interpreter failure into the
 * HDevEngineException the API promises.
 *****************************************************************************/

#include "hdevengine_internal.h"
#include "hprocpath.h"

/* The parser's own AST types; the interpreter's variable store stays private. */
#include "hengine_internal.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace HDevEngineCpp
{
namespace internal
{

EngineState& EngineState::Get()
{
  static EngineState state;

  return state;
}

/* "main" is the procedure HDevelop runs, and a file that has none runs
   nothing: measured, `hrun -d <script with only init/cleanup/Worker>` prints
   nothing and exits 0, while returning the FIRST procedure here executed init
   and dumped its variables instead. */
char const* MainProcedure(ProgramCore const& core)
{
  int n;
  int i;

  if (core.prog == NULL)
    return "";
  n = EngProcCount(core.prog);
  for (i = 0; i < n; i++)
  {
    char const* nm = EngProcName(core.prog, i);

    if (nm != NULL && strcmp(nm, "main") == 0)
      return nm;
  }
  return "";
}

std::shared_ptr<ProgramCore> LoadProgram(char const* file_name,
                                        std::string* err)
{
  if (file_name == NULL)
  {
    if (err != NULL)
      *err = "no file name";
    return std::shared_ptr<ProgramCore>();
  }

  char               message[256];
  std::shared_ptr<ProgramCore> core(new ProgramCore());

  message[0] = '\0';
  core->prog = EngParseFile(file_name, message, (int)sizeof(message));
  if (core->prog == NULL)
  {
    if (err != NULL)
      *err = message[0] != '\0' ? message : "cannot load the program";
    return std::shared_ptr<ProgramCore>();
  }
  core->name = file_name;
  return core;
}

std::shared_ptr<ProgramCore> LoadProgramPartial(char const* file_name,
                                                std::string* err)
{
  if (file_name == NULL)
  {
    if (err != NULL)
      *err = "no file name";
    return std::shared_ptr<ProgramCore>();
  }

  char                         message[256];
  std::shared_ptr<ProgramCore> core(new ProgramCore());

  message[0] = '\0';
  core->prog = EngParseFilePartial(file_name, message, (int)sizeof(message));
  if (core->prog == NULL)
  {
    if (err != NULL)
      *err = message[0] != '\0' ? message : "cannot load the program";
    return std::shared_ptr<ProgramCore>();
  }
  core->name = file_name;
  return core;
}

/* Keep the interpreter's own procedure path in step with the C++ side: the
   engine resolves an unknown name through it, and HDevEngine owns the list. */
void SyncProcedurePath()
{
  std::vector<std::string> const& paths = EngineState::Get().procedure_paths;
  std::string                     joined;

  for (size_t i = 0; i < paths.size(); i++)
  {
    if (!joined.empty())
      joined += ';';
    joined += paths[i];
  }
  EngSetProcedurePath(joined.c_str());
}

/* The two engine attributes the shipped hrun sets in sub_1400022C0 decide
   whether a line the engine cannot compile is ignored:
 *
 *   SetEngineAttribute("ignore_unresolved_lines", "true")   (default, -P off)
 *   SetEngineAttribute("ignore_invalid_lines",    "true")
 *
 * With -P hrun sets NEITHER, so this layer's own default has to be "report".
 * A program that has such lines then fails while LOADING, which is what the
 * shipped runtime does: hrun never gets to run a statement.
 *
 * Measured output shape (hrun -P):
 *     Error loading <path>: Error(s) in procedure 'main': \n
 *     there are invalid program lines: 8, 9, 7
 * The order of a multi entry list is not stable in the shipped build either
 * (it walks an unordered container), so ascending order is used here. */
void CheckLines(ProgramCore const& core)
{
  HalconCpp::HTuple      v;
  bool                   ignore = false;
  char                   err[256];
  EngEngine*             eng;
  int                    n;
  int                    i;
  int                    unresolved = 0;
  int                    invalid    = 0;
  std::string            msg;

  if (EngineState::Get().FindAttribute("ignore_unresolved_lines", &v) &&
      v.Length() > 0 && v[0].S().TextA() != NULL &&
      strcmp(v[0].S().TextA(), "true") == 0)
    ignore = true;
  if (ignore)
    return;
  if (core.prog == NULL)
    return;
  err[0] = '\0';
  eng    = EngCreate(core.prog, err, (int)sizeof(err));
  if (eng == NULL)
    return;
  /* A name the parser could not resolve is not necessarily an error: it may be
     an external procedure from the engine's procedure path, which the parser
     does not consult. use_vector_variables.hdev calls use_vector_variables this
     way, and the official example loads it with SetProcedurePath pointing at
     examples/hdevengine/procedures. Names that no path provides still count. */
  {
    std::string joined;

    {
      std::vector<std::string> const& paths =
          EngineState::Get().procedure_paths;

      for (size_t k = 0; k < paths.size(); k++)
      {
        if (!joined.empty())
          joined += ';';
        joined += paths[k];
      }
    }
    EngPredeclareProgram(eng);
    n = EngBadLineCount(eng);
    for (i = 0; i < n; i++)
    {
      int         kind  = 0;
      char const* bname = NULL;

      EngBadLineAt(eng, i, &kind, NULL, &bname);
      if (kind == 0 && bname != NULL && !joined.empty())
      {
        char file[HTS_MAX_PROC_PATH];

        if (HtsFindProcedureFile(joined.c_str(), bname, file,
                                 (int)sizeof(file)))
          continue;
      }
      if (kind == 0)
        unresolved++;
      else
        invalid++;
    }
  }
  if (unresolved == 0 && invalid == 0)
  {
    EngDestroy(eng);
    return;
  }
  msg  = "Error(s) in procedure '";
  msg += MainProcedure(core);
  msg += "': \n";
  if (unresolved > 0)
  {
    bool first = true;

    msg += unresolved == 1 ? "there is an unresolved procedure call"
                           : "there are unresolved procedure calls";
    for (i = 0; i < n; i++)
    {
      int         kind = 0;
      int         index = 0;
      char const* name = NULL;

      EngBadLineAt(eng, i, &kind, &index, &name);
      if (kind != 0)
        continue;
      msg += first ? ": " : ", ";
      msg += std::to_string(index);
      msg += ": ";
      msg += name != NULL ? name : "?";
      first = false;
    }
  }
  else
  {
    bool first = true;

    msg += invalid == 1 ? "there is an invalid program line"
                        : "there are invalid program lines";
    for (i = 0; i < n; i++)
    {
      int kind = 0;
      int index = 0;

      EngBadLineAt(eng, i, &kind, &index, NULL);
      msg += first ? ": " : ", ";
      msg += std::to_string(index);
      first = false;
    }
  }
  EngDestroy(eng);
  throw HDevEngineException(msg.c_str(), HDevEngineException::ExceptionFile,
                            "", -1, "", H_MSG_VOID, HalconCpp::HTuple());
}

void ThrowFileError(char const* file_name, std::string const& why)
{
  /* Category ExceptionFile, and the name is folded into the message because
     the published interface has no separate field for it. */
  std::string message = why;

  if (file_name != NULL && *file_name != '\0')
  {
    message += " (";
    message += file_name;
    message += ")";
  }
  throw HDevEngineException(message.c_str(),
                            HDevEngineException::ExceptionFile, "", -1, "",
                            H_MSG_VOID, HalconCpp::HTuple());
}

void ProcedureParams(ProgramCore const& core, char const* proc_name,
                     std::vector<ParamDesc>* out)
{
  if (out == NULL)
    return;
  out->clear();
  if (core.prog == NULL || proc_name == NULL)
    return;

  for (int i = 0; i < core.prog->proc_count; i++)
  {
    EngProc const& pr = core.prog->procs[i];

    if (pr.name == NULL || strcmp(pr.name, proc_name) != 0)
      continue;
    for (int k = 0; k < pr.param_count; k++)
    {
      ParamDesc d;

      d.name = pr.params[k].name != NULL ? pr.params[k].name : "";
      d.kind = pr.params[k].kind;
      /* The declared <par dimension="n"/> depth. Without it every
         Get*ParamDimension answers 0 and a caller builds a dimension 0 vector
         and indexes it, which raises HVectorAccessException. */
      d.dim  = pr.params[k].dim;
      out->push_back(d);
    }
    return;
  }
}

/* Vector parameters are a HDevelop 12+ container the interpreter does not
   model: procedure parameters here are single values. Accepting a vector would
   silently flatten it, so the value that reaches the interpreter is empty and
   the caller sees its input ignored -- the same observable behaviour as passing
   an unsupported type. */
HalconCpp::HObject VectorToObject(HalconCpp::HObjectVector const&)
{
  return HalconCpp::HObject();
}

HalconCpp::HTuple VectorToTuple(HalconCpp::HTupleVector const&)
{
  return HalconCpp::HTuple();
}

/* The uncaught report the shipped hrun prints comes from its FUN_140005BC0,
   which formats 0x14004B088 "  Error #%u in %s@%d: %s\n" from
   HalconErrorCode(), ExecProcedureName(), ProgLineNum() and Message().
   Measured against the shipped DLL, Message() is built as

     <Exception[3]>  in procedure: '<proc>' line: <line>, <operator>: <text>

   where <text> is "\n" plus the operator message and is left out when that
   message is the same as Exception[3] -- open_file answers 5215 with
   "LITE operator error  in procedure: 'main' line: 3, open_file: \nError
   while opening the file", while an assign_at failure answers 21063 with
   "Wrong value type of control parameter  in procedure: 'main' line: 12,
   assign_at: " and no tail.  ExecProcedureName() is "<proc> (<script path>)". */
extern "C" char const* HtsErrorText(int code);

void CheckRun(Herror err, EngEngine* eng, char const* proc_name,
              char const* prog_path)
{
  if (err == H_MSG_OK)
    return;

  {
    const char*  head     = EngLastDetail(eng);
    const char*  op       = EngLastOperator(eng);
    Herror       sub      = EngLastSubCode(eng);
    Herror       outer    = EngLastCode(eng);
    Herror       code;
    std::string  message;
    std::string  proc_id;
    std::string  first_line;
    std::string  tail;
    char         where[512];

    if (head == NULL)
      head = "";
    if (op == NULL)
      op = "";
    if (proc_name == NULL)
      proc_name = "";

    /* Exception[1] carries the code of the failing step and 21000 is the
       "no sub code" sentinel; the uncaught report prefers the step code.
       Measured: an assign_at with a real index reports 21063 while
       Exception[0] is 1201, and open_file reports 5215 with Exception[1]
       equal to 21000. */
    code = (sub != H_MSG_VOID && sub != 21000) ? sub
                                : (outer != H_MSG_VOID ? outer : err);

    /* Exception[3] is "<headline>\n<details>".  The report puts the headline
       in front of "  in procedure:" and the details after it; when there are
       no details the operator message of the code is used instead. */
    {
      std::string d(head);
      size_t      nl = d.find('\n');

      if (nl == std::string::npos)
        first_line = d;
      else
      {
        first_line = d.substr(0, nl);
        tail       = d.substr(nl + 1);
      }
    }
    if (tail.empty())
    {
      const char* t = HtsErrorText((int)code);

      if (t != NULL && t[0] != '\0' && first_line != t)
        tail = t;
    }

    snprintf(where, sizeof(where), "  in procedure: '%s' line: %d, %s: ",
             proc_name, EngLastLine(eng), op);
    message  = first_line;
    message += where;
    if (!tail.empty())
    {
      message += "\n";
      message += tail;
    }

    proc_id = proc_name;
    if (prog_path != NULL && prog_path[0] != '\0')
    {
      proc_id += " (";
      proc_id += prog_path;
      proc_id += ")";
    }

    throw HDevEngineException(message.c_str(),
                              HDevEngineException::ExceptionCall,
                              proc_id.c_str(), EngLastLine(eng), op, code,
                              HalconCpp::HTuple());
  }
}

} // namespace internal
} // namespace HDevEngineCpp
