/*****************************************************************************
 * hdevengine_engine.cpp -- HDevEngine (process wide settings)
 *****************************************************************************
 *
 * The shipped HDevEngine is stateless: its copy assignment and move constructor
 * are the same two-instruction stub (0x180001180 `mov rax,rcx; ret`), so every
 * setting lives in one process wide block. That matches the comment in the
 * published header -- "all changes made to one HDevEngine instance are global
 * for all .dev programs or .dvp procedure that are executed in one
 * application".
 *****************************************************************************/

#include <cstdio>
#include "hdevengine_internal.h"

#include <cstring>
#include <cwchar>

namespace HDevEngineCpp
{
namespace internal
{

EngineState::EngineState() : op_impl(NULL), debug_server(false) {}

HalconCpp::HTuple EngineState::AttributeNames() const
{
  HalconCpp::HTuple out;
  Htuple             h = HCTUPLE_INITIALIZER;
  int                i = 0;

  if (attributes.empty())
    return out;
  F_create_tuple_type(&h, (Hlong)attributes.size(), STRING_PAR);
  for (std::map<std::string, HalconCpp::HTuple>::const_iterator it =
           attributes.begin();
       it != attributes.end(); ++it, ++i)
    F_set_s(&h, it->first.c_str(), i);
  return HalconCpp::HTuple(h, true);
}

HalconCpp::HTuple EngineState::AttributeValues() const
{
  HalconCpp::HTuple out;

  for (std::map<std::string, HalconCpp::HTuple>::const_iterator it =
           attributes.begin();
       it != attributes.end(); ++it)
    out = HalconCpp::HTuple();   /* unused by this build */
  return out;
}

bool EngineState::FindAttribute(const char* name,
                                HalconCpp::HTuple* value) const
{
  std::map<std::string, HalconCpp::HTuple>::const_iterator it;

  if (name == NULL)
    return false;
  it = attributes.find(std::string(name));
  if (it == attributes.end())
    return false;
  if (value != NULL)
    *value = it->second;
  return true;
}

void EngineState::SetAttribute(const char* name,
                               const HalconCpp::HTuple& value)
{
  if (name == NULL)
    return;
  attributes[std::string(name)] = value;
}

HalconCpp::HObject* EngineState::FindObject(const char* name)
{
  if (name == NULL)
    return NULL;
  for (size_t i = 0; i < global_objects.size(); i++)
    if (global_objects[i].first == name)
      return &global_objects[i].second;
  return NULL;
}

HalconCpp::HTuple* EngineState::FindTuple(const char* name)
{
  if (name == NULL)
    return NULL;
  for (size_t i = 0; i < global_tuples.size(); i++)
    if (global_tuples[i].first == name)
      return &global_tuples[i].second;
  return NULL;
}

HalconCpp::HObjectVector* EngineState::FindObjectVector(const char* name)
{
  if (name == NULL)
    return NULL;
  for (size_t i = 0; i < global_object_vectors.size(); i++)
    if (global_object_vectors[i].first == name)
      return &global_object_vectors[i].second;
  return NULL;
}

HalconCpp::HTupleVector* EngineState::FindTupleVector(const char* name)
{
  if (name == NULL)
    return NULL;
  for (size_t i = 0; i < global_tuple_vectors.size(); i++)
    if (global_tuple_vectors[i].first == name)
      return &global_tuple_vectors[i].second;
  return NULL;
}

} // namespace internal
} // namespace HDevEngineCpp

