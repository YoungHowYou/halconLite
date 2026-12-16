// Two-frame probe against the ORIGINAL HALCON runtime: does an object stored in
// a dict by Detection_init survive until Detection_process?
#include "hdevengine/HDevEngineCpp.h"
#include "halconcpp/HalconCpp.h"
#include <cstdio>
#include <string>

using namespace HDevEngineCpp;

int main(int argc, char** argv) {
    const char* dir = argc > 1 ? argv[1] : "./";
    std::string hdev = std::string(dir) + "/EL.hdev";

    HDevEngine engine;
    HDevProgram prog(hdev.c_str());
    prog.LoadProgram(hdev.c_str());

    HDevProcedure initProc(prog, "Detection_init");
    HDevProcedureCall initCall = initProc.CreateCall();
    HalconCpp::HTuple parmDict;
    HalconCpp::CreateDict(&parmDict);
    initCall.SetInputCtrlParamTuple("ParmDict", parmDict);
    initCall.Execute();
    HalconCpp::HTuple res = initCall.GetOutputCtrlParamTuple("ResourceDictHandle");
    printf("[probe] init done, res len=%d\n", (int)res.Length()); fflush(stdout);

    // 6 images in EL's own order
    const char* names[6] = {"bottom3-50", "bottom2-500", "bottom1-50",
                            "top3-300", "top2-500", "top1-100"};
    HalconCpp::HObject objs;
    for (int i = 0; i < 6; ++i) {
        char path[512];
        snprintf(path, sizeof path,
                 "./images/%s.png", names[i]);
        HalconCpp::HObject one;
        HalconCpp::ReadImage(&one, path);
        if (i == 0) objs = one;
        else {
            HalconCpp::HObject merged;
            HalconCpp::ConcatObj(objs, one, &merged);
            objs = merged;
        }
    }
    printf("[probe] images concatenated\n"); fflush(stdout);

    HDevProcedure detProc(prog, "Detection_process");
    HDevProcedureCall detCall = detProc.CreateCall();
    detCall.SetInputIconicParamObject("Image", objs);
    detCall.SetInputCtrlParamTuple("IDTime", HalconCpp::HTuple(123456));
    detCall.SetInputCtrlParamTuple("ParmDict", parmDict);
    detCall.SetInputCtrlParamTuple("ResourceDictHandle", res);
    detCall.Execute();
    printf("[probe] process done\n"); fflush(stdout);

    HalconCpp::HTuple ex = detCall.GetOutputCtrlParamTuple("Ex");
    if (ex.Length() > 0 && ex[0].Type() == HalconCpp::eElementTypeString)
        printf("[probe] Ex = %s\n", ex[0].S().Text());
    HalconCpp::HTuple quality = detCall.GetOutputCtrlParamTuple("AllQuality");
    HalconCpp::HTuple keys;
    HalconCpp::GetDictParam(quality, HalconCpp::HTuple("keys"), HalconCpp::HTuple(), &keys);
    printf("[probe] AllQuality keys len=%d: %s\n", (int)keys.Length(),
           keys.Length() > 0 ? keys.ToString().Text() : "");
    return 0;
}
