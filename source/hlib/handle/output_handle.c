#include <stdlib.h>
#include <string.h>

#include "Halcon.h"

#include "handle.h"
#include "hproc_internal.h"
#include "hlib/HAlloc.h"

extern Herror HctSetArrayFromCopy(Hproc_handle proc, HProcParam* dst,
                                  int srcType, void const* srcElem,
                                  INT4_8 srcNum, int mode);
extern Herror HctFreeArray(Hproc_handle proc, HProcParam* t);
extern Herror HctSetH(Hproc_handle proc, HProcParam* t, INT4_8 idx,
                      void* value, Herror* err);

static HProcParam* HtsOutputHandleSlot(Hproc_handle ph, int par)
{
  HProcInstance* inst = (HProcInstance*)ph;
  HProcParam* slot;
  HProcParam** slots;
  if (inst == NULL || inst->ctx == NULL || par < 1 || par > HPROC_MAX_CTRL_PAR)
    return NULL;
  slots = (HProcParam**)*(void**)((unsigned char*)inst->ctx + HPROC_CTX_OUT_CTRL_BASE);
  slot = slots != NULL ? slots[par - 1] : NULL;
  if (slot == NULL)
  {
    slot = (HProcParam*)((unsigned char*)inst->ctx + HPROC_CTX_OUT_PARAM +
                         (size_t)(par - 1) * HPROC_PARAM_SIZE);
    if (slots != NULL)
      slots[par - 1] = slot;
  }
  if (slot->elem.p == NULL)
    slot->elem.p = slot;
  return slot;
}

static HProcParam* HtsInputHandleSlot(Hproc_handle ph, int par)
{
  HProcInstance* inst = (HProcInstance*)ph;
  HProcParam** slots;
  if (inst == NULL || inst->ctx == NULL || par < 1 || par > HPROC_MAX_CTRL_PAR)
    return NULL;
  slots = (HProcParam**)*(void**)((unsigned char*)inst->ctx + HPROC_CTX_IN_CTRL_BASE);
  return slots != NULL ? slots[par - 1] : NULL;
}

Herror HXAllocOutputHandle(Hproc_handle ph, int parnr, void*** elem,
                           const HHandleInfo* type)
{
  HProcParam* slot;
  Hphandle ref = NULL;
  Herror err;
  if (elem == NULL)
    return H_MSG_FAIL;
  *elem = NULL;
  slot = HtsOutputHandleSlot(ph, parnr);
  if (slot == NULL)
    return 7000;
  err = HAllocHandleRef(ph, &ref, type, 0);
  if (err != H_MSG_OK)
    return err;
  /* The shipped HXAllocOutputHandle writes the slot with HctSetArrayFromCopy
     (type 0x10 = handle) rather than with HctSetH: the output slot starts out
     uninitialised, and growing it element-wise left the interpreter reading an
     empty tuple -- extension-package operators such as semseg_load_model then
     answered with an empty handle. */
  err = HctSetArrayFromCopy(ph, slot, 0x10, &ref, 1, 4);
  if (err != H_MSG_OK)
  {
    (void)HFreeHandleRef(ph, ref);
    return err;
  }
  *elem = (void**)((unsigned char*)ref + 0x08);
  return H_MSG_OK;
}

Herror HAllocOutputHandles(Hproc_handle ph, int parnr, Hphandle** elem,
                           INT4_8 num, const HHandleInfo* type)
{
  HProcParam* slot;
  Hphandle* refs;
  INT4_8 i;
  Herror err;
  if (elem == NULL || num < 0)
    return num < 0 ? 7001 : H_MSG_FAIL;
  *elem = NULL;
  slot = HtsOutputHandleSlot(ph, parnr);
  if (slot == NULL)
    return 7000;
  if (num == 0)
    return HctFreeArray(ph, slot);
  refs = (Hphandle*)calloc((size_t)num, sizeof(Hphandle));
  if (refs == NULL)
    return H_MSG_FAIL;
  for (i = 0; i < num; i++)
  {
    err = HAllocHandleRef(ph, &refs[i], type, 0);
    if (err != H_MSG_OK)
    {
      while (i > 0)
        (void)HFreeHandleRef(ph, refs[--i]);
      free(refs);
      return err;
    }
  }
  err = HctSetArrayFromCopy(ph, slot, HPROC_PARAM_TYPE_HANDLE, refs, num, 4);
  if (err != H_MSG_OK)
  {
    for (i = 0; i < num; i++)
      (void)HFreeHandleRef(ph, refs[i]);
    free(refs);
    return err;
  }
  free(refs);
  *elem = (Hphandle*)slot->elem.p;
  return H_MSG_OK;
}

static Herror HtsBorrowHandleData(Hphandle ref, const HHandleInfo* expected,
                                  void** data)
{
  Herror err = HHandleCheckType(ref, expected);
  if (err != H_MSG_OK)
    return err;
  *data = ((HtsHandle*)ref)->data;
  return H_MSG_OK;
}

Herror HPGetPElemH(Hproc_handle ph, int par, const HHandleInfo* expected_type,
                   INT4_8 expected_num, void** elem, INT4_8* num, bool alloc)
{
  HProcParam* slot = HtsInputHandleSlot(ph, par);
  void** out = elem;
  INT4_8 i;
  if (slot == NULL)
    return 7000;
  if (expected_num >= 0 && expected_num != slot->num)
    return par + 0x578;
  if (num != NULL)
    *num = slot->num;
  if (alloc)
  {
    Herror err = HXAllocTmp(ph, &out, (size_t)slot->num * sizeof(void*),
                            "../../source/hlib/base/CORE1.c", 0x566);
    if (err != H_MSG_OK)
      return err;
    *elem = out;
  }
  if (slot->type == HPROC_PARAM_TYPE_HANDLE)
  {
    Hphandle* refs = (Hphandle*)slot->elem.p;
    for (i = 0; i < slot->num; i++)
    {
      Herror err = HtsBorrowHandleData(refs[i], expected_type, &out[i]);
      if (err != H_MSG_OK)
        return err;
    }
    return H_MSG_OK;
  }
  if (slot->type == HPROC_PARAM_TYPE_MIXED)
  {
    Hcpar* values = (Hcpar*)slot->elem.p;
    for (i = 0; i < slot->num; i++)
    {
      Herror err;
      if (values[i].type != HANDLE_PAR)
        return par + 0x4b0;
      err = HtsBorrowHandleData(values[i].par.h, expected_type, &out[i]);
      if (err != H_MSG_OK)
        return err;
    }
    return H_MSG_OK;
  }
  if (slot->type == 0 && slot->num == 0)
    return H_MSG_OK;
  return par + 0x4b0;
}
