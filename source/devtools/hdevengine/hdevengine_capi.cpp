/*****************************************************************************
 * hdevengine_capi.cpp -- the HCen* C interface
 *****************************************************************************
 *
 * The shipped DLL exports 104 plain C entry points next to the C++ classes, so
 * that a C binding can reach the engine without C++ name mangling.
 *
 * Signatures are not published in HDevEngineCpp.h, so they were recovered from
 * the shipped assembly (docs/decomp/hdevenginecpp.dll/HC/*.md); the table with
 * the evidence for every parameter is in
 * docs/decomp/hdevenginecpp.dll/recovered/hcen_api.md.  Two facts hold for all
 * of them and are what the earlier placeholder bodies got wrong:
 *
 *   - every entry point returns Herror, H_MSG_OK == 2 (each shipped body ends
 *     with "mov eax, 2"), never a heap pointer;
 *   - every "Create" writes its object through a void** out parameter, and
 *     every "Destroy" is the scalar deleting destructor of the object it is
 *     handed (shipped: "mov rax,[rcx]; mov edx,1; call [rax]").
 *
 * The rest is a thin forward to the C++ classes: each HCen name has exactly one
 * C++ method of the same shape (HCenProcGetInfo -> HDevProcedure::GetInfo,
 * HCenSetInputCtrlParamTupleIndex -> SetInputCtrlParamTuple(int, ...), ...).
 *
 * Objects created here are owned by the caller and released by the matching
 * Destroy.  They are opaque to the caller, so the concrete C++ type only has to
 * agree inside this DLL.
 *****************************************************************************/

#include "halconcpp/HalconCpp.h"
#include "hdevengine/HDevEngineCpp.h"

#include <string>

using namespace HDevEngineCpp;

namespace
{

/* The shipped engine keeps the last failure per thread and reports it through
   HCenGetLastException; the C++ classes report through exceptions instead. */
/* Measured: every failure path of a shipped HCen entry returns -1
   (0xFFFFFFFF).  H_MSG_FAIL is 5 in the HALCON C API and is what these
   entries do *not* answer. */
#define HCEN_FAIL ((Herror)-1)

thread_local Herror      g_last_code = H_MSG_OK;
thread_local std::string g_last_message;

Herror Store(Herror code, const char* message)
{
  g_last_code    = code;
  g_last_message = message != NULL ? message : "";
  return code;
}

/* Measured against the shipped build: HCenGetCtrlVarTupleName on an unknown
   variable answers HCEN_FAIL (0xFFFFFFFF), not the HALCON error code that
   the C++ layer raised.  The concrete code stays readable through
   HCenGetLastException, which is what the C API exposes it for. */
Herror StoreException(const HDevEngineException& e)
{
  g_last_code    = (Herror)e.HalconErrorCode();
  g_last_message = e.Message() != NULL ? e.Message() : "";
  return HCEN_FAIL;
}

/* Every entry point funnels through here: a caller of a C API has no way to
   catch a C++ exception, so none may cross the boundary. */
template <class Body>
Herror Guard(Body body)
{
  try
  {
    body();
    return H_MSG_OK;
  }
  catch (HDevEngineException& e)
  {
    return StoreException(e);
  }
  catch (...)
  {
    return Store(HCEN_FAIL, "unknown exception");
  }
}

template <class T> T* As(void* handle) { return static_cast<T*>(handle); }

} // namespace

