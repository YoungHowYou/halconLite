// el_engine.cpp -- C++ HDevEngine driver for EL.hdev.
//
// Loads the EL.hdev shipped in build/acceptance/test and calls its two entry
// points through the rebuilt C++ binding:
//
//     Detection_init   (ParmDict : ResourceDictHandle, JSONData, Ex)
//     Detection_process(Image : SaveImage, DispImage
//                       : IDTime, ParmDict, ResourceDictHandle
//                       : AllQuality, RegionDict, Ex)
//
// Everything links against the self-built runtime only -- litecore.dll,
// litecpp.dll (the halconcpp surface) and litedevengine.dll (the
// hdevenginecpp surface). No HALCON product DLL is involved and there is no
// bridge layer: the import libraries are the ones this tree produces.
//
// Build: tests/cpp/build_el_engine.bat
// Run:   build/acceptance/bin/el_engine.exe [work-dir]
//        work-dir defaults to build/acceptance/test (the EL.hdev directory,
//        which the script's relative './config/...' and image paths rely on).
//
// Exit: the run releases everything through the ordinary destructors, the same
// way the shipped binding does. Getting there needed three fixes found by
// comparing against the product build (build_el_engine_official.bat):
//   - SetInputIconicParamObject hands the engine a COPY of the key (the engine
//     releases its variable table in EngDestroy; a raw key left the caller's
//     HObject dangling and crashed its destructor);
//   - GetOutputIconicParamObject hands out an owned copy, not the frame's key;
//   - the tuple handle/value ownership split is documented in hlib/host/hct.c.

#include "hdevengine/HDevEngineCpp.h"
#include "halconcpp/HalconCpp.h"

#include <cstdio>
#include <cstring>
#include <string>

#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#endif

using namespace HDevEngineCpp;

static int failures = 0;

static void Fail(char const* what, char const* detail)
{
  printf("FAIL: %s%s%s\n", what, detail != NULL ? " -- " : "",
         detail != NULL ? detail : "");
  failures++;
}

/* Report the keys of a dict handle and a compact view of every value: an
   object or nested dict entry prints as <object/dict>, a long tuple prints
   <long>. Values are printed one at a time instead of being concatenated into
   a result tuple, which keeps the tuple API calls per report small. */
static void ReportDict(HalconCpp::HTuple const& dict, char const* name)
{
  if (dict.Length() != 1)
  {
    printf("[el] %s: <empty>\n", name);
    return;
  }
  try
  {
    HalconCpp::HTuple keys;
    HalconCpp::GetDictParam(dict, HalconCpp::HTuple("keys"),
                            HalconCpp::HTuple(), &keys);
    printf("[el] %s keys: %s\n", name, keys.ToString().Text());
    printf("[el] %s values:", name);
    for (Hlong i = 0; i < keys.Length(); i++)
    {
      HalconCpp::HTuple key = keys[i];
      HalconCpp::HTuple v;
      std::string       view;

      try
      {
        HalconCpp::GetDictTuple(dict, key, &v);
        if (v.Length() > 8)
          view = "<long>";
        else
        {
          const char* text = v.ToString().Text();
          view = text != NULL ? text : "?";
        }
      }
      catch (HalconCpp::HException&)
      {
        view = "<object/dict>";
      }
      printf(" %s", view.c_str());
    }
    printf("\n");
  }
  catch (HalconCpp::HException& e)
  {
    printf("[el] %s: <cannot read: %s>\n", name, e.ErrorMessage().Text());
    failures++;
  }
}

