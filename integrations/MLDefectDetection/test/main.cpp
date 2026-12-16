// main.cpp —— 测试入口：完全照 BackLightCracks.hdev 的 main 走一遍
//
//   read_image x6 -> concat_obj -> IDTime := '123456'
//   Detection_init(ParmDict, ResourceDictHandle, ParmDict, Exception)
//   Detection_process(ObjectsConcat, SaveImage, DispImage, IDTime, ParmDict, ResourceDictHandle,
//                     AllQuality, OutParmDict, Exception)
//   write_dict(AllQuality -> 结果.json) / write_dict(ParmDict -> 参数.json)
//
// 用法：
//   MLDefectDetectionTest.exe                     -> 用下面 kDefaultImages 里的 6 张图
//   MLDefectDetectionTest.exe a.png b.png ...     -> 用命令行给的图（1 张或多张）
//
// 注意：必须在模型相对路径 ./config/AlgConfig/task1_best.xml 所在目录下运行，
//       因为 Detection_init 里是按相对路径读模型的。输出写到 ./test_out/。

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include "MLDefectDetection.h"

namespace {

// 与 ScratchDetect::runDetection 的采集顺序一致（也是 DLL 的输入约定）：
//   Bottom3, Bottom2, Bottom1, Top3, Top2, Top1
// DLL 内部会转成脚要求的 Top1..3 + Bottom1..3，这里必须按调用方顺序给。
const char* const kDefaultImages[] = {
    "./images/bottom3.png",
    "./images/bottom2.png",
    "./images/bottom1.png",
    "./images/top3.png",
    "./images/top2.png",
    "./images/top1.png",
};

// 这里自带一份 Unicode 路径读写（和 MLDefectDetection 内部的 ImageIo 同一手法）：
// OpenCV 的 imread/imwrite 在 Windows 上按 ANSI 开文件，中文路径会失败。
bool ReadImageUtf8(const std::string& utf8Path, int flags, cv::Mat& out) {
    std::ifstream ifs(std::filesystem::u8path(utf8Path), std::ios::binary);
    if (!ifs) return false;
    std::vector<unsigned char> buffer((std::istreambuf_iterator<char>(ifs)),
                                      std::istreambuf_iterator<char>());
    if (buffer.empty()) return false;
    out = cv::imdecode(buffer, flags);
    return !out.empty();
}

bool WriteImageUtf8(const std::string& utf8Path, const cv::Mat& image) {
    if (image.empty()) return false;
    std::string ext = std::filesystem::u8path(utf8Path).extension().string();
    if (ext.empty()) ext = ".png";
    std::vector<unsigned char> buffer;
    if (!cv::imencode(ext, image, buffer)) return false;
    std::ofstream ofs(std::filesystem::u8path(utf8Path), std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    ofs.write(reinterpret_cast<const char*>(buffer.data()),
              static_cast<std::streamsize>(buffer.size()));
    return static_cast<bool>(ofs);
}

// 紧凑 JSON、UTF-8、无 BOM（nlohmann 的 dump() 默认 ensure_ascii=false）
// 注：原 hdictjson::nl_write_dict 已随 HDictJson 轮子一并移除，这里内联等价实现
void WriteJsonCompact(const nlohmann::json& value, const std::string& utf8Path) {
    std::ofstream ofs(std::filesystem::u8path(utf8Path), std::ios::binary | std::ios::trunc);
    if (!ofs) throw std::runtime_error("write_dict: 打不开文件 " + utf8Path);
    ofs << value.dump();
}

}  // namespace

int main(int argc, char** argv) {
    using namespace MLIQMetrics;

    std::vector<std::string> inputPaths;
    for (int i = 1; i < argc; ++i) inputPaths.emplace_back(argv[i]);
    if (inputPaths.empty()) {
        for (const char* path : kDefaultImages) inputPaths.emplace_back(path);
    }
    const std::string idTime = "123456";

    json          parmDict = json::object();
    json          outParmDict = json::object();
    std::string   ex;
    ResourceDictPtr resourceDict;
    Detection       det;

    // 1. 初始化
    if (!det.Detection_init(parmDict, resourceDict, parmDict, ex)) {
        std::cerr << "[init] " << ex << std::endl;
        return -1;
    }
    std::cout << "[init] Model.Path = " << parmDict["Model"]["Path"]["Value"].dump()
              << std::endl;

    // 2. 读输入图（中文路径 + 原样位深）
    std::vector<cv::Mat> images;
    images.reserve(inputPaths.size());
    for (const auto& path : inputPaths) {
        cv::Mat image;
        if (!ReadImageUtf8(path, cv::IMREAD_UNCHANGED, image)) {
            std::cerr << "[read] 读不到输入图: " << path << std::endl;
            return -2;
        }
        std::cout << "[read] " << path << " " << image.cols << "x" << image.rows
                  << " ch=" << image.channels() << " depth=" << image.depth() << std::endl;
        images.push_back(image);
    }

    // 3. 检测（hdev：前 3 张 compose3 成正面，后 3 张 compose3 成背面）
    DDRe re = det.Detection_process(images, idTime, parmDict, resourceDict, outParmDict);
    if (!re.flag) {
        std::cerr << "[process] " << re.errMsg << std::endl;
        return -3;
    }

    // 4. 落盘（格式与 HALCON write_dict 一致：紧凑 UTF-8 无 BOM）
    std::filesystem::create_directories("test_out");
    WriteJsonCompact(outParmDict, "test_out/参数_out.json");
    WriteJsonCompact(re.allQuality, "test_out/结果_out.json");
    WriteImageUtf8("test_out/disp.png", re.dispImage);
    WriteImageUtf8("test_out/imgdraw.png", re.imgdraw);

    std::cout << "[result] " << re.allQuality.dump() << std::endl;
    std::cout << "[done] 输出在 ./test_out/（参数_out.json / 结果_out.json / disp.png / imgdraw.png）"
              << std::endl;
    return 0;
}
