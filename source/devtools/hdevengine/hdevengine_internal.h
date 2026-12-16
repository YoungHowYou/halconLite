/*****************************************************************************
 * hdevengine_internal.h -- shared state of the HDevEngineCpp implementation
 *****************************************************************************
 *
 * HDevEngineCpp.h declares every class with the HDEV_PD macro, i.e.
 *
 *     private: class Data; Data* mData
 *
 * The macro is guarded by #ifndef, so including the header with HDEV_PD defined
 * makes mData public and lets the implementation reach it without touching the
 * published header. That is the whole reason this translation unit defines the
 * macro before the include below.
 *
 * The objects handed out by the API (HDevProgram, HDevProcedure, ...) are value
 * types that share one heap object, exactly like the shipped build: copying a
 * HDevProgram must not reload the file and must not duplicate the engine state.
 * ProgramCore / ProcedureCore are the shared pieces.
 *****************************************************************************/

#ifndef HALCONLITE_HDEVENGINE_INTERNAL_H
#define HALCONLITE_HDEVENGINE_INTERNAL_H

#include "halconcpp/HalconCpp.h"

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#ifndef HDEV_PD
#  define HDEV_PD public: class Data; Data* mData
#endif

#include "hdevengine/HDevEngineCpp.h"

#include "hengine.h"

/* HDevEngineCpp.h publishes HDevEngine..HDevOperatorImplCpp only. The shipped
   DLL additionally exports HDevParseError, HDevParseErrors,
   HDevProgramGenerator and a global-namespace HDevOperatorImpl base, so their
   declarations live here and their decorated names match the baseline. */
/* The decorated name is AEBVHDevParseErrorImpl@@, i.e. the impl detail sits in
   the global namespace, not inside HDevEngineCpp. */
class HDevParseErrorImpl
{
public:
  std::string message;
};

namespace HDevEngineCpp
{
class HDevParseError
{
public:
  HDevParseError();
  HDevParseError(const HDevParseError& e);
  HDevParseError(const HDevParseErrorImpl& impl);
  ~HDevParseError();
  HDevParseError& operator=(const HDevParseError& e);

  std::string message;
};

class HDevParseErrors
{
public:
  class Data
  {
  public:
    std::vector<HDevParseError> items;
  };

  HDevParseErrors();
  HDevParseErrors(const HDevParseErrors& e);
  HDevParseErrors(const Data& data);
  virtual ~HDevParseErrors();
  HDevParseErrors& operator=(const HDevParseErrors& e);

  void                  add(const HDevParseError& e);
  const HDevParseError* at(unsigned int i);
  void                  eraseAll();
  size_t                size();

  Data* mData;
};

class HDevProgramGenerator
{
public:
  HDevProgramGenerator& operator=(const HDevProgramGenerator&);
  HDevProgramGenerator& operator=(HDevProgramGenerator&&);

  static HDevProgram GenerateProgram(HDevParseErrors& errors, const char* xml);
  static HDevProcedure GenerateProcedureFromXml(HDevParseErrors& errors,
                                               const char* xml);
};

namespace internal
{

/* One loaded .hdev file. Shared between every HDevProgram / HDevProcedure that
   refers to it; EngProgram is immutable after parsing, so sharing is safe. The
   engine object is per call (EngEngine owns variables), not per program. */
struct ProgramCore
{
  EngProgram* prog;
  std::string name;
  /* The path the file was opened with, forward slashes.  HDevEngineException::
     ExecProcedureName() reports "main (C:/dir/x.hdev)" -- the shipped hrun puts
     that string in front of "@<line>" (format string at 0x14004B088). */
  std::string path;

  ProgramCore() : prog(NULL) {}
  ~ProgramCore()
  {
    if (prog != NULL)
      EngFreeProgram(prog);
  }
  ProgramCore(const ProgramCore&) = delete;
  ProgramCore& operator=(const ProgramCore&) = delete;
};

/* Process wide engine settings. HDevEngine objects are thin handles on this,
   matching the header's note that "all changes made to one HDevEngine instance
   are global for all .dev programs". */
struct EngineState
{
  std::vector<std::string> procedure_paths;
  HalconCpp::HTuple       global_ctrl_names;
  HalconCpp::HTuple       global_iconic_names;
  /* Attributes are kept in a map rather than in two concatenated HTuples:
     this tree's halconcpp returns an empty tuple from TupleConcat (measured),
     so the TupleConcat based version silently stored nothing and every
     SetEngineAttribute was lost -- which made `hrun -P` fail on scripts the
     default mode ignores. */
  std::map<std::string, HalconCpp::HTuple> attributes;

  /* HDevEngine::GetGlobalIconicVarObject and friends read from these. Objects
     and tuples live for the whole process, which is what "global" means here. */
  std::vector<std::pair<std::string, HalconCpp::HObject> > global_objects;
  std::vector<std::pair<std::string, HalconCpp::HTuple> >  global_tuples;
  std::vector<std::pair<std::string, HalconCpp::HObjectVector> > global_object_vectors;
  std::vector<std::pair<std::string, HalconCpp::HTupleVector> >  global_tuple_vectors;

