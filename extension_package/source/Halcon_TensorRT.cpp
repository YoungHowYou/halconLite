/* Halcon_TensorRT.cpp -- TensorRT backend stubs for semseg_load_model /
 * semseg_predict. No NVIDIA SDK on the build machine: the bodies probe for
 * the SDK at run time and fail with a clear error when it is absent. */
#include <windows.h>

#include "Halcon.h"
#include "hlib/HError.h"
#include "hproc_internal.h"  /* HProcFail (static inline) */

static void HtsExtTrtUnavailable(Hproc_handle ph)
{
  HMODULE mod = LoadLibraryA("nvinfer_10.dll");

  if (mod == NULL)
    mod = LoadLibraryA("nvinfer.dll");
  if (mod == NULL)
  {
    HProcFail(ph, 31010); /* TensorRT SDK not available */
    return;
  }
  FreeLibrary(mod);
  HProcFail(ph, 31011); /* SDK present, TRT backend not built in this port */
}
extern "C" Herror Hsemseg_trt_load_model(Hproc_handle ph) {
  HtsExtTrtUnavailable(ph);
  (void)ph;

  return H_MSG_OK;}
extern "C" Herror Hsemseg_trt_predict(Hproc_handle ph) {
  HtsExtTrtUnavailable(ph);
  (void)ph;

  return H_MSG_OK;}
