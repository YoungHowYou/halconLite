#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#include <windows.h>

#include "objparam.h"
#include "tuple_op.h"
#include "window_thread.h"

typedef struct HtsWindowRequest
{
  Hproc_handle             proc;
  HtsWindowThreadFn        fn;
  HtsWindowThreadDestroyFn destroy;
  void*                    data;
  HANDLE                   done;
  struct HtsWindowRequest* next;
} HtsWindowRequest;

static CRITICAL_SECTION g_lock;
static INIT_ONCE        g_lock_once = INIT_ONCE_STATIC_INIT;
static HANDLE           g_thread;
static HANDLE           g_wake;
static HANDLE           g_ready;
static DWORD            g_tid;
static unsigned long    g_window_count;
static unsigned long    g_pending_count;
static bool             g_stop_requested;
static HtsWindowRequest* g_head;
static HtsWindowRequest* g_tail;

static BOOL CALLBACK HtsWindowThreadLockInit(PINIT_ONCE once, PVOID param,
                                             PVOID* ctx)
{
  (void)once;
  (void)param;
  (void)ctx;
  InitializeCriticalSection(&g_lock);
  return TRUE;
}

static void HtsWindowThreadLock(void)
{
  InitOnceExecuteOnce(&g_lock_once, HtsWindowThreadLockInit, NULL, NULL);
  EnterCriticalSection(&g_lock);
}

static void HtsWindowThreadRequestStopIfIdleLocked(void)
{
  if (g_thread != NULL && g_window_count == 0 && g_pending_count == 0)
  {
    g_stop_requested = true;
    SetEvent(g_wake);
  }
}

static void HtsWindowThreadFinish(void)
{
  HtsWindowThreadLock();
  g_tid = 0;
  if (g_thread != NULL)
  {
    CloseHandle(g_thread);
    g_thread = NULL;
  }
  if (g_wake != NULL)
  {
    CloseHandle(g_wake);
    g_wake = NULL;
  }
  if (g_ready != NULL)
  {
    CloseHandle(g_ready);
    g_ready = NULL;
  }
  g_window_count = 0;
  g_pending_count = 0;
  g_stop_requested = false;
  LeaveCriticalSection(&g_lock);
}