extern "C"
{

/* -------------------------------------------------------------- Create --- */

/* HCenCreateEngine(void** out): the shipped body allocates a 0x10 byte wrapper
   around a 0x38 byte HDevEngineImpl held by HbSmartPtr. */
Herror HCenCreateEngine(void** engine)
{
  if (engine == NULL)
    return Store(HCEN_FAIL, "HCenCreateEngine: null output pointer");
  return Guard([&] { *engine = static_cast<void*>(new HDevEngine()); });
}

Herror HCenCreateImplementation(void* a, void* b, void* c, void** out)
{
  (void)a;
  (void)b;
  (void)c;
  if (out == NULL)
    return Store(HCEN_FAIL, "HCenCreateImplementation: null output pointer");
  /* 0x90 bytes in the shipped build: an operator implementation, which the
     caller installs with HCenSetHDevOperatorImpl. */
  return Guard([&] { *out = static_cast<void*>(new HDevOperatorImplCpp()); });
}

/* HCenCreateObjectVector(int n, void** out): the shipped body copies ecx with
   "mov ebx,ecx", so the first argument is an int length, not a pointer. */
Herror HCenCreateObjectVector(int length, void** out)
{
  if (out == NULL)
    return Store(HCEN_FAIL, "HCenCreateObjectVector: null output pointer");
  return Guard([&] {
    *out = static_cast<void*>(
        new HalconCpp::HObjectVector((Hlong)(length > 0 ? length : 0)));
  });
}

Herror HCenCreateTupleVector(int length, void** out)
{
  if (out == NULL)
    return Store(HCEN_FAIL, "HCenCreateTupleVector: null output pointer");
  return Guard([&] {
    *out = static_cast<void*>(
        new HalconCpp::HTupleVector((Hlong)(length > 0 ? length : 0)));
  });
}

Herror HCenCreateProgram(void** out)
{
  if (out == NULL)
    return Store(HCEN_FAIL, "HCenCreateProgram: null output pointer");
  return Guard([&] { *out = static_cast<void*>(new HDevProgram()); });
}

Herror HCenCreateProcedure(void** out)
{
  if (out == NULL)
    return Store(HCEN_FAIL, "HCenCreateProcedure: null output pointer");
  return Guard([&] { *out = static_cast<void*>(new HDevProcedure()); });
}

/* HCenCreateProgramCall(HDevProgram* prog, void** out) */
Herror HCenCreateProgramCall(void* program, void** out)
{
  if (out == NULL)
    return Store(HCEN_FAIL, "HCenCreateProgramCall: null output pointer");
  return Guard([&] {
    *out = static_cast<void*>(
        new HDevProgramCall(*As<HDevProgram>(program)));
  });
}

/* HCenCreateProcedureCall(HDevProcedure* proc, void** out) */
Herror HCenCreateProcedureCall(void* procedure, void** out)
{
  if (out == NULL)
    return Store(HCEN_FAIL, "HCenCreateProcedureCall: null output pointer");
  return Guard([&] {
    *out = static_cast<void*>(
        new HDevProcedureCall(*As<HDevProcedure>(procedure)));
  });
}

/* ------------------------------------------------------------- Destroy --- */

/* The shipped body of every Destroy is "if (rcx) { rax=[rcx]; edx=1; call
   [rax] }" -- the scalar deleting destructor, which is what delete does for a
   class with a virtual destructor.  All of these have one. */

Herror HCenDestroyEngine(void* h)         { delete As<HDevEngine>(h); return H_MSG_OK; }
Herror HCenDestroyImplementation(void* h) { delete As<HDevOperatorImplCpp>(h); return H_MSG_OK; }
Herror HCenDestroyObjectVector(void* h)   { delete As<HalconCpp::HObjectVector>(h); return H_MSG_OK; }
Herror HCenDestroyTupleVector(void* h)    { delete As<HalconCpp::HTupleVector>(h); return H_MSG_OK; }
Herror HCenDestroyProgram(void* h)        { delete As<HDevProgram>(h); return H_MSG_OK; }
Herror HCenDestroyProcedure(void* h)      { delete As<HDevProcedure>(h); return H_MSG_OK; }
Herror HCenDestroyProgramCall(void* h)    { delete As<HDevProgramCall>(h); return H_MSG_OK; }
Herror HCenDestroyProcedureCall(void* h)  { delete As<HDevProcedureCall>(h); return H_MSG_OK; }

/* The shipped entry is a bare tail call to 0x18000AA40 and answers 0
   (measured), not H_MSG_OK like the rest of the family. */
Herror HCenFinalizeEngineLibrary(void) { return 0; }
/* -------------------------------------------------------------- engine --- */

/* HCenSetProcedurePath / HCenAddProcedurePath: the shipped bodies check
   "[rcx+8] != 0" (the engine's mData) and then forward the *second* argument;
   the engine object itself is only used for that check. */
Herror HCenSetProcedurePath(void* engine, const char* path)
{
  if (engine == NULL || path == NULL)
    return Store(HCEN_FAIL, "HCenSetProcedurePath: null argument");
  return Guard([&] { As<HDevEngine>(engine)->SetProcedurePath(path); });
}

Herror HCenAddProcedurePath(void* engine, const char* path)
{
  if (engine == NULL || path == NULL)
    return Store(HCEN_FAIL, "HCenAddProcedurePath: null argument");
  return Guard([&] { As<HDevEngine>(engine)->AddProcedurePath(path); });
}

Herror HCenUnloadAllProcedures(void* engine)
{
  if (engine == NULL)
    return Store(HCEN_FAIL, "HCenUnloadAllProcedures: null engine");
  return Guard([&] { As<HDevEngine>(engine)->UnloadAllProcedures(); });
}

Herror HCenUnloadProcedure(void* engine, const char* name)
{
  if (engine == NULL || name == NULL)
    return Store(HCEN_FAIL, "HCenUnloadProcedure: null argument");
  return Guard([&] { As<HDevEngine>(engine)->UnloadProcedure(name); });
}

Herror HCenSetEngineAttribute(void* engine, const char* name, void* value)
{
  if (engine == NULL || name == NULL || value == NULL)
    return Store(HCEN_FAIL, "HCenSetEngineAttribute: null argument");
  return Guard([&] {
    As<HDevEngine>(engine)->SetEngineAttribute(
        name, *As<HalconCpp::HTuple>(value));
  });
}

Herror HCenGetEngineAttribute(void* engine, const char* name, void** out)
{
  if (engine == NULL || name == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenGetEngineAttribute: null argument");
  return Guard([&] {
    *out = static_cast<void*>(
        new HalconCpp::HTuple(As<HDevEngine>(engine)->GetEngineAttribute(name)));
  });
}

Herror HCenSetHDevOperatorImpl(void* engine, void* impl)
{
  if (engine == NULL)
    return Store(HCEN_FAIL, "HCenSetHDevOperatorImpl: null engine");
  return Guard([&] {
    As<HDevEngine>(engine)->SetHDevOperatorImpl(As<HDevOperatorImplCpp>(impl));
  });
}

Herror HCenStartDebugServer(void* engine)
{
  if (engine == NULL)
    return Store(HCEN_FAIL, "HCenStartDebugServer: null engine");
  return Guard([&] { As<HDevEngine>(engine)->StartDebugServer(); });
}

Herror HCenStopDebugServer(void* engine)
{
  if (engine == NULL)
    return Store(HCEN_FAIL, "HCenStopDebugServer: null engine");
  return Guard([&] { As<HDevEngine>(engine)->StopDebugServer(); });
}

/* ------------------------------------------------------------- program --- */

Herror HCenLoadProgram(void* program, const char* file_name)
{
  if (program == NULL || file_name == NULL)
    return Store(HCEN_FAIL, "HCenLoadProgram: null argument");
  return Guard([&] { As<HDevProgram>(program)->LoadProgram(file_name); });
}

Herror HCenLoadProcedure(void* procedure, const char* proc_name)
{
  if (procedure == NULL || proc_name == NULL)
    return Store(HCEN_FAIL, "HCenLoadProcedure: null argument");
  return Guard([&] { As<HDevProcedure>(procedure)->LoadProcedure(proc_name); });
}

Herror HCenLoadProcedureProgram(void* procedure, void* program,
                              const char* proc_name)
{
  if (procedure == NULL || program == NULL || proc_name == NULL)
    return Store(HCEN_FAIL, "HCenLoadProcedureProgram: null argument");
  return Guard([&] {
    As<HDevProcedure>(procedure)->LoadProcedure(*As<HDevProgram>(program),
                                                proc_name);
  });
}

Herror HCenLoadProcedureProgramName(void* procedure, const char* prog_name,
                                   const char* proc_name)
{
  if (procedure == NULL || prog_name == NULL || proc_name == NULL)
    return Store(HCEN_FAIL, "HCenLoadProcedureProgramName: null argument");
  return Guard([&] {
    As<HDevProcedure>(procedure)->LoadProcedure(prog_name, proc_name);
  });
}

Herror HCenProgCompileUsedProcedures(void* program, void* out)
{
  (void)out;
  if (program == NULL)
    return Store(HCEN_FAIL, "HCenProgCompileUsedProcedures: null program");
  return Guard([&] { As<HDevProgram>(program)->CompileUsedProcedures(); });
}

Herror HCenProcCompileUsedProcedures(void* procedure, void* out)
{
  (void)out;
  if (procedure == NULL)
    return Store(HCEN_FAIL, "HCenProcCompileUsedProcedures: null procedure");
  return Guard([&] { As<HDevProcedure>(procedure)->CompileUsedProcedures(); });
}

Herror HCenProgGetLocalProcedureNames(void* program, void** out)
{
  if (program == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenProgGetLocalProcedureNames: null argument");
  return Guard([&] {
    *out = static_cast<void*>(
        new HalconCpp::HTuple(As<HDevProgram>(program)->GetLocalProcedureNames()));
  });
}

Herror HCenProgGetUsedProcedureNames(void* program, void** out)
{
  if (program == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenProgGetUsedProcedureNames: null argument");
  return Guard([&] {
    *out = static_cast<void*>(
        new HalconCpp::HTuple(As<HDevProgram>(program)->GetUsedProcedureNames()));
  });
}

Herror HCenGetProcedureNames(void* engine, void** out)
{
  if (engine == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenGetProcedureNames: null argument");
  return Guard([&] {
    *out = static_cast<void*>(
        new HalconCpp::HTuple(As<HDevEngine>(engine)->GetProcedureNames()));
  });
}

Herror HCenGetLoadedProcedureNames(void* engine, void** out)
{
  if (engine == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenGetLoadedProcedureNames: null argument");
  return Guard([&] {
    *out = static_cast<void*>(
        new HalconCpp::HTuple(As<HDevEngine>(engine)->GetLoadedProcedureNames()));
  });
}

/* ------------------------------------------------------------- execute --- */

Herror HCenExecuteProgramCall(void* call)
{
  if (call == NULL)
    return Store(HCEN_FAIL, "HCenExecuteProgramCall: null call");
  return Guard([&] { As<HDevProgramCall>(call)->Execute(); });
}

Herror HCenExecuteProcedureCall(void* call)
{
  if (call == NULL)
    return Store(HCEN_FAIL, "HCenExecuteProcedureCall: null call");
  return Guard([&] { As<HDevProcedureCall>(call)->Execute(); });
}

Herror HCenResetProgramCall(void* call)
{
  if (call == NULL)
    return Store(HCEN_FAIL, "HCenResetProgramCall: null call");
  return Guard([&] { As<HDevProgramCall>(call)->Reset(); });
}

Herror HCenResetProcedureCall(void* call)
{
  if (call == NULL)
    return Store(HCEN_FAIL, "HCenResetProcedureCall: null call");
  return Guard([&] { As<HDevProcedureCall>(call)->Reset(); });
}

Herror HCenSetWaitForDebugConnectionProgramCall(void* call, int wait_once)
{
  if (call == NULL)
    return Store(HCEN_FAIL,
                 "HCenSetWaitForDebugConnectionProgramCall: null call");
  return Guard([&] {
    As<HDevProgramCall>(call)->SetWaitForDebugConnection(wait_once != 0);
  });
}

Herror HCenSetWaitForDebugConnectionProcedureCall(void* call, int wait_once)
{
  if (call == NULL)
    return Store(HCEN_FAIL,
                 "HCenSetWaitForDebugConnectionProcedureCall: null call");
  return Guard([&] {
    As<HDevProcedureCall>(call)->SetWaitForDebugConnection(wait_once != 0);
  });
}
/* ------------------------------------------- program / procedure call --- */

/* The shipped "Index" variants read the second argument with "movsxd rX,eXd"
   (an int), the "Name" variants take a const char*.  Both write a new object
   through the third argument. */
#define HCEN_BODY_INDEX(NAME, MAKER)                                        \
  if (call == NULL || out == NULL)                                          \
    return Store(HCEN_FAIL, NAME ": null argument");                        \
  return Guard([&] { *out = static_cast<void*>(MAKER((size_t)index)); });

#define HCEN_BODY_NAME(NAME, MAKER)                                         \
  if (call == NULL || name == NULL || out == NULL)                           \
    return Store(HCEN_FAIL, NAME ": null argument");                        \
  return Guard([&] { *out = static_cast<void*>(MAKER(name)); });

Herror HCenGetCtrlVarTupleIndex(void* call, int index, void** out)
{
  HCEN_BODY_INDEX("HCenGetCtrlVarTupleIndex",
                  [&](size_t i) { return new HalconCpp::HTuple(
                      As<HDevProgramCall>(call)->GetCtrlVarTuple(i)); })
}

Herror HCenGetCtrlVarTupleName(void* call, const char* name, void** out)
{
  HCEN_BODY_NAME("HCenGetCtrlVarTupleName",
                 [&](const char* n) { return new HalconCpp::HTuple(
                     As<HDevProgramCall>(call)->GetCtrlVarTuple(n)); })
}

Herror HCenGetCtrlVarVectorIndex(void* call, int index, void** out)
{
  HCEN_BODY_INDEX("HCenGetCtrlVarVectorIndex",
                  [&](size_t i) { return new HalconCpp::HTupleVector(
                      As<HDevProgramCall>(call)->GetCtrlVarVector(i)); })
}

Herror HCenGetCtrlVarVectorName(void* call, const char* name, void** out)
{
  HCEN_BODY_NAME("HCenGetCtrlVarVectorName",
                 [&](const char* n) { return new HalconCpp::HTupleVector(
                     As<HDevProgramCall>(call)->GetCtrlVarVector(n)); })
}

Herror HCenGetIconicVarObjectIndex(void* call, int index, void** out)
{
  HCEN_BODY_INDEX("HCenGetIconicVarObjectIndex",
                  [&](size_t i) { return new HalconCpp::HObject(
                      As<HDevProgramCall>(call)->GetIconicVarObject(i)); })
}

Herror HCenGetIconicVarObjectName(void* call, const char* name, void** out)
{
  HCEN_BODY_NAME("HCenGetIconicVarObjectName",
                 [&](const char* n) { return new HalconCpp::HObject(
                     As<HDevProgramCall>(call)->GetIconicVarObject(n)); })
}

Herror HCenGetIconicVarVectorIndex(void* call, int index, void** out)
{
  HCEN_BODY_INDEX("HCenGetIconicVarVectorIndex",
                  [&](size_t i) { return new HalconCpp::HObjectVector(
                      As<HDevProgramCall>(call)->GetIconicVarVector(i)); })
}

Herror HCenGetIconicVarVectorName(void* call, const char* name, void** out)
{
  HCEN_BODY_NAME("HCenGetIconicVarVectorName",
                 [&](const char* n) { return new HalconCpp::HObjectVector(
                     As<HDevProgramCall>(call)->GetIconicVarVector(n)); })
}

#define HCEN_SET_INPUT(NAME, CTYPE, METH, SEL)                              \
  if (call == NULL || value == NULL)                                        \
    return Store(HCEN_FAIL, NAME ": null argument");                        \
  return Guard([&] {                                                        \
    As<HDevProcedureCall>(call)->METH(SEL, *As<CTYPE>(value));              \
  });

Herror HCenSetInputCtrlParamTupleIndex(void* call, int index, void* value)
{
  HCEN_SET_INPUT("HCenSetInputCtrlParamTupleIndex", HalconCpp::HTuple, SetInputCtrlParamTuple, index)
}

Herror HCenSetInputCtrlParamTupleName(void* call, const char* name, void* value)
{
  HCEN_SET_INPUT("HCenSetInputCtrlParamTupleName", HalconCpp::HTuple, SetInputCtrlParamTuple, name)
}

Herror HCenSetInputCtrlParamVectorIndex(void* call, int index, void* value)
{
  HCEN_SET_INPUT("HCenSetInputCtrlParamVectorIndex", HalconCpp::HTupleVector, SetInputCtrlParamVector, index)
}

Herror HCenSetInputCtrlParamVectorName(void* call, const char* name, void* value)
{
  HCEN_SET_INPUT("HCenSetInputCtrlParamVectorName", HalconCpp::HTupleVector, SetInputCtrlParamVector, name)
}

Herror HCenSetInputIconicParamObjectIndex(void* call, int index, void* value)
{
  HCEN_SET_INPUT("HCenSetInputIconicParamObjectIndex", HalconCpp::HObject, SetInputIconicParamObject, index)
}

Herror HCenSetInputIconicParamObjectName(void* call, const char* name, void* value)
{
  HCEN_SET_INPUT("HCenSetInputIconicParamObjectName", HalconCpp::HObject, SetInputIconicParamObject, name)
}

Herror HCenSetInputIconicParamVectorIndex(void* call, int index, void* value)
{
  HCEN_SET_INPUT("HCenSetInputIconicParamVectorIndex", HalconCpp::HObjectVector, SetInputIconicParamVector, index)
}

Herror HCenSetInputIconicParamVectorName(void* call, const char* name, void* value)
{
  HCEN_SET_INPUT("HCenSetInputIconicParamVectorName", HalconCpp::HObjectVector, SetInputIconicParamVector, name)
}

Herror HCenGetOutputCtrlParamTupleIndex(void* call, int index, void** out)
{
  HCEN_BODY_INDEX("HCenGetOutputCtrlParamTupleIndex",
                  [&](int i) { return new HalconCpp::HTuple(
                      As<HDevProcedureCall>(call)->GetOutputCtrlParamTuple(i)); })
}

Herror HCenGetOutputCtrlParamTupleName(void* call, const char* name, void** out)
{
  HCEN_BODY_NAME("HCenGetOutputCtrlParamTupleName",
                 [&](const char* n) { return new HalconCpp::HTuple(
                     As<HDevProcedureCall>(call)->GetOutputCtrlParamTuple(n)); })
}

Herror HCenGetOutputCtrlParamVectorIndex(void* call, int index, void** out)
{
  HCEN_BODY_INDEX("HCenGetOutputCtrlParamVectorIndex",
                  [&](int i) { return new HalconCpp::HTupleVector(
                      As<HDevProcedureCall>(call)->GetOutputCtrlParamVector(i)); })
}

Herror HCenGetOutputCtrlParamVectorName(void* call, const char* name, void** out)
{
  HCEN_BODY_NAME("HCenGetOutputCtrlParamVectorName",
                 [&](const char* n) { return new HalconCpp::HTupleVector(
                     As<HDevProcedureCall>(call)->GetOutputCtrlParamVector(n)); })
}

Herror HCenGetOutputIconicParamObjectIndex(void* call, int index, void** out)
{
  HCEN_BODY_INDEX("HCenGetOutputIconicParamObjectIndex",
                  [&](int i) { return new HalconCpp::HObject(
                      As<HDevProcedureCall>(call)->GetOutputIconicParamObject(i)); })
}

Herror HCenGetOutputIconicParamObjectName(void* call, const char* name, void** out)
{
  HCEN_BODY_NAME("HCenGetOutputIconicParamObjectName",
                 [&](const char* n) { return new HalconCpp::HObject(
                     As<HDevProcedureCall>(call)->GetOutputIconicParamObject(n)); })
}

Herror HCenGetOutputIconicParamVectorIndex(void* call, int index, void** out)
{
  HCEN_BODY_INDEX("HCenGetOutputIconicParamVectorIndex",
                  [&](int i) { return new HalconCpp::HObjectVector(
                      As<HDevProcedureCall>(call)->GetOutputIconicParamVector(i)); })
}

Herror HCenGetOutputIconicParamVectorName(void* call, const char* name, void** out)
{
  HCEN_BODY_NAME("HCenGetOutputIconicParamVectorName",
                 [&](const char* n) { return new HalconCpp::HObjectVector(
                     As<HDevProcedureCall>(call)->GetOutputIconicParamVector(n)); })
}
/* --------------------------------------------------------- information --- */

/* HCenProcGetInfo(proc, slot, out) and the four per direction variants forward
   to HDevProcedure::GetInfo / Get<Dir>ParamInfo, whose second argument is the
   slot name -- the ones HDevelop queries. */
Herror HCenProcGetInfo(void* procedure, const char* slot, void** out)
{
  if (procedure == NULL || slot == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenProcGetInfo: null argument");
  return Guard([&] {
    *out = static_cast<void*>(
        new HalconCpp::HTuple(As<HDevProcedure>(procedure)->GetInfo(slot)));
  });
}

Herror HCenProcGetParamInfo(void* procedure, const char* name, const char* slot,
                            void** out)
{
  if (procedure == NULL || name == NULL || slot == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenProcGetParamInfo: null argument");
  return Guard([&] {
    *out = static_cast<void*>(
        new HalconCpp::HTuple(As<HDevProcedure>(procedure)->GetParamInfo(name, slot)));
  });
}

Herror HCenProcGetInputIconicParamInfo(void* procedure, int index,
                                      const char* slot, void** out)
{
  if (procedure == NULL || slot == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenProcGetInputIconicParamInfo: null argument");
  return Guard([&] {
    *out = static_cast<void*>(new HalconCpp::HTuple(
        As<HDevProcedure>(procedure)->GetInputIconicParamInfo(index, slot)));
  });
}

Herror HCenProcGetOutputIconicParamInfo(void* procedure, int index,
                                       const char* slot, void** out)
{
  if (procedure == NULL || slot == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenProcGetOutputIconicParamInfo: null argument");
  return Guard([&] {
    *out = static_cast<void*>(new HalconCpp::HTuple(
        As<HDevProcedure>(procedure)->GetOutputIconicParamInfo(index, slot)));
  });
}

Herror HCenProcGetInputCtrlParamInfo(void* procedure, int index,
                                    const char* slot, void** out)
{
  if (procedure == NULL || slot == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenProcGetInputCtrlParamInfo: null argument");
  return Guard([&] {
    *out = static_cast<void*>(new HalconCpp::HTuple(
        As<HDevProcedure>(procedure)->GetInputCtrlParamInfo(index, slot)));
  });
}

Herror HCenProcGetOutputCtrlParamInfo(void* procedure, int index,
                                     const char* slot, void** out)
{
  if (procedure == NULL || slot == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenProcGetOutputCtrlParamInfo: null argument");
  return Guard([&] {
    *out = static_cast<void*>(new HalconCpp::HTuple(
        As<HDevProcedure>(procedure)->GetOutputCtrlParamInfo(index, slot)));
  });
}

Herror HCenProcGetUsedProcedureNames(void* procedure, void** out)
{
  if (procedure == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenProcGetUsedProcedureNames: null argument");
  return Guard([&] {
    *out = static_cast<void*>(new HalconCpp::HTuple(
        As<HDevProcedure>(procedure)->GetUsedProcedureNames()));
  });
}

/* Two register arguments in the shipped build (rsi = rcx, rbx = rdx), and the
   only matching API is the slot-less query pair on HDevProcedure. */
Herror HCenProcQueryInfo(void* procedure, void** out)
{
  if (procedure == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenProcQueryInfo: null argument");
  return Guard([&] {
    *out = static_cast<void*>(
        new HalconCpp::HTuple(As<HDevProcedure>(procedure)->QueryInfo()));
  });
}

Herror HCenProcQueryParamInfo(void* procedure, void** out)
{
  if (procedure == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenProcQueryParamInfo: null argument");
  return Guard([&] {
    *out = static_cast<void*>(
        new HalconCpp::HTuple(As<HDevProcedure>(procedure)->QueryParamInfo()));
  });
}

Herror HCenGetProcedureInfo(void* procedure, const char* slot, void** out)
{
  return HCenProcGetInfo(procedure, slot, out);
}

/* HCenGetProgramInfo reads four register arguments in the shipped build.  The
   slots it can be asked for are the ones HDevProgram reports through its own
   getters, so only the out parameter is served here; the rest is a placeholder
   until the slot names are recovered from a real caller. */
Herror HCenGetProgramInfo(void* program, const char* slot, void* extra, void** out)
{
  (void)slot;
  (void)extra;
  if (program == NULL)
    return Store(HCEN_FAIL, "HCenGetProgramInfo: null program");
  if (out != NULL)
    return Guard([&] { *out = static_cast<void*>(new HalconCpp::HTuple()); });
  return H_MSG_OK;
}

/* ------------------------------------------------------------- globals --- */

Herror HCenGetGlobalCtrlVarNames(void* engine, void** out)
{
  if (engine == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenGetGlobalCtrlVarNames: null argument");
  return Guard([&] {
    *out = static_cast<void*>(
        new HalconCpp::HTuple(As<HDevEngine>(engine)->GetGlobalCtrlVarNames()));
  });
}

Herror HCenGetGlobalIconicVarNames(void* engine, void** out)
{
  if (engine == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenGetGlobalIconicVarNames: null argument");
  return Guard([&] {
    *out = static_cast<void*>(
        new HalconCpp::HTuple(As<HDevEngine>(engine)->GetGlobalIconicVarNames()));
  });
}

Herror HCenGetGlobalCtrlVarTuple(void* engine, const char* name, void** out)
{
  if (engine == NULL || name == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenGetGlobalCtrlVarTuple: null argument");
  return Guard([&] {
    HalconCpp::HTuple t;
    As<HDevEngine>(engine)->GetGlobalCtrlVarTuple(name, &t);
    *out = static_cast<void*>(new HalconCpp::HTuple(t));
  });
}

Herror HCenGetGlobalIconicVarObject(void* engine, const char* name, void** out)
{
  if (engine == NULL || name == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenGetGlobalIconicVarObject: null argument");
  return Guard([&] {
    *out = static_cast<void*>(new HalconCpp::HObject(
        As<HDevEngine>(engine)->GetGlobalIconicVarObject(name)));
  });
}

Herror HCenGetGlobalCtrlVarVector(void* engine, const char* name, void** out)
{
  if (engine == NULL || name == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenGetGlobalCtrlVarVector: null argument");
  return Guard([&] {
    *out = static_cast<void*>(new HalconCpp::HTupleVector(
        As<HDevEngine>(engine)->GetGlobalCtrlVarVector(name)));
  });
}

Herror HCenGetGlobalIconicVarVector(void* engine, const char* name, void** out)
{
  if (engine == NULL || name == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenGetGlobalIconicVarVector: null argument");
  return Guard([&] {
    *out = static_cast<void*>(new HalconCpp::HObjectVector(
        As<HDevEngine>(engine)->GetGlobalIconicVarVector(name)));
  });
}

Herror HCenGetGlobalCtrlVarDimension(void* engine, const char* name, int* dim)
{
  if (engine == NULL || name == NULL || dim == NULL)
    return Store(HCEN_FAIL, "HCenGetGlobalCtrlVarDimension: null argument");
  return Guard([&] {
    *dim = (int)As<HDevEngine>(engine)->GetGlobalCtrlVarDimension(name);
  });
}

Herror HCenGetGlobalIconicVarDimension(void* engine, const char* name, int* dim)
{
  if (engine == NULL || name == NULL || dim == NULL)
    return Store(HCEN_FAIL, "HCenGetGlobalIconicVarDimension: null argument");
  return Guard([&] {
    *dim = (int)As<HDevEngine>(engine)->GetGlobalIconicVarDimension(name);
  });
}

Herror HCenSetGlobalCtrlVarTuple(void* engine, const char* name, void* tuple)
{
  if (engine == NULL || name == NULL || tuple == NULL)
    return Store(HCEN_FAIL, "HCenSetGlobalCtrlVarTuple: null argument");
  return Guard([&] {
    As<HDevEngine>(engine)->SetGlobalCtrlVarTuple(
        name, *As<HalconCpp::HTuple>(tuple));
  });
}

Herror HCenSetGlobalCtrlVarVector(void* engine, const char* name, void* vector)
{
  if (engine == NULL || name == NULL || vector == NULL)
    return Store(HCEN_FAIL, "HCenSetGlobalCtrlVarVector: null argument");
  return Guard([&] {
    As<HDevEngine>(engine)->SetGlobalCtrlVarVector(
        name, *As<HalconCpp::HTupleVector>(vector));
  });
}

Herror HCenSetGlobalIconicVarObject(void* engine, const char* name, void* object)
{
  if (engine == NULL || name == NULL || object == NULL)
    return Store(HCEN_FAIL, "HCenSetGlobalIconicVarObject: null argument");
  return Guard([&] {
    As<HDevEngine>(engine)->SetGlobalIconicVarObject(
        name, *As<HalconCpp::HObject>(object));
  });
}

Herror HCenSetGlobalIconicVarVector(void* engine, const char* name, void* vector)
{
  if (engine == NULL || name == NULL || vector == NULL)
    return Store(HCEN_FAIL, "HCenSetGlobalIconicVarVector: null argument");
  return Guard([&] {
    As<HDevEngine>(engine)->SetGlobalIconicVarVector(
        name, *As<HalconCpp::HObjectVector>(vector));
  });
}
/* ------------------------------------------------------------- vectors --- */

Herror HCenGetObjectVectorLength(void* vector, int* length)
{
  if (vector == NULL || length == NULL)
    return Store(HCEN_FAIL, "HCenGetObjectVectorLength: null argument");
  return Guard([&] { *length = (int)As<HalconCpp::HObjectVector>(vector)->Length(); });
}

Herror HCenGetTupleVectorLength(void* vector, int* length)
{
  if (vector == NULL || length == NULL)
    return Store(HCEN_FAIL, "HCenGetTupleVectorLength: null argument");
  return Guard([&] { *length = (int)As<HalconCpp::HTupleVector>(vector)->Length(); });
}

Herror HCenGetObjectVectorDimension(void* vector, int* dim)
{
  if (vector == NULL || dim == NULL)
    return Store(HCEN_FAIL, "HCenGetObjectVectorDimension: null argument");
  return Guard([&] { *dim = (int)As<HalconCpp::HObjectVector>(vector)->Dimension(); });
}

Herror HCenGetTupleVectorDimension(void* vector, int* dim)
{
  if (vector == NULL || dim == NULL)
    return Store(HCEN_FAIL, "HCenGetTupleVectorDimension: null argument");
  return Guard([&] { *dim = (int)As<HalconCpp::HTupleVector>(vector)->Dimension(); });
}

Herror HCenGetObjectVectorElementObject(void* vector, int index, void** out)
{
  if (vector == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenGetObjectVectorElementObject: null argument");
  return Guard([&] {
    *out = static_cast<void*>(
        new HalconCpp::HObject((*As<HalconCpp::HObjectVector>(vector))[index].O()));
  });
}

Herror HCenGetObjectVectorElementVector(void* vector, int index, void** out)
{
  if (vector == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenGetObjectVectorElementVector: null argument");
  return Guard([&] {
    *out = static_cast<void*>(new HalconCpp::HObjectVector(
        (*As<HalconCpp::HObjectVector>(vector))[index].O()));
  });
}

Herror HCenGetTupleVectorElementTuple(void* vector, int index, void** out)
{
  if (vector == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenGetTupleVectorElementTuple: null argument");
  return Guard([&] {
    *out = static_cast<void*>(
        new HalconCpp::HTuple((*As<HalconCpp::HTupleVector>(vector))[index].T()));
  });
}

Herror HCenGetTupleVectorElementVector(void* vector, int index, void** out)
{
  if (vector == NULL || out == NULL)
    return Store(HCEN_FAIL, "HCenGetTupleVectorElementVector: null argument");
  return Guard([&] {
    *out = static_cast<void*>(new HalconCpp::HTupleVector(
        (*As<HalconCpp::HTupleVector>(vector))[index].T()));
  });
}

Herror HCenSetObjectVectorElementObject(void* vector, int index, void* value)
{
  if (vector == NULL || value == NULL)
    return Store(HCEN_FAIL, "HCenSetObjectVectorElementObject: null argument");
  return Guard([&] {
    (*As<HalconCpp::HObjectVector>(vector))[index].O() =
        *As<HalconCpp::HObject>(value);
  });
}

Herror HCenSetObjectVectorElementVector(void* vector, int index, void* value)
{
  if (vector == NULL || value == NULL)
    return Store(HCEN_FAIL, "HCenSetObjectVectorElementVector: null argument");
  return Guard([&] {
    (*As<HalconCpp::HObjectVector>(vector))[index] =
        *As<HalconCpp::HObjectVector>(value);
  });
}

Herror HCenSetTupleVectorElementTuple(void* vector, int index, void* value)
{
  if (vector == NULL || value == NULL)
    return Store(HCEN_FAIL, "HCenSetTupleVectorElementTuple: null argument");
  return Guard([&] {
    (*As<HalconCpp::HTupleVector>(vector))[index].T() = *As<HalconCpp::HTuple>(value);
  });
}

Herror HCenSetTupleVectorElementVector(void* vector, int index, void* value)
{
  if (vector == NULL || value == NULL)
    return Store(HCEN_FAIL, "HCenSetTupleVectorElementVector: null argument");
  return Guard([&] {
    (*As<HalconCpp::HTupleVector>(vector))[index] =
        *As<HalconCpp::HTupleVector>(value);
  });
}

Herror HCenResizeObjectVector(void* vector, int length)
{
  if (vector == NULL)
    return Store(HCEN_FAIL, "HCenResizeObjectVector: null vector");
  return Guard([&] {
    HalconCpp::HObjectVector* v = As<HalconCpp::HObjectVector>(vector);
    v->Clear();
    if (length > 0) (*v)[length - 1];  /* operator[] enlarges to the index */
  });
}

Herror HCenResizeTupleVector(void* vector, int length)
{
  if (vector == NULL)
    return Store(HCEN_FAIL, "HCenResizeTupleVector: null vector");
  return Guard([&] {
    HalconCpp::HTupleVector* v = As<HalconCpp::HTupleVector>(vector);
    v->Clear();
    if (length > 0) (*v)[length - 1];
  });
}

/* ---------------------------------------------------------- last error --- */

/* HCenGetLastException takes four register arguments in the shipped build.  The
   pair (code, message) is the only state this C layer keeps, so those are what
   the first two are used for. */
Herror HCenGetLastException(Herror* code, const char** message, void* extra,
                            void** out)
{
  if (code != NULL)
    *code = g_last_code;
  if (message != NULL)
    *message = g_last_message.c_str();
  (void)extra;
  if (out != NULL)
    *out = NULL;
  return H_MSG_OK;
}

} // extern "C"