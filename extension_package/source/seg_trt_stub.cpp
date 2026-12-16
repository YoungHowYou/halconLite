/*****************************************************************************
 * seg_trt_stub.cpp -- TensorRT backend stubs.
 *
 * The extension package compiles seg_trt.cpp only when the NVIDIA TensorRT SDK
 * is installed; this port replaces it with stubs that fail every call with a
 * clear message (the operators additionally probe for nvinfer at runtime, so
 * hosts without the SDK get a clean error instead of a link-time dependency).
 *****************************************************************************/

#include <string>
#include <utility>
#include <vector>

#include "seg/seg.hpp"

namespace seg
{

struct TrtModel::Impl
{
  /* never instantiated: the stub keeps impl_ null */
};

static char const* kTrtMissing = "TensorRT SDK not available in this build";

TrtModel::TrtModel() = default;
TrtModel::~TrtModel() = default;

bool TrtModel::load(const std::string&, const std::string&, const TrtOptions&,
                    int, int, std::string& err)
{
  err = kTrtMissing;
  return false;
}

bool TrtModel::predict(const cv::Mat&, const std::vector<float>&, cv::Mat&,
                       std::string& err)
{
  err = kTrtMissing;
  return false;
}

int TrtModel::input_width() const { return 0; }
int TrtModel::input_height() const { return 0; }
int TrtModel::num_classes() const { return 0; }

bool TrtModel::forward(const cv::Mat&, const float**, std::string& err)
{
  err = kTrtMissing;
  return false;
}

int TrtModel::halo() const { return 32; }
int TrtModel::stride() const { return 512; }
const std::vector<std::string>& TrtModel::class_names() const
{
  static std::vector<std::string> const empty;
  return empty;
}
const std::string& TrtModel::engine_file() const
{
  static std::string const empty;
  return empty;
}
bool TrtModel::engine_built() const { return false; }
void TrtModel::set_default_thresholds(std::vector<float>) {}
const std::vector<float>& TrtModel::default_thresholds() const
{
  static std::vector<float> const empty;
  return empty;
}

} /* namespace seg */
