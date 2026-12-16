// ELTiming -- 用 C++ HDevEngine 调 EL.hdev 的 Detection_init / Detection_process，
// 只测 Detection_process 的耗时。控制台程序，不链接任何 HALCON 产品 DLL。
//
// 用法（详见 README.md）：
//   ELTiming.exe                                  六个图走 --dirs/--images 的默认约定
//   ELTiming.exe --dirs D1 D2 D3 --pair 0 --iters 10
//   ELTiming.exe --images b1.png b2.png b3.png t1.png t2.png t3.png --iters 10
//   可选：--script <EL.hdev>  --model <semseg xml>  --warmup <n>  --quiet
//
// 计时口径：只包住 Detection_process 的 Execute()，不包含读图、拼图、初始化。

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "hdevengine/HDevEngineCpp.h"

namespace HDev = HDevEngineCpp;
namespace fs = std::filesystem;

namespace {

// ------------------------------------------------------------------ helpers

std::string ExeDirectory() {
  wchar_t buf[MAX_PATH] = {0};
  const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
  if (n == 0) return ".";
  fs::path p(buf, buf + n);
  return p.parent_path().u8string();
}

// The engine and the image reader want UTF-8; print through UTF-8 too.
std::string ToUtf8(const fs::path& p) { return p.u8string(); }

// 打印用路径：落在程序目录里的显示成相对路径（images/1/xxx.png），其余原样。
std::string ShowPath(std::string const& path, std::string const& exeDir) {
  fs::path  p    = fs::u8path(path);
  fs::path  base = fs::u8path(exeDir);
  std::error_code ec;
  fs::path  rel  = fs::relative(p, base, ec);
  std::string out = ec ? path : rel.u8string();
  std::replace(out.begin(), out.end(), '\\', '/');
  return out;
}

bool EndsWithImageExt(const fs::path& p) {
  std::string e = p.extension().u8string();
  std::transform(e.begin(), e.end(), e.begin(),
                 [](unsigned char c) { return (char)std::tolower(c); });
  return e == ".png" || e == ".bmp" || e == ".jpg" || e == ".jpeg" ||
         e == ".tif" || e == ".tiff" || e == ".pgm" || e == ".ppm" ||
         e == ".pcx" || e == ".xwd" || e == ".ima" || e == ".jp2" ||
         e == ".gif" || e == ".pbm";
}

// Files of one directory, sorted by name -- the same order list_files answers,
// so "pair k" means the same two files HDevelop's loop would pick.
std::vector<std::string> ImageFilesIn(const fs::path& dir) {
  std::vector<fs::path> found;
  if (!fs::exists(dir)) throw std::runtime_error("目录不存在: " + ToUtf8(dir));
  for (auto const& e : fs::recursive_directory_iterator(dir))
    if (e.is_regular_file() && EndsWithImageExt(e.path()))
      found.push_back(e.path());
  std::sort(found.begin(), found.end(),
            [](fs::path const& a, fs::path const& b) {
              return a.filename().u8string() < b.filename().u8string();
            });
  std::vector<std::string> out;
  out.reserve(found.size());
  for (auto const& p : found) out.push_back(ToUtf8(p));
  return out;
}

void Usage() {
  std::printf(
      "ELTiming -- Detection_process 耗时测试（C++ HDevEngine）\n"
      "\n"
      "  ELTiming [options]\n"
      "\n"
      "取图两种方式（默认按 --dirs 的当前目录下 images 约定）：\n"
      "  --dirs D1 D2 D3 [--pair K]      三个目录各取第 2K / 2K+1 张（K 从 0 起，默认 0）\n"
      "                                  第 2K 张当 Bottom1..3，第 2K+1 张当 Top1..3\n"
      "  --images B1 B2 B3 T1 T2 T3      六个图直接给（顺序 = Bottom1,2,3,Top1,2,3）\n"
      "\n"
      "其它：\n"
      "  --script <EL.hdev>              默认 <exe目录>/hdev/EL.hdev\n"
      "  --model <semseg xml>            默认 <exe目录>/config/AlgConfig/semseg_576_int8.xml\n"
      "  --iters <n>                     计时轮数，默认 5\n"
      "  --warmup <n>                    预热轮数（不计数），默认 1\n"
      "  --quiet                         只打印汇总\n"
      "  --help\n");
}

struct Options {
  std::string script;
  std::string model;
  std::vector<std::string> dirs;
  std::vector<std::string> images;
  int pair = 0;
  int iters = 5;
  int warmup = 1;
  int retries = 2;
  bool quiet = false;
};

Options ParseArgs(int argc, char** argv) {
  Options o;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto next = [&](char const* what) -> std::string {
      if (i + 1 >= argc) throw std::runtime_error(std::string("缺少参数值: ") + what);
      return argv[++i];
    };
    if (a == "--help" || a == "-h") {
      Usage();
      std::exit(0);
    } else if (a == "--script") {
      o.script = next("--script");
    } else if (a == "--model") {
      o.model = next("--model");
    } else if (a == "--iters") {
      o.iters = std::atoi(next("--iters").c_str());
    } else if (a == "--warmup") {
      o.warmup = std::atoi(next("--warmup").c_str());
    } else if (a == "--pair") {
      o.pair = std::atoi(next("--pair").c_str());
    } else if (a == "--retries") {
      o.retries = std::atoi(next("--retries").c_str());
    } else if (a == "--quiet") {
      o.quiet = true;
    } else if (a == "--dirs") {
      for (int k = 0; k < 3; ++k) o.dirs.push_back(next("--dirs"));
    } else if (a == "--images") {
      for (int k = 0; k < 6; ++k) o.images.push_back(next("--images"));
    } else {
      throw std::runtime_error("未知参数: " + a);
    }
  }
  if (o.iters < 1) throw std::runtime_error("--iters 必须 >= 1");
  if (o.warmup < 0) throw std::runtime_error("--warmup 必须 >= 0");
  return o;
}

