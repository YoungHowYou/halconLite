/* engine_el_loop -- Detection_init once, Detection_process N times, with the
 * runtime's live object counters printed after every call.
 *
 * This is the consumer shape the goal is about: one HDevEngine program, the
 * dictionaries and model handle made by the first call, images fed in by the
 * caller on every following call. The counters come from the self-built runtime
 * (HtsRuntimeStats) so growth can be attributed to a call instead of guessed
 * from a working set that the allocator may or may not hand back.
 *
 * Usage: engine_el_loop.exe <venue-dir> [rounds] [imagesPerRound]
 *   venue-dir needs EL.hdev, config/AlgConfig/... and the images named below.
 * Build: tests/cpp/build_engine_object_check.bat
 */
#include "hdevengine/HDevEngineCpp.h"
#include "halconcpp/HalconCpp.h"

#include <direct.h>
#include <psapi.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

using namespace HalconCpp;
using namespace HDevEngineCpp;

struct Stats
{
  long long live_bytes;
  long long image_live;
  long long image_create;
  long long image_retire;
  long long object_create;
  long long object_retire;
  size_t    working_set;
};

#ifndef EL_LOOP_OFFICIAL
/* self-built runtime only (hlib/base/halloc.c); the shipped runtime has no such
   counter, so the official build prints the working set alone */
extern "C" void HtsRuntimeStats(long long* live_bytes, long long* image_live,
                               long long* image_create, long long* image_retire,
                               long long* object_create,
                               long long* object_retire);
#endif

static Stats Snapshot()
{
  Stats          s = Stats();
  PROCESS_MEMORY_COUNTERS pmc;

#ifndef EL_LOOP_OFFICIAL
  HtsRuntimeStats(&s.live_bytes, &s.image_live, &s.image_create, &s.image_retire,
                  &s.object_create, &s.object_retire);
#endif
  s.working_set = GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc)
                      ? (size_t)pmc.WorkingSetSize
                      : 0;
  return s;
}

static void Print(const char* tag, const Stats& s)
{
  printf("%-10s ws=%6.1f MB  live_bytes=%lld  img_live=%lld  img_create=%lld  img_retire=%lld\n",
         tag, (double)s.working_set / (1024.0 * 1024.0), s.live_bytes,
         s.image_live, s.image_create, s.image_retire);
  fflush(stdout);
}

int main(int argc, char** argv)
{
  if (argc < 2)
  {
    printf("usage: engine_el_loop.exe <venue-dir> [rounds]\n");
    return 2;
  }

  const std::string venue  = argv[1];
  const int         rounds = argc > 2 ? std::atoi(argv[2]) : 3;

  try
  {
    /* EL.hdev addresses its model and images relatively, so the venue has to
       be the working directory for the whole run. */
    if (_chdir(venue.c_str()) != 0)
      printf("warning: cannot enter %s\n", venue.c_str());

    HDevEngine engine;
    engine.SetProcedurePath(".");
    engine.SetEngineAttribute("ignore_unresolved_lines", HTuple("true"));
    engine.SetEngineAttribute("ignore_invalid_lines", HTuple("true"));

    HDevProgram prog("EL.hdev");
    prog.LoadProgram("EL.hdev");

    /* ---- Detection_init ---- */
    HTuple            parmDict;
    HDevProcedure     initProc(prog, "Detection_init");
    HDevProcedureCall initCall = initProc.CreateCall();

    CreateDict(&parmDict);
    initCall.SetInputCtrlParamTuple("ParmDict", parmDict);

    Stats before = Snapshot();

    Print("init-before", before);
    initCall.Execute();

    HTuple resourceDict = initCall.GetOutputCtrlParamTuple("ResourceDictHandle");
    HTuple ex           = initCall.GetOutputCtrlParamTuple("Ex");

    Print("init-after", Snapshot());
    if (ex.Length() > 0 && ex[0].Type() == eElementTypeString)
      printf("init Ex: %s\n", ex[0].S().Text());

    /* ---- one image set, reused for every round ----
       EL.hdev's own main concatenates Bottom3, Bottom2, Bottom1, Top3, Top2,
       Top1 (second file of the three folders first, then the first), which is
       the order Detection_process maps onto TOP and Bottom. */
    std::vector<std::string> perDir[3];
    for (int d = 0; d < 3; d++)
    {
      std::string              dir = venue + "/" + std::to_string(d + 1);
      std::vector<std::string> all;

      for (const auto& e : std::filesystem::directory_iterator(dir))
        if (e.is_regular_file())
          all.push_back(e.path().string());
      std::sort(all.begin(), all.end());
      for (size_t i = 0; i < all.size() && i < 2; i++)
        perDir[d].push_back(all[i]);
    }

    HObject objects;
    int     loaded = 0;

    for (int slot = 1; slot >= 0; slot--)
      for (int d = 0; d < 3; d++)
      {
        HObject img, merged;

        if ((size_t)slot >= perDir[d].size())
          continue;
        ReadImage(&img, HTuple(perDir[d][(size_t)slot].c_str()));
        if (!img.IsInitialized())
          continue;
        if (loaded == 0)
          objects = img;
        else
        {
          ConcatObj(objects, img, &merged);
          objects = merged;
        }
        loaded++;
      }

    printf("loaded %d images\n", loaded);

    HDevProcedure proc(prog, "Detection_process");

    for (int r = 1; r <= rounds; r++)
    {
      char tag[32];
      HObject roundObjects;

      /* EL.hdev's main re-reads its six images on every pass and rebuilds the
         object tuple, so the driver does the same: the previously passed tuple
         is dropped here, exactly like the script's variables are overwritten. */
      {
        int got = 0;

        for (int slot = 1; slot >= 0; slot--)
          for (int d = 0; d < 3; d++)
          {
            HObject img, merged;

            if ((size_t)slot >= perDir[d].size())
              continue;
            ReadImage(&img, HTuple(perDir[d][(size_t)slot].c_str()));
            if (!img.IsInitialized())
              continue;
            if (got == 0)
              roundObjects = img;
            else
            {
              ConcatObj(roundObjects, img, &merged);
              roundObjects = merged;
            }
            got++;
          }
      }

      HDevProcedureCall call = proc.CreateCall();

      call.SetInputIconicParamObject("Image", roundObjects);
      call.SetInputCtrlParamTuple("IDTime", HTuple((Hlong)123456));
      call.SetInputCtrlParamTuple("ParmDict", parmDict);
      call.SetInputCtrlParamTuple("ResourceDictHandle", resourceDict);
      call.Execute();

      {
        HObject saveImage = call.GetOutputIconicParamObject("SaveImage");
        HObject dispImage = call.GetOutputIconicParamObject("DispImage");
        HTuple  allQuality = call.GetOutputCtrlParamTuple("AllQuality");
        HTuple  exVal      = call.GetOutputCtrlParamTuple("Ex");

        if (exVal.Length() > 0 && exVal[0].Type() == eElementTypeString &&
            exVal[0].S().Length() > 0)
          printf("round %d Ex: %s\n", r, exVal[0].S().Text());
        HTuple keys;
        GetDictParam(allQuality, "keys", HTuple(), &keys);
        printf("round %d AllQuality keys (%lld):", r, (long long)keys.Length());
        for (Hlong ki = 0; ki < keys.Length(); ki++)
          printf(" %s", keys[ki].S().Text());
        printf("\n");
      }

      snprintf(tag, sizeof tag, "round %d", r);
      Print(tag, Snapshot());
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