static DWORD WINAPI HtsWindowThreadMain(void* unused)
{
  (void)unused;
  g_tid = GetCurrentThreadId();
  SetEvent(g_ready);
  for (;;)
  {
    HtsWindowRequest* req;
    MSG               msg;
    bool              stop;

    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
    {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    HtsWindowThreadLock();
    req = g_head;
    if (req != NULL)
    {
      g_head = req->next;
      if (g_head == NULL)
        g_tail = NULL;
    }
    stop = g_stop_requested;
    LeaveCriticalSection(&g_lock);
    if (stop)
    {
      HtsWindowThreadFinish();
      return 0;
    }
    if (req != NULL)
    {
      if (req->fn != NULL)
        req->fn(req->proc);
      else if (req->destroy != NULL)
        req->destroy(req->data);
      SetEvent(req->done);
      continue;
    }
    (void)MsgWaitForMultipleObjects(1, &g_wake, FALSE, INFINITE, QS_ALLINPUT);
  }
}

static void HtsWindowThreadWait(HANDLE thread)
{
  HANDLE copy = NULL;

  if (thread == NULL)
    return;
  if (DuplicateHandle(GetCurrentProcess(), thread, GetCurrentProcess(), &copy, 0,
                      FALSE, DUPLICATE_SAME_ACCESS))
  {
    WaitForSingleObject(copy, INFINITE);
    CloseHandle(copy);
  }
}

static void HtsWindowThreadReap(void)
{
  HANDLE thread = NULL;

  HtsWindowThreadLock();
  if (g_stop_requested && g_thread != NULL)
    thread = g_thread;
  LeaveCriticalSection(&g_lock);
  if (GetCurrentThreadId() != g_tid)
    HtsWindowThreadWait(thread);
}

static bool HtsWindowThreadStart(bool opening)
{
  bool created = false;
  bool started;

  HtsWindowThreadReap();
  HtsWindowThreadLock();
  if (g_thread == NULL)
  {
    g_window_count = 0;
    g_pending_count = 0;
    g_stop_requested = false;
    if (g_wake == NULL)
      g_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (g_ready == NULL)
      g_ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (g_wake != NULL && g_ready != NULL)
    {
      g_thread = CreateThread(NULL, 0, HtsWindowThreadMain, NULL, 0, NULL);
      created = g_thread != NULL;
    }
  }
  if (opening && g_thread != NULL)
    g_pending_count++;
  started = g_thread != NULL;
  LeaveCriticalSection(&g_lock);
  if (created)
    WaitForSingleObject(g_ready, INFINITE);
  return started;
}

static void HtsWindowThreadOpenFinished(void)
{
  HANDLE thread = NULL;

  HtsWindowThreadLock();
  if (g_pending_count > 0)
    g_pending_count--;
  HtsWindowThreadRequestStopIfIdleLocked();
  if (g_stop_requested && g_thread != NULL && GetCurrentThreadId() != g_tid)
    thread = g_thread;
  LeaveCriticalSection(&g_lock);
  if (thread != NULL)
    HtsWindowThreadWait(thread);
}

void HtsWindowThreadWindowOpened(HtsWindow* w)
{
  HtsWindowThreadLock();
  if (w != NULL && g_thread != NULL && w->owner_thread == g_tid &&
      GetCurrentThreadId() == g_tid)
    g_window_count++;
  LeaveCriticalSection(&g_lock);
}

static void HtsWindowThreadWindowClosed(unsigned long owner_thread)
{
  HANDLE thread = NULL;

  HtsWindowThreadLock();
  if (owner_thread == g_tid && g_window_count > 0)
    g_window_count--;
  HtsWindowThreadRequestStopIfIdleLocked();
  if (g_stop_requested && g_thread != NULL && GetCurrentThreadId() != g_tid)
    thread = g_thread;
  LeaveCriticalSection(&g_lock);
  if (thread != NULL)
    HtsWindowThreadWait(thread);
}

static void HtsWindowThreadQueue(HtsWindowRequest* req)
{
  req->done = CreateEventW(NULL, TRUE, FALSE, NULL);
  if (req->done == NULL)
  {
    if (req->fn != NULL)
      req->fn(req->proc);
    else if (req->destroy != NULL)
      req->destroy(req->data);
    return;
  }
  HtsWindowThreadLock();
  req->next = NULL;
  if (g_tail != NULL)
    g_tail->next = req;
  else
    g_head = req;
  g_tail = req;
  SetEvent(g_wake);
  LeaveCriticalSection(&g_lock);
  WaitForSingleObject(req->done, INFINITE);
  CloseHandle(req->done);
}

static bool HtsWindowThreadIsInteractive(int opid)
{
  switch (opid)
  {
    case 1283:
    case 1321:
    case 1322:
    case 1323:
    case 1324:
    case 1325:
    case 2082:
    case 2083:
    case 2084:
    case 2085:
      return true;
    default:
      return false;
  }
}

static bool HtsWindowThreadIsWindowOperator(int opid)
{
  switch (opid)
  {
    case 74:
    case 1174:
    case 1178:
    case 1181:
    case 1182:
    case 1183:
    case 1184:
    case 1187:
    case 1188:
    case 1190:
    case 1192:
    case 1197:
    case 1198:
    case 1199:
    case 1202:
    case 1203:
    case 1221:
    case 1222:
    case 1224:
    case 1227:
    case 1228:
    case 1229:
    case 1230:
    case 1231:
    case 1235:
    case 1237:
    case 1238:
    case 1239:
    case 1240:
    case 1243:
    case 1244:
    case 1245:
    case 1246:
    case 1247:
    case 1250:
    case 1262:
    case 1264:
    case 1266:
    case 1267:
    case 1268:
    case 1273:
    case 1274:
    case 1276:
    case 1281:
    case 1289:
    case 1290:
    case 2043:
    case 2044:
    case 2049:
    case 2064:
    case 2089:
    case 2171:
    case 2173:
      return true;
    default:
      return false;
  }
}

static bool HtsWindowThreadSlotIsHandle(HProcParam const* slot)
{
  return slot != NULL &&
         (slot->type == HPROC_PARAM_TYPE_HANDLE ||
          slot->type == HPROC_PARAM_TYPE_MIXED);
}

static HtsWindow* HtsWindowThreadWindowOf(Hproc_handle proc, int par)
{
  if (!HtsWindowThreadSlotIsHandle(HtsInCtrl(proc, par)))
    return NULL;
  return HtsWindowOf(proc, par);
}

static bool HtsWindowThreadSlotHasHandle(HProcParam const* slot)
{
  if (slot == NULL || slot->num < 1)
    return false;
  if (slot->type == HPROC_PARAM_TYPE_HANDLE)
  {
    if (slot->capacity == 0)
      return slot->value.p != NULL;
    return slot->elem.p != NULL && ((void**)slot->elem.p)[0] != NULL;
  }
  if (slot->type == HPROC_PARAM_TYPE_MIXED && slot->elem.p != NULL)
  {
    Hcpar const* elem = (Hcpar const*)slot->elem.p;

    return elem[0].type == HPROC_PARAM_TYPE_HANDLE && elem[0].par.h != NULL;
  }
  return false;
}

static bool HtsWindowThreadOpenInline(Hproc_handle proc)
{
  HProcParam* father = HtsInCtrl(proc, 4);
  HtsWindow*  parent;

  if (HtsWindowThreadSlotIsHandle(father))
  {
    if (!HtsWindowThreadSlotHasHandle(father))
      return false;
    parent = HtsWindowThreadWindowOf(proc, 4);
    if (parent != NULL)
      return parent->owner_thread != g_tid;
    return true;
  }
  if (father == NULL || father->num != 1)
    return true;
  if (father->type == HPROC_PARAM_TYPE_LONG)
    return father->value.l != 0;
  if (father->type == HPROC_PARAM_TYPE_DOUBLE)
    return father->value.d != 0.0;
  if (father->type == HPROC_PARAM_TYPE_STRING)
  {
    char const* name = HtsElemString(father, 0);

    if (name != NULL && strcmp(name, "root") == 0)
      return false;
  }
  return true;
}

void HtsWindowThreadInvoke(Hproc_handle proc, int opid, HtsWindowThreadFn fn)
{
  HtsWindow* w;
  bool       opening = opid == 1178;

  if (fn == NULL)
    return;
  if (!HtsWindowThreadIsWindowOperator(opid) ||
      HtsWindowThreadIsInteractive(opid) || !HtsSystemUseWindowThread() ||
      GetCurrentThreadId() == g_tid)
  {
    fn(proc);
    return;
  }
  if (opening)
  {
    if (HtsWindowThreadOpenInline(proc))
    {
      fn(proc);
      return;
    }
  }
  else
  {
    w = HtsWindowThreadWindowOf(proc, 0);
    if (w == NULL || w->owner_thread != g_tid)
    {
      fn(proc);
      return;
    }
  }
  if (!HtsWindowThreadStart(opening) || GetCurrentThreadId() == g_tid)
  {
    fn(proc);
    if (opening)
      HtsWindowThreadOpenFinished();
    return;
  }
  {
    HtsWindowRequest req;

    req.proc = proc;
    req.fn = fn;
    req.destroy = NULL;
    req.data = NULL;
    req.done = NULL;
    req.next = NULL;
    HtsWindowThreadQueue(&req);
  }
  if (opening)
    HtsWindowThreadOpenFinished();
}

void HtsWindowThreadDestroy(HtsWindow* w, HtsWindowThreadDestroyFn fn)
{
  HtsWindowRequest req;
  unsigned long    owner_thread;

  if (w == NULL || fn == NULL)
    return;
  owner_thread = w->owner_thread;
  if (owner_thread != g_tid || GetCurrentThreadId() == g_tid ||
      !HtsWindowThreadStart(false))
    fn(w);
  else
  {
    req.proc = NULL;
    req.fn = NULL;
    req.destroy = fn;
    req.data = w;
    req.done = NULL;
    req.next = NULL;
    HtsWindowThreadQueue(&req);
  }
  HtsWindowThreadWindowClosed(owner_thread);
}