  HDevOperatorImplCpp* op_impl;
  bool                            debug_server;

  static EngineState& Get();

  EngineState();
  HalconCpp::HTuple AttributeNames() const;
  HalconCpp::HTuple AttributeValues() const;
  bool               FindAttribute(const char* name, HalconCpp::HTuple* value) const;
  void               SetAttribute(const char* name, const HalconCpp::HTuple& value);

  HalconCpp::HObject* FindObject(const char* name);
  HalconCpp::HTuple*  FindTuple(const char* name);
  HalconCpp::HObjectVector* FindObjectVector(const char* name);
  HalconCpp::HTupleVector*  FindTupleVector(const char* name);
};

/* Parse a file into a ProgramCore, or return NULL. `err` receives the message
   the parser produced. */
std::shared_ptr<ProgramCore> LoadProgram(char const* file_name,
                                        std::string* err);

/* Same, but a procedure that fails to parse is dropped instead of failing the
   whole file. An external .hdpl library holds dozens of procedures; one
   unsupported statement must not hide the procedure that was asked for. */
std::shared_ptr<ProgramCore> LoadProgramPartial(char const* file_name,
                                               std::string* err);

/* Push EngineState::procedure_paths into the interpreter, which owns the
   name-to-file search (hprocpath.c). */
void SyncProcedurePath();

/* Main procedure name of a program: the first procedure the parser recorded. */
char const* MainProcedure(ProgramCore const& core);

/* Throw the HDevEngineException the shipped runtime raises for a file that
   cannot be loaded. */
void ThrowFileError(char const* file_name, std::string const& why);

/* hrun -P: fail while loading when a line cannot be compiled. */
void CheckLines(ProgramCore const& core);


/* Procedure parameter description, filled from the .hdev interface section. */
struct ParamDesc
{
  std::string name;
  char        kind;   /* 'I' 'O' 'i' 'o' */
  int         dim;    /* 0 scalar, n > 0 vector of that depth */
};

/* Fill `out` with the parameters of one procedure of a program. */
void ProcedureParams(ProgramCore const& core, char const* proc_name,
                     std::vector<ParamDesc>* out);

/* Translate an engine failure into the exception the API contract promises. */
void CheckRun(Herror err, EngEngine* eng, char const* proc_name,
              char const* prog_path);

/* Each class keeps its Data in its own translation unit, so the shared pieces
   are reached through these accessors rather than through the opaque pointer. */
std::shared_ptr<ProgramCore> ProgramCoreOf(HDevProgram const& prog);

/* Name of the i-th (1-based) procedure parameter of one kind, or NULL. */
char const* ParamName(ProgramCore const& core, char const* proc_name,
                      char kind, int idx1based);

/* Convert an HObjectVector / HTupleVector to the flat object / tuple the engine
   sees, and back. A vector with one element degrades to that element. */
HalconCpp::HObject VectorToObject(HalconCpp::HObjectVector const& v);
HalconCpp::HTuple  VectorToTuple(HalconCpp::HTupleVector const& v);

} // namespace internal
} // namespace HDevEngineCpp

/* Global-namespace legacy base of HDevEngineCpp::HDevOperatorImplCpp. Its
   signatures use the C types (Hctuple by value, Hobject as Hobject), recovered
   with undname: they are the pre-C++-interface forms of the same dev_* hooks. */
class HDevOperatorImpl
{
public:
  HDevOperatorImpl();
  HDevOperatorImpl(const HDevOperatorImpl& other);
  virtual ~HDevOperatorImpl();
  HDevOperatorImpl& operator=(const HDevOperatorImpl& other);

  virtual int DevClearWindow(void);
  virtual int DevCloseWindow(void);
  virtual int DevDispText(Hctuple, Hctuple, Hctuple, Hctuple, Hctuple, Hctuple,
                          Hctuple);
  virtual int DevDisplay(Hobject object);
  virtual int DevGetWindow(Hctuple* win_id);
  virtual int DevOpenWindow(Hctuple, Hctuple, Hctuple, Hctuple, Hctuple,
                            Hctuple* win_id);
  virtual int DevSetColor(Hctuple);
  virtual int DevSetColored(Hctuple);
  virtual int DevSetContourStyle(Hctuple);
  virtual int DevSetDraw(Hctuple);
  virtual int DevSetLineWidth(Hctuple);
  virtual int DevSetLut(Hctuple);
  virtual int DevSetPaint(Hctuple);
  virtual int DevSetPart(Hctuple, Hctuple, Hctuple, Hctuple);
  virtual int DevSetShape(Hctuple);
  virtual int DevSetWindow(Hctuple);
  virtual int DevSetWindowExtents(Hctuple, Hctuple, Hctuple, Hctuple);
};

#endif /* HALCONLITE_HDEVENGINE_INTERNAL_H */
