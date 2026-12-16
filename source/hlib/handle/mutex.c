#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <string.h>

#include "Halcon.h"
#include "handle.h"
#include "hproc_internal.h"
#include "tuple_op.h"

extern Herror HHandleClear(Hproc_handle proc, Hphandle handle);

typedef struct
{
  CRITICAL_SECTION lock;
  DWORD owner;
  LONG depth;
} HtsMutexPayload;

static Herror HtsMutexDestroy(Hproc_handle ph, void* data)
{
  HtsMutexPayload* payload = (HtsMutexPayload*)data;
  if (payload != NULL)
  {
    DeleteCriticalSection(&payload->lock);
    (void)HFree(ph, payload);
  }
  return H_MSG_OK;
}

static const HHandleInfo g_mutex_type =
    HANDLE_INFO_INITIALIZER_NOSER(0x4d555458, "mutex", HtsMutexDestroy, NULL, NULL);

Herror HtsCreateMutex(Hproc_handle ph)
{
  Hcpar name;
  Hcpar value;
  HtsMutexPayload* payload = NULL;
  void** handle_data = NULL;
  Herror err;
  DWORD spin = 0;

  HAllocStringMem(ph, 64);
  HGetSPar(ph, 1, STRING_PAR, &name, 1);
  HGetSPar(ph, 2, STRING_PAR, &value, 1);
  if (_stricmp(name.par.s, "type") == 0)
  {
    if (_stricmp(value.par.s, "spin") == 0)
      spin = 4000;
    else if (_stricmp(value.par.s, "sleep") != 0 &&
             _stricmp(value.par.s, "recursive") != 0)
      return 1302;
  }
  err = HAlloc(ph, sizeof(HtsMutexPayload), &payload);
  if (err != H_MSG_OK)
    return err;
  memset(payload, 0, sizeof(*payload));
  if (!InitializeCriticalSectionAndSpinCount(&payload->lock, spin))
  {
    (void)HFree(ph, payload);
    return H_MSG_FAIL;
  }
  err = HAllocOutputHandle(ph, 1, &handle_data, &g_mutex_type);
  if (err != H_MSG_OK)
  {
    DeleteCriticalSection(&payload->lock);
    (void)HFree(ph, payload);
    return err;
  }
  *handle_data = payload;
  return H_MSG_OK;
}

static HtsMutexPayload* HtsMutexArg(Hproc_handle ph, Hphandle* ref)
{
  HtsMutexPayload* payload = NULL;
  HProcParam* slot = HtsInCtrl(ph, 0);
  if (slot == NULL || slot->num != 1)
    return NULL;
  if (slot->type == HPROC_PARAM_TYPE_HANDLE)
    *ref = *(Hphandle*)slot->elem.p;
  else if (slot->type == HPROC_PARAM_TYPE_MIXED)
    *ref = ((Hcpar*)slot->elem.p)[0].par.h;
  else
    return NULL;
  if (HPGetPElemH(ph, 1, &g_mutex_type, 1, (void**)&payload, NULL, false) !=
      H_MSG_OK)
    return NULL;
  return payload;
}

Herror HtsLockMutex(Hproc_handle ph)
{
  Hphandle ref = NULL;
  HtsMutexPayload* payload = HtsMutexArg(ph, &ref);
  if (payload == NULL)
    return 1302;
  EnterCriticalSection(&payload->lock);
  payload->owner = GetCurrentThreadId();
  payload->depth++;
  return H_MSG_OK;
}

Herror HtsTryLockMutex(Hproc_handle ph)
{
  Hphandle ref = NULL;
  HtsMutexPayload* payload = HtsMutexArg(ph, &ref);
  INT4_8 result;
  BOOL acquired;
  if (payload == NULL)
    return 1302;
  acquired = TryEnterCriticalSection(&payload->lock);
  result = acquired ? 0 : 1;
  if (acquired)
  {
    payload->owner = GetCurrentThreadId();
    payload->depth++;
  }
  return HtsOutLongs(ph, 0, &result, 1);
}

Herror HtsUnlockMutex(Hproc_handle ph)
{
  Hphandle ref = NULL;
  HtsMutexPayload* payload = HtsMutexArg(ph, &ref);
  if (payload == NULL)
    return 1302;
  if (payload->depth > 0)
    payload->depth--;
  if (payload->depth == 0)
    payload->owner = 0;
  LeaveCriticalSection(&payload->lock);
  return H_MSG_OK;
}

Herror HtsClearMutex(Hproc_handle ph)
{
  Hphandle ref = NULL;
  HtsMutexPayload* payload = HtsMutexArg(ph, &ref);
  if (payload == NULL)
    return 1302;
  return HHandleClear(ph, ref);
}

void HtsOpCreateMutex(Hproc_handle ph) { HProcFail(ph, HtsCreateMutex(ph)); }
void HtsOpLockMutex(Hproc_handle ph) { HProcFail(ph, HtsLockMutex(ph)); }
void HtsOpTryLockMutex(Hproc_handle ph) { HProcFail(ph, HtsTryLockMutex(ph)); }
void HtsOpUnlockMutex(Hproc_handle ph) { HProcFail(ph, HtsUnlockMutex(ph)); }
void HtsOpClearMutex(Hproc_handle ph) { HProcFail(ph, HtsClearMutex(ph)); }
