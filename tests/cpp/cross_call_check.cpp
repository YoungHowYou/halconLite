/* cross_call_check -- a dict made in one procedure call, used in the next
 *
 * The consumer harness initialises with Detection_init and then calls
 * Detection_process: the dictionaries (and the model handle) come from the
 * first call, the images are stored into them in the second. The official
 * example exec_procedures.cpp does the same thing with AcqHandle, so the
 * runtime must keep those values valid across calls of one program.
 *
 * cross_call_dict.hdev holds the two procedures; this driver runs them as two
 * separate calls and reports what the second call sees.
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
  const char* script = argc > 1 ? argv[1] : "cross_call_dict.hdev";

  try
  {
    HDevEngine engine;
    engine.SetProcedurePath(".");
    engine.SetEngineAttribute("ignore_unresolved_lines", HTuple("true"));
    engine.SetEngineAttribute("ignore_invalid_lines", HTuple("true"));

    HDevProgram prog(script);
    prog.LoadProgram(script);

    HDevProcedure     mk(prog, "mkdict");
    HDevProcedureCall mkCall = mk.CreateCall();

    mkCall.Execute();
    HTuple dict = mkCall.GetOutputCtrlParamTuple("D");
    HTuple dictE = mkCall.GetOutputCtrlParamTuple("E");
    printf("call 1: dict len=%lld\n", (long long)dict.Length());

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

    HDevProcedure     use(prog, "usepar");
    HDevProcedureCall useCall = use.CreateCall();

    useCall.SetInputIconicParamObject("Image", objects);
    useCall.SetInputCtrlParamTuple("D", dict);
    useCall.SetInputCtrlParamTuple("E", dictE);
    useCall.Execute();

    HTuple info = useCall.GetOutputCtrlParamTuple("Info");

    printf("call 2:");
    for (Hlong k = 0; k < info.Length(); k++)
      printf(" %lld", (long long)info[k].L());
    printf("   (N, ch[1], ch[6], ch[compose3], ch[dict])\n");

    /* output iconic parameter assigned from an input tuple (EL does
       SaveImage := Image) */
    {
      HDevProcedure     pass(prog, "passthru");
      HDevProcedureCall passCall = pass.CreateCall();

      passCall.SetInputIconicParamObject("Image", objects);
      passCall.Execute();

      HObject out = passCall.GetOutputIconicParamObject("Out");
      HTuple  n, ch;

      CountObj(out, &n);
      CountChannels(out, &ch);
      printf("passthru: count=%lld channels=%lld\n", (long long)n[0].L(),
             (long long)ch[0].L());
    }

    /* a callee that overwrites its own iconic parameter must not touch the
       caller's tuple (EL calls analyse_Shape_Class_Dll (Image, ...) and then
       does SaveImage := Image) */
    {
      HDevProcedure     mut(prog, "mutate");
      HDevProcedureCall mutCall = mut.CreateCall();

      mutCall.SetInputIconicParamObject("Image", objects);
      mutCall.Execute();

      HTuple n;

      CountObj(objects, &n);
      printf("after callee: caller count=%lld\n", (long long)n[0].L());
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
