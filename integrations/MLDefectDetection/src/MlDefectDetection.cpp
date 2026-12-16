// MlDefectDetection.cpp -- MLIQMetrics::Detection on the self-built runtime.
//
// The public interface (MLDefectDetection.h) is unchanged; internally this is
// a C++ HDevEngine host: the adapted BackLightCracks script
// (hdev/EL.hdev, the semantic-segmentation pipeline) runs on
// litecore/litecpp/litedevengine, and one extension package (VisionExt)
// supplies OpenvinoLoadModel / yolo_seg_detect.
//
// Only these DLLs are deployed next to this one: litecore, litecpp, litecapi,
// litedevengine, VisionExt (+ OpenCV/OpenVINO runtimes). No HALCON product
// interface is exposed and no HALCON product DLL is loaded.
//
// Data crossing the boundary:
//   json           <-> native dict handle (recursive)
//   std::vector<cv::Mat> -> object tuple (GenImage1/GenImage3 + concat_obj)
//   HObject        -> cv::Mat (GetImagePointer1/3)
//   ResourceDictPtr (hdict_core) carries the runtime dict handle plus a real
//   HHandle reference, so the caller treats it as an opaque resource exactly
//   like before while the dictionary stays alive between init and process.

#include "MLDefectDetection.h"

#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include <opencv2/imgproc.hpp>

#include "halconcpp/HalconCpp.h"
#include "hdevengine/HDevEngineCpp.h"
#include "hdict_core.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace MLIQMetrics {

namespace {

using HalconCpp::HObject;
using HalconCpp::HTuple;
namespace HDev = HDevEngineCpp;

// Resource keys inside the caller-visible hdict::Dict.
constexpr const char* kResKeyHalconDict = "__halcon_resource_dict__";
// A HHandle kept inside the caller-visible dict: its lifetime follows the
// ResourceDictPtr, so the engine dict stays alive between init and process.
constexpr const char* kResKeyHandleKeeper = "__halcon_handle_keeper__";
// ParmDict key the script reads (Model/Path) when the caller leaves it out.
constexpr const char* kDefaultModelRelative = "config/AlgConfig/semseg_576_int8.xml";

std::string ModuleDirectory() {
#ifdef _WIN32
    HMODULE mod = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&ModuleDirectory), &mod))
        return std::string();
    wchar_t buf[MAX_PATH * 4] = {0};
    DWORD   n = GetModuleFileNameW(mod, buf, static_cast<DWORD>(std::size(buf)));
    if (n == 0) return std::string();
    std::wstring wide(buf, n);
    for (auto& c : wide)
        if (c == L'\\') c = L'/';
    const auto pos = wide.find_last_of(L'/');
    std::wstring dir = (pos == std::wstring::npos) ? wide : wide.substr(0, pos);
    return std::filesystem::path(dir).u8string();
#else
    return std::string();
#endif
}

std::string AbsoluteModelPath() {
    const std::string dir = ModuleDirectory();
    if (dir.empty()) return kDefaultModelRelative;
    return dir + "/" + kDefaultModelRelative;
}

// ------------------------------------------------------------------ json <-> dict

HTuple TupleFromJsonArray(const json& arr) {
    HTuple out;
    for (const auto& v : arr) {
        if (v.is_string())
            out = out.TupleConcat(HTuple(v.get<std::string>().c_str()));
        else if (v.is_number_integer())
            out = out.TupleConcat(HTuple(static_cast<Hlong>(v.get<long long>())));
        else if (v.is_number_float())
            out = out.TupleConcat(HTuple(v.get<double>()));
        else if (v.is_boolean())
            out = out.TupleConcat(HTuple(v.get<bool>() ? 1 : 0));
    }
    return out;
}