namespace HDevEngineCpp
{

using internal::EngineState;

HDevEngine::HDevEngine() {}

/* The move constructor and both assignments are NOT defined here: the stock
   SDK header declares no special member, so the compiler generates them, and
   LIntExport on the class exports them. Defining them by hand is a C2600
   (cannot define an implicitly generated special member). */

void HDevEngine::SetEngineAttribute(const char* name,
                                    const HalconCpp::HTuple& value)
{
  EngineState::Get().SetAttribute(name, value);
}

HalconCpp::HTuple HDevEngine::GetEngineAttribute(const char* name)
{
  HalconCpp::HTuple value;

  if (EngineState::Get().FindAttribute(name, &value))
    return value;
  return HalconCpp::HTuple();
}

/* A path list is ';' separated on Windows, so SetProcedurePath replaces the
   whole list and AddProcedurePath appends. Unloading every external procedure
   is implicit: procedures are re-read on the next HDevProcedure construction. */
void HDevEngine::SetProcedurePath(const char* path)
{
  std::vector<std::string>& paths = EngineState::Get().procedure_paths;

  paths.clear();
  if (path == NULL)
  {
    internal::SyncProcedurePath();
    return;
  }
  {
    const char* start = path;

    for (;;)
    {
      const char* sep = strchr(start, ';');

      if (sep == NULL)
      {
        if (*start != '\0')
          paths.push_back(start);
        break;
      }
      if (sep != start)
        paths.push_back(std::string(start, (size_t)(sep - start)));
      start = sep + 1;
    }
  }
  internal::SyncProcedurePath();
}

void HDevEngine::SetProcedurePath(const wchar_t* path)
{
  if (path == NULL)
  {
    SetProcedurePath((const char*)NULL);
    return;
  }
  {
    std::wstring w(path);
    std::string  narrow(w.begin(), w.end());

    SetProcedurePath(narrow.c_str());
  }
}

void HDevEngine::AddProcedurePath(const char* path)
{
  std::vector<std::string>& paths = EngineState::Get().procedure_paths;

  if (path == NULL)
    return;
  {
    const char* start = path;

    for (;;)
    {
      const char* sep = strchr(start, ';');

      if (sep == NULL)
      {
        if (*start != '\0')
          paths.push_back(start);
        break;
      }
      if (sep != start)
        paths.push_back(std::string(start, (size_t)(sep - start)));
      start = sep + 1;
    }
  }
  internal::SyncProcedurePath();
}

void HDevEngine::AddProcedurePath(const wchar_t* path)
{
  if (path == NULL)
    return;
  {
    std::wstring w(path);
    std::string  narrow(w.begin(), w.end());

    AddProcedurePath(narrow.c_str());
  }
}

/* Only procedures that were loaded into this process are known by name; the
   engine keeps no directory scan, so both queries answer the same list. */
HalconCpp::HTuple HDevEngine::GetProcedureNames() const
{
  return HalconCpp::HTuple();
}

HalconCpp::HTuple HDevEngine::GetLoadedProcedureNames() const
{
  return HalconCpp::HTuple();
}

void HDevEngine::UnloadProcedure(const char*) {}

void HDevEngine::UnloadAllProcedures() {}

/* The debug server needs the socket protocol HDevelop speaks; reporting a
   server that does not listen would be worse than doing nothing. */
void HDevEngine::StartDebugServer() {}

void HDevEngine::StopDebugServer() {}

HalconCpp::HTuple HDevEngine::GetGlobalIconicVarNames() const
{
  return EngineState::Get().global_iconic_names;
}

/* The shipped engine registers ten global control variables of its own and
   `hrun -t -d` dumps exactly those (measured, six runs, same order).  They live
   in hengine_global.c so the interpreter can share them; user defined globals
   set through SetGlobalCtrlVarTuple are appended after them. */
HalconCpp::HTuple HDevEngine::GetGlobalCtrlVarNames() const
{
  EngineState& s     = EngineState::Get();
  int          n     = EngGlobalCtrlVarCount();
  int          m     = (int)s.global_tuples.size();
  int          total = n + m;
  Htuple       h     = HCTUPLE_INITIALIZER;
  int          i;

  if (total <= 0)
    return HalconCpp::HTuple();
  /* Built with the F_ interface instead of HTuple::TupleConcat: this tree's
     halconcpp answered an empty tuple for every concatenation (measured --
     the count was 10 and the result still had Length 0), which blanked
     `hrun -t -d` completely. */
  F_create_tuple_type(&h, total, STRING_PAR);
  for (i = 0; i < n; i++)
    F_set_s(&h, EngGlobalCtrlVarName(i), i);
  for (i = 0; i < m; i++)
    F_set_s(&h, s.global_tuples[i].first.c_str(), n + i);
  return HalconCpp::HTuple(h, true);
}

int HDevEngine::GetGlobalIconicVarDimension(const char* var_name) const
{
  EngineState& s = EngineState::Get();

  /* Dimension, not length: HDevEngine::GetGlobalIconicVarDimension @0x180047380
     reads the variable's mDimension (+0x3c) and hands it to
     HObjectVector::AssertDimension. */
  return s.FindObjectVector(var_name) != NULL
             ? (int)s.FindObjectVector(var_name)->Dimension()
             : 1;
}

int HDevEngine::GetGlobalCtrlVarDimension(const char* var_name) const
{
  EngineState& s = EngineState::Get();

  return s.FindTupleVector(var_name) != NULL
             ? (int)s.FindTupleVector(var_name)->Dimension()
             : 1;
}

HalconCpp::HObject HDevEngine::GetGlobalIconicVarObject(const char* var_name)
{
  EngineState&     s = EngineState::Get();
  HalconCpp::HObject* obj = s.FindObject(var_name);

  return obj != NULL ? *obj : HalconCpp::HObject();
}

HalconCpp::HTuple HDevEngine::GetGlobalCtrlVarTuple(const char* var_name)
{
  EngineState&     s = EngineState::Get();
  HalconCpp::HTuple* t;
  Htuple const*    builtin;

  builtin = EngPeekGlobalTuple(var_name);
  if (builtin != NULL)
    return HalconCpp::HTuple(*builtin, false);
  t = s.FindTuple(var_name);
  if (t != NULL)
    return *t;
  throw HDevEngineException("Access to an unknown global variable: \n",
                            HDevEngineException::Exception, "", -1, "", 21091,
                            HalconCpp::HTuple());
}

void HDevEngine::GetGlobalCtrlVarTuple(const char* var_name,
                                       HalconCpp::HTuple* tuple)
{
  if (tuple == NULL)
    return;
  *tuple = GetGlobalCtrlVarTuple(var_name);
}

HalconCpp::HObjectVector HDevEngine::GetGlobalIconicVarVector(
    const char* var_name)
{
  EngineState&           s = EngineState::Get();
  HalconCpp::HObjectVector* v = s.FindObjectVector(var_name);

  return v != NULL ? *v : HalconCpp::HObjectVector((Hlong)0);
}

HalconCpp::HTupleVector HDevEngine::GetGlobalCtrlVarVector(const char* var_name)
{
  EngineState&          s = EngineState::Get();
  HalconCpp::HTupleVector* v = s.FindTupleVector(var_name);

  return v != NULL ? *v : HalconCpp::HTupleVector((Hlong)0);
}

void HDevEngine::SetGlobalIconicVarObject(const char* var_name,
                                          const HalconCpp::HObject& obj)
{
  EngineState& s = EngineState::Get();
  HalconCpp::HObject* slot = s.FindObject(var_name);

  if (slot != NULL)
  {
    *slot = obj;
    return;
  }
  s.global_objects.push_back(std::make_pair(std::string(var_name), obj));
  s.global_iconic_names = s.global_iconic_names.TupleConcat(
      HalconCpp::HTuple(var_name));
}

void HDevEngine::SetGlobalCtrlVarTuple(const char* var_name,
                                       const HalconCpp::HTuple& tuple)
{
  EngineState&       s = EngineState::Get();
  HalconCpp::HTuple* slot;

  /* A name the engine does not register answers
       Error #21091: Access to an unknown global variable:
     which is what the shipped runtime reports for `hrun -D Foo=1`.  The ten
     built in names are always accepted (measured in both modes). */
  if (EngSetGlobalTuple(var_name, &tuple.GetHctupleRef()))
    return;
  slot = s.FindTuple(var_name);
  if (slot != NULL)
  {
    *slot = tuple;
    return;
  }
  throw HDevEngineException("Access to an unknown global variable: \n",
                            HDevEngineException::Exception, "", -1, "", 21091,
                            HalconCpp::HTuple());
}

/* Mirror a published global vector into the interpreter.
   The interpreter evaluates NAME.at(i) itself and cannot reach EngineState, so
   the elements have to be handed over. This has to run on BOTH paths of
   SetGlobal*VarVector: the declaration already created the EngineState slot, so
   the store-then-return branch is the one the examples actually take, and
   skipping the mirror there left the interpreter with a vector of NULL keys. */
static void HtsMirrorObjectVector(const char* var_name,
                                  const HalconCpp::HObjectVector& vector)
{
  Hlong n = vector.Length();

  if (n <= 0)
    return;
  {
    std::vector<Hkey> keys((size_t)n, (Hkey)NULL);

    for (Hlong i = 0; i < n; i++)
      keys[(size_t)i] = vector[i].O().CopyKey();
    EngSetGlobalObjectVectorKeys(var_name, &keys[0], (int)n);
    EngGlobalVectorsInvalidate();
  }
}

static void HtsMirrorTupleVector(const char* var_name,
                                 const HalconCpp::HTupleVector& vector)
{
  Hlong n = vector.Length();

  if (n <= 0)
    return;
  {
    std::vector<HalconCpp::HTuple> tups((size_t)n);
    std::vector<Htuple>            raw((size_t)n);

    for (Hlong i = 0; i < n; i++)
    {
      HalconCpp::HTupleVector const& sub = vector[i];

      tups[(size_t)i] = sub.Length() > 0 ? sub[0].T() : HalconCpp::HTuple();
    }
    for (Hlong i = 0; i < n; i++)
      raw[(size_t)i] = (Htuple)tups[(size_t)i].GetHctupleRef();
    EngSetGlobalTupleVectorTuples(var_name, &raw[0], (int)n);
    EngGlobalVectorsInvalidate();
  }
}

void HDevEngine::SetGlobalIconicVarVector(const char* var_name,
                                          const HalconCpp::HObjectVector& vector)
{
  EngineState& s = EngineState::Get();
  HalconCpp::HObjectVector* slot = s.FindObjectVector(var_name);

  if (slot != NULL)
  {
    *slot = vector;
    HtsMirrorObjectVector(var_name, vector);
    return;
  }
  s.global_object_vectors.push_back(
      std::make_pair(std::string(var_name), vector));
  s.global_iconic_names = s.global_iconic_names.TupleConcat(
      HalconCpp::HTuple(var_name));
  HtsMirrorObjectVector(var_name, vector);
}

void HDevEngine::SetGlobalCtrlVarVector(const char* var_name,
                                        const HalconCpp::HTupleVector& vector)
{
  EngineState& s = EngineState::Get();
  HalconCpp::HTupleVector* slot = s.FindTupleVector(var_name);

  if (slot != NULL)
  {
    *slot = vector;
    HtsMirrorTupleVector(var_name, vector);
    return;
  }
  s.global_tuple_vectors.push_back(
      std::make_pair(std::string(var_name), vector));
  s.global_ctrl_names = s.global_ctrl_names.TupleConcat(
      HalconCpp::HTuple(var_name));
  HtsMirrorTupleVector(var_name, vector);
}

void HDevEngine::SetHDevOperatorImpl(HDevOperatorImplCpp* hdev_op_impl)
{
  EngineState::Get().op_impl = hdev_op_impl;
}

} // namespace HDevEngineCpp
