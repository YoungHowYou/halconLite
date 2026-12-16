/*****************************************************************************
 * extinfer.cpp -- Halcon_SoftwarePackage port: inference operators
 *                 (semseg_load_model/predict, yolo_seg_detect on OpenVINO;
 *                 semseg_trt_load_model/predict as a TensorRT skeleton).
 *
 * The model cores (yolo_core / seg_core, copied next to this file) speak
 * MLIQMetrics::hdict::DictPtr.  Our operator parameter is the NATIVE HalconLite
 * dict handle, so each call mirrors the native dict into a temporary hdict
 * (tuples as JSON, InputImage as shared_ptr<cv::Mat>), runs the capi, and
 * mirrors the results back (JSON tuples; LabelImage/ClassLabelImage as fresh
 * image objects; BoundingBoxes as a region-array object entry).
 *
 * TensorRT: this machine has no NVIDIA SDK, so the two trt operators probe for
 * nvinfer at runtime and fail with a clear message -- the same "SDK absent"
 * behaviour the extension package has when built without TensorRT.
 *****************************************************************************/

#include <stdlib.h>
#include <string.h>

#include <windows.h>

#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <opencv2/opencv.hpp>

#include "Halcon.h"
#include "hlib/DBNew.h"
#include "objparam.h"
#include "imgbase.h"
#include "tuple_op.h"
#include "dict.h"
#include "handle.h"

#include "hdict_core.h"
#include "yolo/yolo_capi.h"
#include "seg/seg_capi.h"

#if defined(_WIN32) && !defined(HALCONLITE_STATIC)
extern "C" __declspec(dllimport) const HHandleInfo g_dict_type;
#else
extern "C" const HHandleInfo g_dict_type;
#endif

namespace
{

struct InferPayload
{
  int         kind; /* 0 = seg (OpenVINO), 1 = yolo (OpenVINO) */
  void*       model;
  /* seg.hpp 写明"同一句柄不可并发"（Model 里只有一个 ov::InferRequest，
     TrtModel 里只有一个 IExecutionContext），互斥由 supply 层按句柄保证。
     HDevelop 的 par_start 会让两个线程同时打到同一个句柄（脚本里把 CPU/GPU
     两次 load 写进同一个 ModelHandle 就是这样），没有这把锁时第二个线程会和
     第一个抢占 InferRequest，seg_predict 返回失败 → 算子答 31000。 */
  std::mutex  lock;
};

Herror infer_handle_destroy(Hproc_handle ph, void* data)
{
  (void)ph;
  InferPayload* payload = (InferPayload*)data;
  if (payload != NULL)
  {
    if (payload->model != NULL)
    {
      if (payload->kind == 0)
        seg_model_destroy((SegModel)payload->model);
      else
        yolo_model_destroy((YoloModel)payload->model);
      payload->model = NULL;
    }
    delete payload;
  }
  return H_MSG_OK;
}

} /* anonymous namespace */

