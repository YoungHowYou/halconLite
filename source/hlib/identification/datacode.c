#include <string.h>
#include <stdio.h>

#include "Halcon.h"
#include "hproc_internal.h"
#include "handle.h"
#include "tuple_op.h"
#include "objparam.h"
#include "ecc200.h"

#define HTS_DATA_MATRIX_ECC200 0xc0de2d4u

typedef struct HtsDataCodeModel
{
  uint32_t type;
  int      recognition;
} HtsDataCodeModel;

void HtsOpCreateDataCode2DModel(Hproc_handle proc_handle)
{
  HProcParam* type = HtsInCtrl(proc_handle, 0);
  HProcParam* name = HtsInCtrl(proc_handle, 1);
  HProcParam* value = HtsInCtrl(proc_handle, 2);
  char const* type_name = HtsElemString(type, 0);
  char const* param_name = HtsElemString(name, 0);
  char const* param_value = HtsElemString(value, 0);
  int recognition = -1;
  HtsDataCodeModel* model;
  HtsHandle* handle;

  {
    char const* path = getenv("HTS_DATACODE_LOG");

    if (path != NULL && path[0] != '\0')
    {
      FILE* f = fopen(path, "a");
      if (f != NULL)
      {
        fprintf(f, "create type=%p [%d,%lld,%lld] [%s] name=[%s] value=[%s]\n",
                (void*)type, type != NULL ? type->type : -1,
                type != NULL ? (long long)type->num : -1LL,
                type != NULL ? (long long)type->capacity : -1LL,
                type_name != NULL ? type_name : "(null)",
                param_name != NULL ? param_name : "(null)",
                param_value != NULL ? param_value : "(null)");
        fclose(f);
      }
    }
  }
  if (type_name == NULL || strcmp(type_name, "Data Matrix ECC 200") != 0)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  if (param_name != NULL && strcmp(param_name, "default_parameters") != 0)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  if (param_value != NULL)
  {
    if (strcmp(param_value, "standard_recognition") == 0)
      recognition = 0;
    else if (strcmp(param_value, "enhanced_recognition") == 0)
      recognition = 1;
    else if (strcmp(param_value, "maximum_recognition") == 0)
      recognition = 2;
    else
    {
      HProcFail(proc_handle, 8869);
      return;
    }
  }

  model = (HtsDataCodeModel*)calloc(1, sizeof(HtsDataCodeModel));
  if (model == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  model->type = HTS_DATA_MATRIX_ECC200;
  model->recognition = recognition;
  handle = HtsHandleNew(HTS_HANDLE_DATA_CODE_MODEL, "datacode_2d",
                        "data_code_2d", model);
  if (handle == NULL)
  {
    free(model);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  (void)HtsOutOwnedHandles(proc_handle, 0, &handle, 1);
}

extern Herror HtsXldPostContour(Hproc_handle proc_handle, int out_par,
                                double const* rows, double const* cols, INT4_8 n);

void HtsOpFindDataCode2D(Hproc_handle proc_handle)
{
  HProcParam* handle_par = HtsInCtrl(proc_handle, 0);
  HtsDataCodeModel* model;
  Himage* image;
  INT4_8 channels;
  HtsEcc200Symbol symbol;
  char const* decoded[1];
  INT4_8 result_handle = 1;
  INT4_8 channel;
  int found = 0;

  if (handle_par == NULL)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  model = (HtsDataCodeModel*)HtsHandleData(handle_par->value.p,
                                            HTS_HANDLE_DATA_CODE_MODEL);
  channels = HProcInObjChannelCount(proc_handle, 1);
  if (model == NULL || model->type != HTS_DATA_MATRIX_ECC200 || channels < 1)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  image = HProcInObjImage(proc_handle, 1);
  if (image == NULL || image->kind != BYTE_IMAGE)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  for (channel = 0; channel < channels * 2 && !found; channel++)
  {
    image = HProcInObjImageChannel(proc_handle, 1, (int)(channel % channels));
    if (image == NULL || image->kind != BYTE_IMAGE)
      continue;
    found = HtsEcc200DetectEx(image->pixel.b, (int)image->width, (int)image->height,
                              model->recognition, channel >= channels, &symbol);
  }
  if (found)
  {
    if (HtsXldPostContour(proc_handle, 1, symbol.rows, symbol.cols, 5) != H_MSG_OK)
    {
      free(symbol.text);
      HProcFail(proc_handle, 7200);
      return;
    }
    decoded[0] = symbol.text;
    (void)HtsOutLongs(proc_handle, 0, &result_handle, 1);
    (void)HtsOutStrings(proc_handle, 1, decoded, 1);
    free(symbol.text);
  }
  else
  {
    (void)HProcSetOutObjKeys(proc_handle, 1, NULL, 0);
    (void)HtsOutLongs(proc_handle, 0, NULL, 0);
    decoded[0] = "";
    (void)HtsOutStrings(proc_handle, 1, decoded, 0);
  }
}

void HtsOpClearDataCode2DModel(Hproc_handle proc_handle)
{
  HProcParam* handle_par = HtsInCtrl(proc_handle, 0);
  HtsDataCodeModel* model;

  if (handle_par == NULL || handle_par->num != 1)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  model = (HtsDataCodeModel*)HtsHandleData(handle_par->value.p,
                                            HTS_HANDLE_DATA_CODE_MODEL);
  if (model == NULL || model->type != HTS_DATA_MATRIX_ECC200)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  HtsHandleForceDestroy((HtsHandle*)handle_par->value.p);
  HtsHandleReleaseHandle((HtsHandle*)handle_par->value.p);
  if (handle_par->capacity == 0)
  {
    handle_par->value.p = NULL;
    if (handle_par->elem.p != NULL)
      ((Hcpar*)handle_par->elem.p)->par.h = NULL;
  }
  else if (handle_par->elem.p != NULL)
    ((void**)handle_par->elem.p)[0] = NULL;
}
