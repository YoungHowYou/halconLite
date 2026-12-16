#pragma once
// =============================================================================
// MLDefectDetection —— 《视觉检测接口文档》的实现（背光板scratch检测）
//
//   调用顺序：Detection_init -> Detection_process -> Post_processing
//   签名与文档 1:1，只多一层 MLIQMetrics 命名空间（仓库约定）。
//
//   算法来源 = BackLightCracks.hdev（YOLO 分割版）：
//     Detection_init    : 读 Model.* 参数 -> CPU / GPU 各加载一份 OpenVINO YOLO-seg 模型
//     Detection_process : 前 3 张 compose3 成 front、后 3 张 compose3 成 back
//                         -> 双路并行 yolo_seg_detect -> 类别标签图转区域 -> 面积/长度判定
//                         -> 组装结果 json -> 画图上下拼接
// =============================================================================

#include <memory>
#include <string>
#include <vector>

#include <opencv2/core.hpp>

#include "json.hpp"

// 导出宏：仓库的 IQMetrics/IQMetricUtl.h 也定义了同名宏，但那个头会把 armadillo
// 一起拖进来，本工程只要 OpenCV + cvr，所以自带一份（先包含者优先）。
#ifndef IQMETRICS_API
#    ifdef IQMETRICS_EXPORTS
#        define IQMETRICS_API __declspec(dllexport)
#    else
#        define IQMETRICS_API __declspec(dllimport)
#    endif
#endif

#pragma warning(push)
#pragma warning(disable : 4251)  // 导出结构体里含 std::string / json / cv::Mat，属预期

namespace MLIQMetrics {

// 只留前置声明即可满足接口签名（对应文档里的 ResourceDictPtr；实体是 HDict 的句柄）
namespace hdict {
struct Dict;
}
using ResourceDictPtr = std::shared_ptr<hdict::Dict>;

using json = nlohmann::json;  // 与文档里的 json 类型一致

// ------------------------------------------------------------------ 结果结构体
struct IQMETRICS_API DDRe {
    cv::Mat     dispImage;       // 显示图像（传给 Post_processing）
    json        allQuality;      // 结果字典
    cv::Mat     imgdraw;         // 存图图像
    bool        flag = true;     // 成功 / 失败
    std::string errMsg;          // 错误信息（成功时为空）
};

// ------------------------------------------------------------------ 对外接口
class IQMETRICS_API Detection {
public:
    // ---------------- 初始化（首次调用一次） ----------------
    // parmDict     : 入参，参数字典（JSON），首次可传空对象 {}
    // resourceDict : 出参，资源句柄，后续检测、后处理都要用到
    // outJson      : 出参，参数字典（含默认值）
    // ex           : 出参，错误信息（成功时为空串）
    bool Detection_init(const json& parmDict, ResourceDictPtr& resourceDict, json& outJson,
                        std::string& ex);

    // ---------------- 检测 ----------------
    // images        : 输入图像，固定 6 张，顺序与 ScratchDetect::runDetection 的
    //                 采集顺序一致：Bottom3, Bottom2, Bottom1, Top3, Top2, Top1
    //                 （实现内部会转成算法要求的 Top1..3 + Bottom1..3）
    // idTime        : 同步 ID / 时间戳
    // parmDict      : 入参，Detection_init 生成的参数字典
    // resourceDict  : 入参，Detection_init 生成的资源句柄
    // outParmDict   : 出参，更新后的参数字典（JSON）
    DDRe Detection_process(const std::vector<cv::Mat>& images, const std::string& idTime,
                           const json& parmDict, const ResourceDictPtr& resourceDict,
                           json& outParmDict);

    // ---------------- 后处理 ----------------
    // 当前为空实现（占位）：原样透传显示图，后续再补美化逻辑
    bool Post_processing(const cv::Mat& inDispImage, cv::Mat& dispImage,
                         const ResourceDictPtr& resourceDict, const json& parmDict,
                         std::string& ex);
};

}  // namespace MLIQMetrics

#pragma warning(pop)