int main(int argc, char** argv)
{
  setvbuf(stdout, NULL, _IONBF, 0);
  const char* workdir =
      (argc > 1)
          ? argv[1]
          : "./";

  if (_chdir(workdir) != 0)
    printf("[el] note: cannot enter %s, relative paths may fail\n", workdir);
  std::string hdevPath = std::string(workdir) + "/EL.hdev";

  try
  {
    HDevEngine engine;
    engine.SetProcedurePath(workdir);
    engine.SetEngineAttribute("ignore_unresolved_lines",
                              HalconCpp::HTuple("true"));
    engine.SetEngineAttribute("ignore_invalid_lines", HalconCpp::HTuple("true"));

    HDevProgram prog(hdevPath.c_str());
    /* The shipped hrun sets its attributes and then calls LoadProgram
       explicitly, so line checking lives where it belongs. */
    prog.LoadProgram(hdevPath.c_str());
    printf("[el] loaded %s\n", hdevPath.c_str());

    /* ---------------- Detection_init ---------------- */
    HalconCpp::HTuple parmDict;
    HalconCpp::CreateDict(&parmDict);

    HDevProcedure     initProc(prog, "Detection_init");
    HDevProcedureCall initCall = initProc.CreateCall();
    initCall.SetInputCtrlParamTuple("ParmDict", parmDict);
    initCall.Execute();

    HalconCpp::HTuple resourceDict =
        initCall.GetOutputCtrlParamTuple("ResourceDictHandle");
    printf("[el] Detection_init returned\n");
    ReportDict(resourceDict, "ResourceDictHandle");

    /* ---------------- Detection_process ---------------- */
    HalconCpp::HObject image;
    HalconCpp::ReadImage(&image,
                         HalconCpp::HTuple("./BottomMultiChannelImage.png"));
    HalconCpp::HTuple width, height, channels;
    HalconCpp::GetImageSize(image, &width, &height);
    HalconCpp::CountChannels(image, &channels);
    printf("[el] input image %s x %s, %s channel(s)\n",
           width.ToString().Text(), height.ToString().Text(),
           channels.ToString().Text());

    HalconCpp::HTuple seconds;
    HalconCpp::CountSeconds(&seconds);

    HDevProcedure     detProc(prog, "Detection_process");
    HDevProcedureCall detCall = detProc.CreateCall();
    detCall.SetInputIconicParamObject("Image", image);
    detCall.SetInputCtrlParamTuple("IDTime", seconds);
    detCall.SetInputCtrlParamTuple("ParmDict", parmDict);
    detCall.SetInputCtrlParamTuple("ResourceDictHandle", resourceDict);
    detCall.Execute();
    printf("[el] Detection_process returned\n");

    HalconCpp::HObject saveImage =
        detCall.GetOutputIconicParamObject("SaveImage");
    HalconCpp::HObject dispImage =
        detCall.GetOutputIconicParamObject("DispImage");
    HalconCpp::HTuple allQuality =
        detCall.GetOutputCtrlParamTuple("AllQuality");
    HalconCpp::HTuple regionDict =
        detCall.GetOutputCtrlParamTuple("RegionDict");
    HalconCpp::HTuple ex = detCall.GetOutputCtrlParamTuple("Ex");

    {
      HalconCpp::HTuple sw = 0, sh = 0, dw = 0, dh = 0;
      try
      {
        HalconCpp::GetImageSize(saveImage, &sw, &sh);
        HalconCpp::GetImageSize(dispImage, &dw, &dh);
        printf("[el] SaveImage %s x %s, DispImage %s x %s\n",
               sw.ToString().Text(), sh.ToString().Text(),
               dw.ToString().Text(), dh.ToString().Text());
        if (sw.Length() < 1 || dw.Length() < 1)
          Fail("output images are empty", NULL);
      }
      catch (HalconCpp::HException& e)
      {
        Fail("output images not readable", e.ErrorMessage().Text());
      }
    }
    ReportDict(allQuality, "AllQuality");
    ReportDict(regionDict, "RegionDict");
    printf("[el] Ex length=%d\n", (int)ex.Length());

    if (regionDict.Length() != 1)
      Fail("RegionDict is empty", NULL);
    if (allQuality.Length() != 1)
      Fail("AllQuality is empty", NULL);
    if (failures == 0)
      printf("EL ENGINE OK\n");
    else
      printf("EL ENGINE FAILED (%d)\n", failures);
    fflush(stdout);
    return failures == 0 ? 0 : 1;
  }
  catch (HDevEngineException& e)
  {
    printf("FAIL: HDevEngine error #%d at %s:%d: %s\n",
           (int)e.HalconErrorCode(), e.ExecProcedureName(), e.ProgLineNum(),
           e.Message());
  }
  catch (HalconCpp::HException& e)
  {
    printf("FAIL: HALCON error #%d: %s\n", (int)e.ErrorCode(),
           e.ErrorMessage().Text());
  }

  printf("EL ENGINE FAILED\n");
  fflush(stdout);
  return 1;
}