void JsonToDict(const HTuple& dict, const json& value) {
    if (!value.is_object()) return;
    for (auto it = value.begin(); it != value.end(); ++it) {
        const std::string key = it.key();
        const json&       v   = it.value();
        if (v.is_object()) {
            HTuple sub;
            HalconCpp::CreateDict(&sub);
            JsonToDict(sub, v);
            HalconCpp::SetDictTuple(dict, HTuple(key.c_str()), sub);
        } else if (v.is_array()) {
            HalconCpp::SetDictTuple(dict, HTuple(key.c_str()), TupleFromJsonArray(v));
        } else if (v.is_string()) {
            HalconCpp::SetDictTuple(dict, HTuple(key.c_str()),
                                    HTuple(v.get<std::string>().c_str()));
        } else if (v.is_number_integer()) {
            HalconCpp::SetDictTuple(dict, HTuple(key.c_str()),
                                    HTuple(static_cast<Hlong>(v.get<long long>())));
        } else if (v.is_number_float()) {
            HalconCpp::SetDictTuple(dict, HTuple(key.c_str()), HTuple(v.get<double>()));
        } else if (v.is_boolean()) {
            HalconCpp::SetDictTuple(dict, HTuple(key.c_str()),
                                    HTuple(v.get<bool>() ? 1 : 0));
        }
    }
}

json JsonFromTuple(const HTuple& tup) {
    const Hlong n = tup.Length();
    if (n == 1) {
        switch (tup[0].Type()) {
            case HalconCpp::eElementTypeLong:   return json(tup[0].L());
            case HalconCpp::eElementTypeDouble: return json(tup[0].D());
            case HalconCpp::eElementTypeString: {
                const char* s = tup[0].S().Text();
                return json(s != nullptr ? s : "");
            }
            default: break;
        }
        return json(nullptr);
    }
    json arr = json::array();
    for (Hlong i = 0; i < n; ++i) {
        switch (tup[i].Type()) {
            case HalconCpp::eElementTypeLong:   arr.push_back(tup[i].L()); break;
            case HalconCpp::eElementTypeDouble: arr.push_back(tup[i].D()); break;
            case HalconCpp::eElementTypeString: {
                const char* s = tup[i].S().Text();
                arr.push_back(s != nullptr ? s : "");
                break;
            }
            default: break;
        }
    }
    return arr;
}

bool IsDictHandle(const HTuple& v) {
    /* The value must BE a handle first: GetDictParam on a plain number or
       string answers an empty result instead of raising, so probing alone
       classified every scalar as a dictionary and turned the whole result into
       nested empty objects. */
    if (v.Length() != 1) return false;
    if (v[0].Type() != HalconCpp::eElementTypeHandle) return false;
    try {
        HTuple keys;
        HalconCpp::GetDictParam(v, HTuple("keys"), HTuple(), &keys);
        return true;
    } catch (HalconCpp::HException&) {
        return false;
    }
}

json JsonFromDict(const HTuple& dict) {
    json out = json::object();
    HTuple keys;
    HalconCpp::GetDictParam(dict, HTuple("keys"), HTuple(), &keys);
    for (Hlong i = 0; i < keys.Length(); ++i) {
        HTuple key = keys[i];
        HTuple value;
        try {
            HalconCpp::GetDictTuple(dict, key, &value);
        } catch (HalconCpp::HException&) {
            continue;  // object entry: the interface carries no images in dicts
        }
        if (IsDictHandle(value))
            out[key.S().Text()] = JsonFromDict(value);
        else
            out[key.S().Text()] = JsonFromTuple(value);
    }
    return out;
}

// ------------------------------------------------------------------ images

// Every input slot must be a single-channel 8-bit image: the script composes
// the three light-mode shots of one side itself ("compose3 (TOP1, TOP2, TOP3,
// TOP)"), and compose3 rejects multi-channel input with error 1201. A colour
// Mat from the camera is therefore reduced to grey here instead of becoming a
// 3-channel HObject.
cv::Mat ToMono8(const cv::Mat& src) {
    cv::Mat img = src;
    if (img.depth() != CV_8U) {
        cv::Mat conv;
        img.convertTo(conv, CV_8U, img.depth() == CV_16U ? 1.0 / 257.0 : 1.0);
        img = conv;
    }
    if (img.channels() == 1) return img.clone();
    cv::Mat out;
    if (img.channels() == 3) {
        cv::cvtColor(img, out, cv::COLOR_BGR2GRAY);
    } else if (img.channels() == 4) {
        cv::cvtColor(img, out, cv::COLOR_BGRA2GRAY);
    } else {
        throw std::runtime_error("MatToHObject: 不支持的通道数 " +
                                 std::to_string(img.channels()));
    }
    return out;
}