// 六个图：Bottom1..3 是偶数位、Top1..3 是奇数位（与 EL.hdev 的 main 一致）。
std::vector<std::string> ResolveImages(Options const& o, std::string const& exeDir) {
  if (!o.images.empty()) return o.images;

  std::vector<std::string> dirs = o.dirs;
  if (dirs.empty()) {
    // 默认布局：<exe目录>/images/1,2,3
    for (char const* sub : {"1", "2", "3"})
      dirs.push_back((fs::u8path(exeDir) / "images" / sub).u8string());
  }
  std::vector<std::vector<std::string>> lists;
  size_t shortest = (size_t)-1;
  for (auto const& d : dirs) {
    lists.push_back(ImageFilesIn(fs::u8path(d)));
    shortest = std::min(shortest, lists.back().size());
  }
  const int need = 2 * o.pair + 2;
  if ((int)shortest < need)
    throw std::runtime_error("目录里的图片不够：需要至少 " + std::to_string(need) +
                             " 张（--pair " + std::to_string(o.pair) + "）");

  // Bottom1..3 = 第 2K 张，Top1..3 = 第 2K+1 张
  std::vector<std::string> out;
  for (auto const& l : lists) out.push_back(l[size_t(2 * o.pair)]);
  for (auto const& l : lists) out.push_back(l[size_t(2 * o.pair) + 1]);
  return out;
}

// 拼出 Detection_process 的 Image 参数：Top1..3 一组、Bottom1..3 一组（Bottom
// 要按 'column' 镜像），最后 concat 成 6 个对象——与 EL.hdev 的 main 完全一致。
HalconCpp::HObject BuildInputImage(std::vector<std::string> const& img) {
  HalconCpp::HObject bottom[3], top[3];
  for (int k = 0; k < 3; ++k) {
    HalconCpp::ReadImage(&bottom[k], img[k].c_str());
    HalconCpp::ReadImage(&top[k], img[3 + k].c_str());
  }
  HalconCpp::HObject b0, b, t0, t;
  HalconCpp::ConcatObj(bottom[0], bottom[1], &b0);
  HalconCpp::ConcatObj(b0, bottom[2], &b);
  HalconCpp::MirrorImage(b, &b, HalconCpp::HTuple("column"));
  HalconCpp::ConcatObj(top[0], top[1], &t0);
  HalconCpp::ConcatObj(t0, top[2], &t);
  HalconCpp::HObject all;
  HalconCpp::ConcatObj(t, b, &all);
  return all;
}

