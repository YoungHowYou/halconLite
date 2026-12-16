/* cpp_engine_probe -- shipped HDevEngineCpp + our halconcpp: run tiny.hdev and
 * dump variables through GetCtrlVarTuple, exactly like hrun -d. */
#include <cstdio>
#include "HalconCpp.h"
#include "HDevEngineCpp.h"

using namespace HalconCpp;
using namespace HDevEngineCpp;

/* DumpTuple copied verbatim from source/TOOLS/hrun/main.cpp. */
static void DumpTupleProbe(char const* name, HTuple const& t)
{
  Hlong n = t.Length();

  printf("%-24s: ", name);
  if (n == 0)
  {
    printf("[]\n");
    return;
  }
  if (n > 1)
    printf("[");
  for (Hlong i = 0; i < n; i++)
  {
    if (i > 0)
      printf(", ");
    HTupleElement e = t[i];

    switch (e.Type())
    {
      case eElementTypeString:
        printf("\"%s\"", e.S().TextA());
        break;
      case eElementTypeDouble:
        printf("%g", e.D());
        break;
      case eElementTypeHandle:
        printf("H%llX", (unsigned long long)e.H().GetHandle());
        break;
      case eElementTypeLong:
      default:
        printf("%lld", (long long)e.L());
        break;
    }
  }
  if (n > 1)
    printf("]");
  printf("\n");
}
int main(int argc, char** argv)
{
  char const* script = argc > 1 ? argv[1] : "tiny.hdev";
  try
  {
    HSystem::SetSystem("use_window_thread", "true");
    HSystem::SetSystem("height", HTuple(512));
    HSystem::SetSystem("width", HTuple(512));
    HDevEngine            engine;
    engine.SetProcedurePath("");
    engine.SetEngineAttribute("ignore_unresolved_lines", "true");
    HDevProgram           prog(script);
    prog.LoadProgram(script);
    HDevProgramCall       call = prog.Execute();
    HDevProgram           after = call.GetProgram();
    size_t                n = after.GetCtrlVarCount();

    std::printf("ctrl vars: %zu\n", n);
    for (size_t k = 1; k <= n; k++)
    {
      char const* nm = after.GetCtrlVarName(k);
      HTuple      value;
      try
      {
        value = call.GetCtrlVarTuple(nm);
      }
      catch (HDevEngineException& e)
      {
        std::printf("%s: <err %d>\n", nm, (int)e.HalconErrorCode());
        continue;
      }
      DumpTupleProbe(nm, value);
      std::printf("%s: len=%lld ", nm, (long long)value.Length());
      if (value.Length() > 0)
      {
        HTupleElement el = value[0];
        std::printf("type=%d ", (int)el.Type());
        switch (el.Type())
        {
          case eElementTypeString: std::printf("'%s'", el.S().TextA()); break;
          case eElementTypeDouble: std::printf("%g", el.D()); break;
          default: std::printf("%lld", (long long)el.L()); break;
        }
      }
      std::printf("\n");
    }
  }
  catch (HDevEngineException& e)
  {
    std::printf("engine error %d: %s\n", (int)e.HalconErrorCode(),
                e.Message());
    return 1;
  }
  catch (HException& e)
  {
    std::printf("halcon error %d: %s\n", (int)e.ErrorCode(),
                e.ErrorMessage().TextA());
    return 1;
  }
  std::printf("ENGINE-PROBE-DONE\n");
  return 0;
}