// gen_image1 copies w*h bytes from the pointer the caller passes, so a bad Mat
// (empty, padded...) surfaces either as a bare HALCON error code or as an
// access violation. Validate and rethrow with the real shape attached so the
// caller's log names the culprit.
HObject MatToHObject(const cv::Mat& src) {
    if (src.empty() || src.data == nullptr)
        throw std::runtime_error("MatToHObject: 输入图像为空");
    const cv::Mat img = ToMono8(src);
    if (img.empty() || img.data == nullptr || !img.isContinuous())
        throw std::runtime_error("MatToHObject: 图像无法连续访问");
    if (img.cols < 1 || img.rows < 1 || img.cols > 32767 || img.rows > 32767)
        throw std::runtime_error("MatToHObject: 尺寸超出 gen_image1 上限 (w=" +
                                 std::to_string(img.cols) + ", h=" +
                                 std::to_string(img.rows) + ")");
    const std::string shape = " (w=" + std::to_string(img.cols) + ", h=" +
                              std::to_string(img.rows) + ", ch=" +
                              std::to_string(img.channels()) + ", depth=" +
                              std::to_string(img.depth()) + ", step=" +
                              std::to_string(img.step) + ")";
    HObject obj;
    try {
        HalconCpp::GenImage1(&obj, HTuple("byte"), HTuple(img.cols), HTuple(img.rows),
                             HTuple(static_cast<Hlong>(reinterpret_cast<intptr_t>(img.data))));
    } catch (const std::exception& e) {
        throw std::runtime_error(std::string("gen_image1 失败: ") + e.what() + shape);
    }
    return obj;
}

namespace {
int DepthFromHalconType(const HTuple& type) {
    const char* t = (type.Length() > 0 && type[0].Type() == HalconCpp::eElementTypeString)
                        ? type[0].S().Text()
                        : "";
    const std::string name = t != nullptr ? t : "";
    if (name == "uint2") return CV_16U;
    if (name == "int4") return CV_32S;
    if (name == "real") return CV_32F;
    return CV_8U;  // byte / int1
}
}  // namespace

cv::Mat HObjectToMat(const HObject& obj) {
    try {
        HTuple channels;
        HalconCpp::CountChannels(obj, &channels);
        const int ch = channels.Length() > 0 ? static_cast<int>(channels[0].L()) : 1;

        HTuple type, w, h;
        if (ch == 3) {
            HTuple pr, pg, pb;
            HalconCpp::GetImagePointer3(obj, &pr, &pg, &pb, &type, &w, &h);
            const int width  = static_cast<int>(w.L());
            const int height = static_cast<int>(h.L());
            if (width < 1 || height < 1) return cv::Mat();
            /* HALCON keeps one plane per channel while cv::Mat is interleaved.
               Copying the three planes one after the other into a CV_8UC3 would
               lay them out as three grey bands, so build planes over the HALCON
               buffers and let cv::merge interleave them. */
            const int depth = DepthFromHalconType(type);
            cv::Mat   planes[3] = {
                cv::Mat(height, width, CV_MAKETYPE(depth, 1),
                        reinterpret_cast<void*>(static_cast<intptr_t>(pb.L()))),  // B
                cv::Mat(height, width, CV_MAKETYPE(depth, 1),
                        reinterpret_cast<void*>(static_cast<intptr_t>(pg.L()))),  // G
                cv::Mat(height, width, CV_MAKETYPE(depth, 1),
                        reinterpret_cast<void*>(static_cast<intptr_t>(pr.L())))};  // R
            cv::Mat out;
            cv::merge(planes, 3, out);
            return out;
        }

        HTuple ptr;
        HalconCpp::GetImagePointer1(obj, &ptr, &type, &w, &h);
        const int   width  = static_cast<int>(w.L());
        const int   height = static_cast<int>(h.L());
        const void* src    = reinterpret_cast<const void*>(static_cast<intptr_t>(ptr.L()));
        if (width < 1 || height < 1 || src == nullptr) return cv::Mat();
        const int depth = DepthFromHalconType(type);
        cv::Mat   out(height, width, CV_MAKETYPE(depth, 1));
        std::memcpy(out.data, src, out.total() * out.elemSize());
        return out;
    } catch (const std::exception& e) {
        throw std::runtime_error(std::string("HObjectToMat 失败: ") + e.what());
    }
}

