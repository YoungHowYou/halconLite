/* engine_leak_check -- repeated HDevProcedureCall on the object-parameter path
 *
 * Every call binds an input object formal (dimension="0"), lets the callee
 * reassign that formal (select_obj) inside a try/catch, and harvests an output
 * object. Those are exactly the three places the engine started releasing
 * values in the shape the shipped runtime does, so a wrong reference count shows
 * up either as a crash (double release) or as a working set that keeps growing
 * (frame never freed).
 *
 * Usage: engine_leak_check.exe [iterations] [script]
 * Build: tests/cpp/build_engine_object_check.bat
 */
#include "hdevengine/HDevEngineCpp.h"
#include "halconcpp/HalconCpp.h"

#include <psapi.h>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace HalconCpp;
using namespace HDevEngineCpp;

static size_t WorkingSetBytes()
{
  PROCESS_MEMORY_COUNTERS pmc;

  if (!GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc))
    return 0;
  return (size_t)pmc.WorkingSetSize;
}

int main(int argc, char** argv)
{
  const int iterations = argc > 1 ? std::atoi(argv[1]) : 5000;
  const char* script   = argc > 2 ? argv[2] : "leak_roundtrip.hdev";

  try
  {
    HDevEngine engine;
    engine.SetProcedurePath(".");
    engine.SetEngineAttribute("ignore_unresolved_lines", HTuple("true"));
    engine.SetEngineAttribute("ignore_invalid_lines", HTuple("true"));

    HDevProgram prog(script);
    prog.LoadProgram(script);

    const int w = 320, h = 240;
    std::vector<unsigned char> pixels((size_t)w * h, 180);
    HObject objects;

    for (int i = 0; i < 6; i++)
    {
      HObject one, merged;

      GenImage1(&one, "byte", w, h, HTuple((Hlong)(intptr_t)pixels.data()));
      if (i == 0)
        objects = one;
      else
      {
        ConcatObj(objects, one, &merged);
        objects = merged;
      }
    }

    HDevProcedure     proc(prog, "roundtrip");
    const size_t      start = WorkingSetBytes();
    size_t            prev  = start;

    printf("start: %.1f MB\n", (double)start / (1024.0 * 1024.0));

    for (int it = 0; it < iterations; it++)
    {
      HDevProcedureCall call = proc.CreateCall();

      call.SetInputIconicParamObject("Image", objects);
      call.Execute();
      call.GetOutputCtrlParamTuple("Image");
      {
        HObject out = call.GetOutputIconicParamObject("Out");
        HTuple  cnt;

        CountObj(out, &cnt);
        if (cnt[0].L() != 1)
        {
          printf("unexpected output count %lld at %d\n", (long long)cnt[0].L(), it);
          return 1;
        }
      }

      if ((it + 1) % 500 == 0)
      {
        const size_t now = WorkingSetBytes();

        printf("iter %6d  %.1f MB  (%+.1f MB since last report)\n", it + 1,
               (double)now / (1024.0 * 1024.0),
               (double)((long long)now - (long long)prev) / (1024.0 * 1024.0));
        prev = now;
      }
    }

    {
      const size_t end = WorkingSetBytes();

      printf("end: %.1f MB  (+%.1f MB total over %d iterations)\n",
             (double)end / (1024.0 * 1024.0),
             (double)((long long)end - (long long)start) / (1024.0 * 1024.0),
             iterations);
    }
  }
  catch (HDevEngineException& e)
  {
    printf("engine exception: %s\n", e.Message() != nullptr ? e.Message() : "");
    return 1;
  }
  catch (HException& e)
  {
    printf("HException %d: %s\n", (int)e.ErrorCode(), e.ErrorMessage().Text());
    return 1;
  }
  return 0;
}