extern "C"
{

const HHandleInfo g_infer_type = HANDLE_INFO_INITIALIZER(
    (INT4_8)0xFFFFFFFEBEEB00F2ULL, "inference_model", NULL, NULL, "INFERENCE",
    infer_handle_destroy, NULL, NULL);

/* ---------------------------------------------------------------- mirror */

static bool HtsExtTupleToJson(HProcParam const* slot, nlohmann::json* out)
{
  INT4_8 i;

  if (slot == NULL)
    return false;
  if (slot->num == 1)
  {
    if (slot->type == HPROC_PARAM_TYPE_LONG)
      *out = (long long)(slot->capacity == 0 ? slot->value.l : slot->elem.l[0]);
    else if (slot->type == HPROC_PARAM_TYPE_DOUBLE)
      *out = (slot->capacity == 0 ? slot->value.d : slot->elem.d[0]);
    else if (slot->type == HPROC_PARAM_TYPE_STRING)
    {
      char const* s = slot->capacity == 0 ? slot->value.s : slot->elem.s[0];
      *out = s != NULL ? s : "";
    }
    else if (slot->type == HPROC_PARAM_TYPE_MIXED)
    {
      Hcpar const* v = (Hcpar const*)slot->elem.p;
      if (v[0].type == LONG_PAR)
        *out = (long long)v[0].par.l;
      else if (v[0].type == DOUBLE_PAR)
        *out = v[0].par.d;
      else if (v[0].type == STRING_PAR)
        *out = v[0].par.s != NULL ? v[0].par.s : "";
      else
        return false;
    }
    else
      return false;
    return true;
  }
  *out = nlohmann::json::array();
  for (i = 0; i < slot->num; i++)
  {
    if (slot->type == HPROC_PARAM_TYPE_LONG)
      out->push_back((long long)(slot->capacity == 0 ? slot->value.l
                                                     : slot->elem.l[i]));
    else if (slot->type == HPROC_PARAM_TYPE_DOUBLE)
      out->push_back(slot->capacity == 0 ? slot->value.d : slot->elem.d[i]);
    else if (slot->type == HPROC_PARAM_TYPE_STRING)
    {
      char const* s = slot->capacity == 0 ? slot->value.s : slot->elem.s[i];
      out->push_back(s != NULL ? s : "");
    }
    else if (slot->type == HPROC_PARAM_TYPE_MIXED)
    {
      Hcpar const* v = (Hcpar const*)slot->elem.p + i;
      if (v->type == LONG_PAR)
        out->push_back((long long)v->par.l);
      else if (v->type == DOUBLE_PAR)
        out->push_back(v->par.d);
      else if (v->type == STRING_PAR)
        out->push_back(v->par.s != NULL ? v->par.s : "");
      else
        return false;
    }
    else
      return false;
  }
  return true;
}

static MLIQMetrics::hdict::DictPtr HtsExtMirrorToHdict(Hproc_handle ph,
                                                       HtsDict* src)
{
  HtsDictEntry* e = HtsDictFirst(src);

  MLIQMetrics::hdict::DictPtr dst = MLIQMetrics::hdict::create_dict();
  if (!dst)
    return dst;
  for (; e != NULL; e = HtsDictNext(src, e))
  {
    if (e->kind == HTS_DICT_ENTRY_TUPLE)
    {
      nlohmann::json j;
      if (HtsExtTupleToJson(e->tuple, &j))
        MLIQMetrics::hdict::set_dict_tuple(dst, e->key, j);
    }
    else if (e->kind == HTS_DICT_ENTRY_OBJECT && e->num_objects >= 1)
    {
      /* only InputImage is mirrored; outputs are written by the core */
      if (strcmp(e->key, "InputImage") == 0)
      {
        Hkey  region = NULL;
        Hkey* images = NULL;
        int   num    = 0;
        Himage* real = NULL;

        if (DBFetchObject(ph, e->objects[0], &region, &images, &num) ==
                H_MSG_OK &&
            images != NULL && num >= 1 &&
            DBFetchImage(ph, images[0], &real) == H_MSG_OK && real != NULL)
        {
          /* CV_8UC1 is 0, so a "> 0" test here never stores the image. */
          int cvType = real->kind == BYTE_IMAGE ? CV_8UC1 : -1;
          if (cvType >= 0)
          {
            cv::Mat m((int)real->height, (int)real->width, cvType,
                      (void*)real->pixel.b);
            MLIQMetrics::hdict::set_dict_object_shared(
                dst, "InputImage",
                std::make_shared<cv::Mat>(m.clone()));
          }
        }
      }
    }
  }
  return dst;
}

static bool HtsExtJsonToTuple(HtsDict* dict, char const* key,
                              nlohmann::json const& j)
{
  std::vector<HtsOutElem> elems;
  std::vector<std::string> hold;

  /* String elements must outlive the HtsDictSetTuple call: c_str() of a
     temporary std::string dangles after the full expression (this once
     mirrored ["crack","chip","notch"] as ["notch","notch","notch"]). */
  if (j.is_array())
  {
    hold.reserve(j.size());
    for (auto const& v : j)
    {
      HtsOutElem e;
      if (v.is_number_integer())
      {
        e.kind = 0;
        e.l    = (INT4_8)v.get<long long>();
      }
      else if (v.is_number())
      {
        e.kind = 1;
        e.d    = v.get<double>();
      }
      else if (v.is_string())
      {
        e.kind = 2;
        hold.push_back(v.get<std::string>());
        e.s = hold.back().c_str();
      }
      else
        continue;
      elems.push_back(e);
    }
  }
  else if (j.is_number_integer())
  {
    HtsOutElem e;
    e.kind = 0;
    e.l    = (INT4_8)j.get<long long>();
    elems.push_back(e);
  }
  else if (j.is_number())
  {
    HtsOutElem e;
    e.kind = 1;
    e.d    = j.get<double>();
    elems.push_back(e);
  }
  else if (j.is_string())
  {
    HtsOutElem e;
    e.kind = 2;
    hold.push_back(j.get<std::string>());
    e.s = hold.back().c_str();
    elems.push_back(e);
  }
  else if (j.is_boolean())
  {
    HtsOutElem e;
    e.kind = 0;
    e.l    = j.get<bool>() ? 1 : 0;
    elems.push_back(e);
  }
  else
    return false;
  return HtsDictSetTuple(dict, key,
                         elems.empty() ? NULL : elems.data(),
                         (INT4_8)elems.size()) != 0;
}

static bool HtsExtStoreMat(Hproc_handle ph, HtsDict* dict, char const* key,
                           std::shared_ptr<cv::Mat> const& m)
{
  Himage*    image;
  Hrlregion* domain;
  Hkey       objkey = NULL;
  Hkey       ids[1];
  int        kind;
  int        r;

  if (m == NULL || m->empty())
    return false;
  kind = m->type() == CV_16UC1 ? UINT2_IMAGE : BYTE_IMAGE;
  if (kind != UINT2_IMAGE && m->type() != CV_8UC1)
    return false;
  image = HtsImageAlloc(kind, m->cols, m->rows);
  if (image == NULL)
    return false;
  memcpy(image->pixel.b, m->data,
         (size_t)m->cols * (size_t)m->rows * (kind == UINT2_IMAGE ? 2 : 1));
  domain = HtsRegionAlloc((size_t)m->rows);
  if (domain == NULL)
  {
    HtsImageFree(image);
    return false;
  }
  for (r = 0; r < m->rows; r++)
    if (HtsRegionAddRun(domain, r, 0, m->cols - 1) != H_MSG_OK)
      break;
  if (HProcStoreObjImage(ph, image, domain, &objkey) != H_MSG_OK || objkey == NULL)
  {
    HtsImageFree(image);
    free(domain);
    return false;
  }
  ids[0] = objkey;
  if (!HtsDictSetObjects(dict, key, false, ids, 1))
  {
    DBDelObject(ph, objkey);
    return false;
  }
  DBDelObject(ph, objkey);
  return true;
}

static void HtsExtMirrorBack(Hproc_handle ph, HtsDict* dst,
                             MLIQMetrics::hdict::DictPtr const& src)
{
  std::vector<std::string> keys;

  try
  {
    keys = MLIQMetrics::hdict::get_dict_param_keys(src);
  }
  catch (...)
  {
    return;
  }
  for (std::string const& k : keys)
  {
    try
    {
      nlohmann::json j = MLIQMetrics::hdict::get_dict_tuple(src, k);
      (void)HtsExtJsonToTuple(dst, k.c_str(), j);
      continue;
    }
    catch (...)
    {}
    try
    {
      std::any a = MLIQMetrics::hdict::get_dict_object(src, k);
      if (auto m = std::any_cast<std::shared_ptr<cv::Mat>>(&a))
      {
        (void)HtsExtStoreMat(ph, dst, k.c_str(), *m);
        continue;
      }
      if (auto v = std::any_cast<std::shared_ptr<std::vector<cv::Rect>>>(&a))
      {
        std::vector<Hkey> ids;

        for (cv::Rect const& rc : **v)
        {
          Hrlregion* region = HtsRegionAlloc((size_t)rc.height);
          Hkey       region_key = NULL;
          Hkey       objkey = NULL;
          int        r;

          if (region == NULL)
            break;
          for (r = 0; r < rc.height; r++)
            if (HtsRegionAddRun(region, rc.y + r, rc.x, rc.x + rc.width - 1) !=
                H_MSG_OK)
              break;
          /* 矩形 -> region-only 对象组件 */
          if (DBStoreRegion(ph, region, &region_key) == H_MSG_OK &&
              DBStoreObject(ph, region_key, NULL, 0, true, &objkey) == H_MSG_OK)
            ids.push_back(objkey);
          else
            free(region);
        }
        if (!ids.empty())
        {
          (void)HtsDictSetObjects(dst, k.c_str(), false, ids.data(),
                                  (INT4_8)ids.size());
          for (Hkey id : ids)
            DBDelObject(ph, id);
        }
        continue;
      }
    }
    catch (...)
    {}
  }
}

/* ------------------------------------------------------------- operators */

static HtsDict* HtsExtInDict(Hproc_handle ph, int par)
{
  HtsDict* dict = NULL;

  if (HPGetPElemH(ph, par, &g_dict_type, 1, (void**)&dict, NULL, false) !=
      H_MSG_OK)
    return NULL;
  return dict;
}

static InferPayload* HtsExtInInfer(Hproc_handle ph, int par)
{
  InferPayload* payload = NULL;

  if (HPGetPElemH(ph, par, &g_infer_type, 1, (void**)&payload, NULL, false) !=
      H_MSG_OK)
    return NULL;
  return payload;
}

/* OpenvinoLoadModel (::HDict : Handle) -- yolo 模型加载（扩展包遗留名，但是
   yolo_seg_detect 唯一的模型装载入口，接口名保持原样）。 */
extern "C" Herror Hopenvino_load_model(Hproc_handle ph) {
  HtsDict* dict = HtsExtInDict(ph, 1);
  MLIQMetrics::hdict::DictPtr hd;
  YoloModel                   model = NULL;
  void**                      handle_data = NULL;
  InferPayload*               payload;

  if (dict == NULL)
  {
    return 30001;
  }
  hd = HtsExtMirrorToHdict(ph, dict);
  if (!hd)
  {
    return H_MSG_FAIL;
  }
  try
  {
    if (yolo_openvino_load_model((YoloDict)&hd, &model) != YOLO_OK ||
        model == NULL)
    {
      return 31000;
    }
  }
  catch (...)
  {
    return 30052;
  }
  try
  {
    nlohmann::json w = MLIQMetrics::hdict::get_dict_tuple(hd, "\xe5\xae\xbd");
    nlohmann::json h = MLIQMetrics::hdict::get_dict_tuple(hd, "\xe9\xab\x98");
    (void)HtsExtJsonToTuple(dict, "\xe5\xae\xbd", w);
    (void)HtsExtJsonToTuple(dict, "\xe9\xab\x98", h);
  }
  catch (...)
  {}
  payload = new (std::nothrow) InferPayload();
  if (payload == NULL)
  {
    yolo_model_destroy(model);
    return H_MSG_FAIL;
  }
  payload->kind  = 1;
  payload->model = model;
  if (HXAllocOutputHandle(ph, 1, &handle_data, &g_infer_type) != H_MSG_OK)
  {
    delete payload;
    yolo_model_destroy(model);
    return H_MSG_OK;
  }
  *handle_data = payload;

  return H_MSG_OK;}

/* semseg_load_model (::HDict : Handle) */
extern "C" Herror Hsemseg_load_model(Hproc_handle ph) {
  HtsDict* dict = HtsExtInDict(ph, 1);
  MLIQMetrics::hdict::DictPtr hd;
  SegModel                    model = NULL;
  void**                      handle_data = NULL;
  InferPayload*               payload;

  if (dict == NULL)
  {
    return 30001;
  }
  hd = HtsExtMirrorToHdict(ph, dict);
  if (!hd)
  {
    return H_MSG_FAIL;
  }
  try
  {
    if (seg_openvino_load_model((SegDict)&hd, &model) != SEG_OK || model == NULL)
    {
      char const* e = seg_last_error();
      if (e != NULL)
        HSetErrText(const_cast<char*>(e));
      return 31000;
    }
  }
  catch (...)
  {
    return 30052;
  }
  /* seg 把模型信息写回镜像字典（宽/高/类别数/类别名/类号/逐类阈值），
   全量镜像回原生字典 —— 与官方"写回同一字典"语义一致。 */
  HtsExtMirrorBack(ph, dict, hd);
  payload = new (std::nothrow) InferPayload();
  if (payload == NULL)
  {
    seg_model_destroy(model);
    return H_MSG_FAIL;
  }
  payload->kind  = 0;
  payload->model = model;
  if (HXAllocOutputHandle(ph, 1, &handle_data, &g_infer_type) != H_MSG_OK)
  {
    delete payload;
    seg_model_destroy(model);
    return H_MSG_OK;
  }
  *handle_data = payload;

  return H_MSG_OK;}

/* semseg_predict (::Handle, HDict :) */
extern "C" Herror Hsemseg_predict(Hproc_handle ph) {
  InferPayload* payload = HtsExtInInfer(ph, 1);
  HtsDict*      dict    = HtsExtInDict(ph, 2);
  MLIQMetrics::hdict::DictPtr hd;

  if (payload == NULL || payload->kind != 0 || payload->model == NULL ||
      dict == NULL)
  {
    return 30001;
  }
  hd = HtsExtMirrorToHdict(ph, dict);
  if (!hd)
  {
    return H_MSG_FAIL;
  }
  try
  {
    /* 同一句柄串行推理：两个线程共用一个 ModelHandle 时排队而不是抢
       infer_request_。不同句柄（例如 CPU/GPU 各 load 一次）仍然并行。 */
    std::lock_guard<std::mutex> guard(payload->lock);
    if (seg_predict((SegModel)payload->model, (SegDict)&hd) != SEG_OK)
    {
      char const* e = seg_last_error();
      if (e != NULL)
        HSetErrText(const_cast<char*>(e));
      return 31000;
    }
  }
  catch (...)
  {
    return 30052;
  }
  HtsExtMirrorBack(ph, dict, hd);

  return H_MSG_OK;}

/* yolo_seg_detect (::Handle, HDict :) */
extern "C" Herror Hyolo_seg_detect(Hproc_handle ph) {
  InferPayload* payload = HtsExtInInfer(ph, 1);
  HtsDict*      dict    = HtsExtInDict(ph, 2);
  MLIQMetrics::hdict::DictPtr hd;

  if (payload == NULL || payload->kind != 1 || payload->model == NULL ||
      dict == NULL)
  {
    return 30001;
  }
  hd = HtsExtMirrorToHdict(ph, dict);
  if (!hd)
  {
    return H_MSG_FAIL;
  }
  try
  {
    std::lock_guard<std::mutex> guard(payload->lock);
    if (yolo_seg_detect((YoloModel)payload->model, (YoloDict)&hd) != YOLO_OK)
    {
      return 31000;
    }
  }
  catch (...)
  {
    return 30052;
  }
  HtsExtMirrorBack(ph, dict, hd);

  return H_MSG_OK;}







} /* extern "C" */