// ------------------------------------------------------------------ engine

class EngineHost {
public:
    static EngineHost& Instance() {
        static EngineHost host;
        return host;
    }

    HDev::HDevProgram& Program() { return *program_; }

private:
    EngineHost() {
        const std::string dir    = ModuleDirectory();
        const std::string script = dir + "/hdev/EL.hdev";
        if (!std::filesystem::exists(std::filesystem::u8path(script)))
            throw std::runtime_error("找不到检测脚本: " + script);
        engine_ = std::make_unique<HDev::HDevEngine>();
        engine_->SetEngineAttribute("ignore_unresolved_lines", HTuple("true"));
        engine_->SetEngineAttribute("ignore_invalid_lines", HTuple("true"));
        program_ = std::make_unique<HDev::HDevProgram>(script.c_str());
        program_->LoadProgram(script.c_str());
    }

    std::unique_ptr<HDev::HDevEngine>  engine_;
    std::unique_ptr<HDev::HDevProgram> program_;
};

}  // namespace

// ================================================================== Detection

bool Detection::Detection_init(const json& parmDict, ResourceDictPtr& resourceDict,
                               json& outJson, std::string& ex) {
    try {
        EngineHost& host = EngineHost::Instance();

        // json -> runtime dict; the model path defaults to an absolute one next
        // to this DLL so the script never resolves './config/...' against an
        // unknown working directory.
        json seeded = parmDict.is_object() ? parmDict : json::object();
        if (!seeded.contains("Model") || !seeded["Model"].is_object())
            seeded["Model"] = json::object();
        if (!seeded["Model"].contains("Path") || !seeded["Model"]["Path"].is_object())
            seeded["Model"]["Path"] = json::object();
        if (!seeded["Model"]["Path"].contains("Value"))
            seeded["Model"]["Path"]["Value"] = AbsoluteModelPath();

        HTuple parmDictHandle;
        HalconCpp::CreateDict(&parmDictHandle);
        JsonToDict(parmDictHandle, seeded);

        HDev::HDevProcedure     proc(host.Program(), "Detection_init");
        HDev::HDevProcedureCall call = proc.CreateCall();
        call.SetInputCtrlParamTuple("ParmDict", parmDictHandle);
        call.Execute();

        HTuple resHandle = call.GetOutputCtrlParamTuple("ResourceDictHandle");
        HTuple exValue   = call.GetOutputCtrlParamTuple("Ex");

        if (resHandle.Length() != 1) {
            const std::string message = (exValue.Length() > 0)
                                            ? std::string(exValue[0].S().Text())
                                            : std::string("Detection_init 失败");
            throw std::runtime_error(message);
        }

        resourceDict = hdict::create_dict();
        /* The engine created that dictionary, so its reference count drops with
           the call frame. Keep a reference of our own inside the resource
           object: ResourceDictPtr then owns the dictionary for as long as the
           caller keeps it, and Detection_process can hand it back safely. */
        auto keeper = std::make_shared<HalconCpp::HHandle>();
        keeper->SetHandle(static_cast<Hlong>(resHandle[0].H().GetHandle()));
        hdict::set_dict_object_shared(resourceDict, kResKeyHandleKeeper, keeper);
        hdict::set_dict_tuple(
            resourceDict, kResKeyHalconDict,
            std::to_string(static_cast<long long>(keeper->GetHandle())));

        /* EL.hdev returns the completed parameter dictionary as JSONData; older
           scripts only echo ParmDict, so fall back to the local copy. */
        outJson = JsonFromDict(parmDictHandle);
        try {
            HTuple jsonOut = call.GetOutputCtrlParamTuple("JSONData");
            if (jsonOut.Length() == 1) outJson = JsonFromDict(jsonOut);
        } catch (...) {
        }
        ex.clear();
        return true;
    } catch (const std::exception& e) {
        ex = e.what();
        return false;
    } catch (HDev::HDevEngineException& e) {
        ex = e.Message() != nullptr ? e.Message() : "引擎异常";
        return false;
    }
}

