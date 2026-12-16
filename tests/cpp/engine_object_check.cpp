/* engine_object_check -- does an iconic input survive HDevProcedureCall?
 *
 * The consumer harness builds six Mono8 images with GenImage1, concatenates them
 * and hands the tuple to HDevProcedureCall::SetInputIconicParamObject. Inside
 * the script the same images must still carry pixels, so obj_handoff.hdev walks
 * count_obj -> select_obj -> get_image_pointer1 and then the same object through
 * a dict, which is the shape the extension package reads back.
 *
 * Build: tests/cpp/build_engine_object_check.bat
 */
#include "hdevengine/HDevEngineCpp.h"
#include "halconcpp/HalconCpp.h"

#include <cstdio>
#include <vector>

using namespace HalconCpp;
using namespace HDevEngineCpp;

int main(int argc, char** argv)
{
  const char* script = argc > 1 ? argv[1] : "obj_handoff.hdev";

  try
  {
    HDevEngine engine;
    engine.SetProcedurePath(".");
    engine.SetEngineAttribute("ignore_unresolved_lines", HTuple("true"));
    engine.SetEngineAttribute("ignore_invalid_lines", HTuple("true"));

    HDevProgram prog(script);
    prog.LoadProgram(script);

    const int w = 640, h = 480;
    std::vector<unsigned char> pixels((size_t)w * h, 200);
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

    {
      HTuple cnt, ch, ptr, type, ww, hh;

      CountObj(objects, &cnt);
      CountChannels(objects, &ch);
      GetImagePointer1(objects, &ptr, &type, &ww, &hh);
      printf("before call: count=%lld ch=%lld %s %lldx%lld\n", (long long)cnt[0].L(),
             (long long)ch[0].L(), type[0].S().Text(), (long long)ww[0].L(),
             (long long)hh[0].L());
    }

    HDevProcedure proc(prog, "main");

    for (int round = 0; round < 3; round++)
    {
      HDevProcedureCall call = proc.CreateCall();

      call.SetInputIconicParamObject("Image", objects);
      call.Execute();

      HTuple info = call.GetOutputCtrlParamTuple("Info");

      printf("round %d inside script:", round);
      for (Hlong i = 0; i < info.Length(); i++)
      {
        if (info[i].Type() == eElementTypeString)
          printf(" %s", info[i].S().Text());
        else
          printf(" %lld", (long long)info[i].L());
      }
      printf("\n");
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