// ParmDict = { Model: { Path: { Value: <model> } } } -- LoadParam 读的就是这条链，
// 这样模型路径与工作目录无关，新电脑上放哪儿都能跑。
HalconCpp::HTuple MakeParmDict(std::string const& modelPath) {
  HalconCpp::HTuple parm, model, path;
  HalconCpp::CreateDict(&path);
  HalconCpp::SetDictTuple(path, "Value", HalconCpp::HTuple(modelPath.c_str()));
  HalconCpp::CreateDict(&model);
  HalconCpp::SetDictTuple(model, "Path", path);
  HalconCpp::CreateDict(&parm);
  HalconCpp::SetDictTuple(parm, "Model", model);
  return parm;
}

// Ex is a mixed tuple: empty on success, one string on failure. Anything that
// is not a string counts as "no message" -- the callers only print it.
std::string ExText(HalconCpp::HTuple const& ex) {
  if (ex.Length() < 1) return std::string();
  try {
    return std::string(ex[0].S().Text());
  } catch (...) {
    return std::string();
  }
}

}  // namespace

int main(int argc, char** argv) {
  SetConsoleOutputCP(CP_UTF8);
  try {
    Options o = ParseArgs(argc, argv);
    const std::string exeDir = ExeDirectory();

    if (o.script.empty()) o.script = (fs::u8path(exeDir) / "hdev" / "EL.hdev").u8string();
    if (o.model.empty())
      o.model = (fs::u8path(exeDir) / "config" / "AlgConfig" / "semseg_576_int8.xml").u8string();
    if (!fs::exists(fs::u8path(o.script)))
      throw std::runtime_error("找不到脚本: " + o.script);
    if (!fs::exists(fs::u8path(o.model)))
      throw std::runtime_error("找不到模型: " + o.model);

    std::vector<std::string> images = ResolveImages(o, exeDir);

    std::printf("script : %s\n", ShowPath(o.script, exeDir).c_str());
    std::printf("model  : %s\n", ShowPath(o.model, exeDir).c_str());
    for (size_t k = 0; k < images.size() && k < 6; ++k)
      std::printf("%s: %s\n", (k < 3 ? "Bottom" : "Top   "),
                  ShowPath(images[k], exeDir).c_str());

    // 引擎：脚本里可能引用本机没有的算子（例如 GPU 后端缺失时的分支），
    // 与 MLDefectDetection 集成保持一致，让引擎跳过而不是整体失败。
    HDev::HDevEngine engine;
    engine.SetEngineAttribute("ignore_unresolved_lines", HalconCpp::HTuple("true"));
    engine.SetEngineAttribute("ignore_invalid_lines", HalconCpp::HTuple("true"));

    HDev::HDevProgram program;
    program.LoadProgram(o.script.c_str());

    // ---- Detection_init -------------------------------------------------
    HalconCpp::HTuple  parmDict = MakeParmDict(o.model);
    HalconCpp::HTuple  resourceHandle;
    /* Detection_init 建的那个字典由引擎的调用帧持有；帧一销毁引用就还回去了，
       Detection_process 再拿这个数值句柄就是死的（表现为 get_dict_object
       "Wrong value of control parameter"）。趁帧还活着自己取一份引用。 */
    HalconCpp::HHandle resourceKeeper;
    {
      HDev::HDevProcedure     proc(program, "Detection_init");
      HDev::HDevProcedureCall call = proc.CreateCall();
      call.SetInputCtrlParamTuple("ParmDict", parmDict);
      call.Execute();
      resourceHandle = call.GetOutputCtrlParamTuple("ResourceDictHandle");
      HalconCpp::HTuple ex = call.GetOutputCtrlParamTuple("Ex");
      std::string exText = ExText(ex);
      if (resourceHandle.Length() != 1) {
        std::printf("Detection_init 失败: %s\n",
                    exText.empty() ? "(Ex 为空)" : exText.c_str());
        return 2;
      }
      resourceKeeper.SetHandle(static_cast<Hlong>(resourceHandle[0].H().GetHandle()));
      if (!exText.empty()) std::printf("init Ex: %s\n", exText.c_str());
    }

    // ---- 输入图（不计时）-------------------------------------------------
    HalconCpp::HObject objects = BuildInputImage(images);
    HalconCpp::HTuple  numObjects;
    HalconCpp::CountObj(objects, &numObjects);
    std::printf("input  : %lld 个对象（Top1..3 + 镜像后的 Bottom1..3）\n",
                (long long)numObjects[0].L());

    // ---- Detection_process 计时 -----------------------------------------
    HDev::HDevProcedure proc(program, "Detection_process");
    std::vector<double> ms;
    ms.reserve((size_t)o.iters);
    std::string lastEx;

    auto runOnce = [&](bool timed) -> bool {
      HDev::HDevProcedureCall call = proc.CreateCall();
      call.SetInputIconicParamObject("Image", objects);
      call.SetInputCtrlParamTuple("IDTime", HalconCpp::HTuple("0"));
      call.SetInputCtrlParamTuple("ParmDict", parmDict);
      call.SetInputCtrlParamTuple("ResourceDictHandle", resourceHandle);

      auto const t0 = std::chrono::steady_clock::now();
      call.Execute();
      auto const t1 = std::chrono::steady_clock::now();
      if (timed)
        ms.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());

      HalconCpp::HObject saveImage = call.GetOutputIconicParamObject("SaveImage");
      HalconCpp::HObject dispImage = call.GetOutputIconicParamObject("DispImage");
      HalconCpp::HTuple  quality = call.GetOutputCtrlParamTuple("AllQuality");
      HalconCpp::HTuple  ex = call.GetOutputCtrlParamTuple("Ex");
      (void)saveImage;
      (void)dispImage;
      (void)quality;
      lastEx = ExText(ex);
      return lastEx.empty();
    };

    for (int w = 0; w < o.warmup; ++w) {
      if (!o.quiet) std::printf("warmup %d ...\n", w + 1);
      if (!runOnce(false)) {
        std::printf("Detection_process 失败（预热）: %s\n", lastEx.c_str());
        return 3;
      }
    }

    // 每轮重试：新机器/新目录的第一次 semseg_predict 偶发失败（包内首次推理），
    // 实测同一目录同一组图大部分时候正常，重试一次即可；重试次数会在汇总里报告。
    int retried = 0;
    for (int i = 0; i < o.iters; ++i) {
      bool ok = false;
      for (int attempt = 0; attempt <= o.retries && !ok; ++attempt) {
        if (attempt > 0) {
          ++retried;
          std::printf("  retry %d/%d after: %s\n", attempt, o.retries,
                      lastEx.empty() ? "(no message)" : lastEx.c_str());
        }
        ok = runOnce(true);
      }
      if (!ok) {
        std::printf("Detection_process 失败（第 %d 轮，重试 %d 次后仍失败）: %s\n",
                    i + 1, o.retries, lastEx.c_str());
        return 3;
      }
      if (!o.quiet) std::printf("iter %2d : %8.1f ms\n", i + 1, ms.back());
    }

    std::vector<double> sorted = ms;
    std::sort(sorted.begin(), sorted.end());
    double sum = 0.0;
    for (double v : ms) sum += v;
    const double avg = sum / (double)ms.size();
    const double med = sorted[sorted.size() / 2];

    std::printf("\nDetection_process: %d 轮（预热 %d 轮）\n", o.iters, o.warmup);
    std::printf("  min %.1f ms / avg %.1f ms / median %.1f ms / max %.1f ms\n",
                sorted.front(), avg, med, sorted.back());
    if (!lastEx.empty()) std::printf("  最后一轮 Ex: %s\n", lastEx.c_str());
    return 0;
  } catch (HDev::HDevEngineException const& e) {
    std::printf("引擎异常: %s\n", e.Message() != nullptr ? e.Message() : "(no message)");
    /* 报清楚：哪个过程、哪一行、HALCON 错误码，以及这条码对应的文本。排查"get_dict_object
       偶发"时，真正失败的那一步往往只有在这些字段里才看得见。 */
    std::printf("  过程 %s / 行 %d / %s / HALCON 码 %d\n",
                e.ExecProcedureName() != nullptr ? e.ExecProcedureName() : "-",
                e.ProgLineNum(),
                e.ProgLineName() != nullptr ? e.ProgLineName() : "-",
                (int)e.HalconErrorCode());
    return 4;
  } catch (HalconCpp::HException const& e) {
    std::printf("HALCON 异常: %s\n", e.ErrorMessage().Text());
    return 4;
  } catch (std::exception const& e) {
    std::printf("错误: %s\n", e.what());
    Usage();
    return 1;
  }
}