DDRe Detection::Detection_process(const std::vector<cv::Mat>& images, const std::string& idTime,
                                  const json& parmDict, const ResourceDictPtr& resourceDict,
                                  json& outParmDict) {
    DDRe re;
    try {
        /* EL.hdev composes the three light shots of each side itself and takes
           the six mono images as one object tuple, selecting
               1..3 -> TOP1..TOP3 ,  4..6 -> Bottom1..Bottom3
           The caller hands them over in acquisition order
               Bottom3, Bottom2, Bottom1, Top3, Top2, Top1
           i.e. exactly the reverse, which is what the reorder below does. */
        if (images.size() != 6)
            throw std::runtime_error(
                "EL.hdev 需要 6 张单通道图（顺序 Bottom3,Bottom2,Bottom1,"
                "Top3,Top2,Top1），实际收到 " +
                std::to_string(images.size()) + " 张");
        const std::vector<cv::Mat> ordered(images.rbegin(), images.rend());

        EngineHost& host = EngineHost::Instance();

        // parmDict (json) -> dict the script reads
        HTuple parmDictHandle;
        HalconCpp::CreateDict(&parmDictHandle);
        JsonToDict(parmDictHandle, parmDict.is_object() ? parmDict : json::object());

        // six mono images -> one object tuple
        HObject objects = MatToHObject(ordered.front());
        for (size_t i = 1; i < ordered.size(); ++i) {
            HObject next = MatToHObject(ordered[i]);
            HObject merged;
            HalconCpp::ConcatObj(objects, next, &merged);
            objects = merged;
        }

        /* Hand the engine the dictionary kept alive in Detection_init: the
           HHandle carried by the resource object holds a real reference, so the
           handle is valid even though the init frame is long gone. */
        if (!resourceDict) throw std::runtime_error("资源句柄为空，请先调用 Detection_init");
        const auto keeper = hdict::get_dict_object_as<std::shared_ptr<HalconCpp::HHandle>>(
            resourceDict, kResKeyHandleKeeper);
        if (!keeper) throw std::runtime_error("资源句柄已失效，请重新调用 Detection_init");
        HTuple resHandle(*keeper);

        HDev::HDevProcedure     proc(host.Program(), "Detection_process");
        HDev::HDevProcedureCall call = proc.CreateCall();
        call.SetInputIconicParamObject("Image", objects);
        call.SetInputCtrlParamTuple("IDTime", HTuple(idTime.c_str()));
        call.SetInputCtrlParamTuple("ParmDict", parmDictHandle);
        call.SetInputCtrlParamTuple("ResourceDictHandle", resHandle);
        call.Execute();

        HObject saveImage = call.GetOutputIconicParamObject("SaveImage");
        HObject dispImage = call.GetOutputIconicParamObject("DispImage");
        HTuple  allQuality = call.GetOutputCtrlParamTuple("AllQuality");
        HTuple  exValue    = call.GetOutputCtrlParamTuple("Ex");

        const char* exText = (exValue.Length() > 0 &&
                              exValue[0].Type() == HalconCpp::eElementTypeString)
                                 ? exValue[0].S().Text()
                                 : "";
        if (exText != nullptr && exText[0] != '\0')
            throw std::runtime_error(std::string("EL.hdev: ") + exText);

        /* EL returns RegionDict (per-class regions) instead of a parameter
           dict, so the caller gets its own parameters back unchanged. */
        outParmDict   = parmDict.is_object() ? parmDict : json::object();
        re.allQuality = JsonFromDict(allQuality);
        re.dispImage  = HObjectToMat(dispImage);
        re.imgdraw    = HObjectToMat(saveImage);
        re.flag       = true;
        re.errMsg.clear();
        return re;
    } catch (const std::exception& e) {
        re.flag       = false;
        re.errMsg     = e.what();
        re.allQuality = json::object();
        return re;
    } catch (HDev::HDevEngineException& e) {
        re.flag       = false;
        re.errMsg     = e.Message() != nullptr ? e.Message() : "引擎异常";
        re.allQuality = json::object();
        return re;
    }
}

bool Detection::Post_processing(const cv::Mat& inDispImage, cv::Mat& dispImage,
                                const ResourceDictPtr& resourceDict, const json& parmDict,
                                std::string& ex) {
    (void)resourceDict;
    (void)parmDict;
    try {
        inDispImage.copyTo(dispImage);
        ex.clear();
        return true;
    } catch (const std::exception& e) {
        ex = e.what();
        return false;
    }
}

}  // namespace MLIQMetrics
