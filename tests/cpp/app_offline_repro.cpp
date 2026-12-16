/* app_offline_repro -- what the app does when 开始检测 runs offline
 *
 * Same three inputs the plugin feeds the detector:
 *   parmDict = config/AlgConfig/DefectDetectionInputParams.json
 *   idTime   = "yyyyMMdd_hhmmss_zzz" text (the app passes a string, not a number)
 *   images   = scratchTestImages/{Bottom3,Bottom2,Bottom1,Top3,Top2,Top1}.png
 *
 * Usage: app_offline_repro.exe <app-dir> [idTime]
 */
#include "MLDefectDetection.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include <opencv2/imgcodecs.hpp>

namespace {

bool ReadImage(const std::string& path, cv::Mat& out)
{
  std::ifstream ifs(path, std::ios::binary);

  if (!ifs)
    return false;
  std::vector<unsigned char> buffer((std::istreambuf_iterator<char>(ifs)),
                                    std::istreambuf_iterator<char>());
  if (buffer.empty())
    return false;
  out = cv::imdecode(buffer, cv::IMREAD_UNCHANGED);
  return !out.empty();
}

}  // namespace

int main(int argc, char** argv)
{
  const std::string dir     = argc > 1 ? argv[1] : ".";
  const std::string idTime  = argc > 2 ? argv[2] : "20241202_084000_123";

  try
  {
    MLIQMetrics::json parm = MLIQMetrics::json::object();
    {
      std::ifstream ifs(dir + "/config/AlgConfig/DefectDetectionInputParams.json");

      if (ifs)
        ifs >> parm;
    }
    printf("parm keys: %zu   idTime=[%s]\n", parm.size(), idTime.c_str());

    const char* const names[6] = {"Bottom3.png", "Bottom2.png", "Bottom1.png",
                                  "Top3.png", "Top2.png", "Top1.png"};
    std::vector<cv::Mat> images;

    for (int i = 0; i < 6; i++)
    {
      cv::Mat img;

      if (!ReadImage(dir + "/scratchTestImages/" + names[i], img))
      {
        printf("FAIL read %s\n", names[i]);
        return 1;
      }
      images.push_back(img);
    }
    printf("images loaded: %zu (%dx%d)\n", images.size(), images[0].cols,
           images[0].rows);

    /* The app runs each detection on a Qt worker thread (QtConcurrent), and the
       init and the process click are different threads: run both off the main
       thread here as well. */
    MLIQMetrics::Detection                     detection;
    MLIQMetrics::ResourceDictPtr               resource;
    MLIQMetrics::json                          initOut;
    std::string                                err;

    if (!detection.Detection_init(parm, resource, initOut, err))
    {
      printf("FAIL init: %s\n", err.c_str());
      return 1;
    }
    printf("init ok, JSONData keys: %zu\n", initOut.size());

    const auto re = detection.Detection_process(images, idTime, initOut, resource, parm);

    if (!re.flag)
    {
      printf("FAIL process: %s\n", re.errMsg.c_str());
      return 1;
    }
    printf("process ok: disp %dx%d, draw %dx%d\n", re.dispImage.cols,
           re.dispImage.rows, re.imgdraw.cols, re.imgdraw.rows);
    printf("allQuality keys (%zu):", re.allQuality.size());
    for (auto it = re.allQuality.begin(); it != re.allQuality.end(); ++it)
      printf(" %s", it.key().c_str());
    printf("\n");
  }
  catch (std::exception& e)
  {
    printf("std exception: %s\n", e.what());
    return 1;
  }
  return 0;
}
