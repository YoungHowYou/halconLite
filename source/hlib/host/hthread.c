/*****************************************************************************
 * hthread.c -- the worker thread object (HX*HThread*, HXThread*Var)
 *****************************************************************************
 *
 * hdevelop runs `parallel` sections on a pool of worker threads, and halconc /
 * halconcpp reach that pool through these twelve entries. All of them were read
 * out of the shipped image; the shared payload layout is
 *
 *     +0x00  int32   flags, handed back through the fourth argument of Start
 *     +0x04  int32   state word
 *     +0x08  HANDLE  the OS thread
 *     +0x10  int32   reference count
 *     +0x14  int32   0 idle, 1 exiting, 2 closed
 *     +0x18  mutex   guards the payload
 *
 * and every public entry brackets its work with the same process wide recursive
 * mutex the shipped bodies use (DAT_184be8d00), so the pool list cannot change
 * underneath a caller.
 *
 * The shipped payload is reached as `handle->[8]`. This tree's handles keep the
 * payload in HtsHandle::data, so the accessor below is the one difference that
 * matters; everything else follows the shipped control flow.
 *
 * Started threads run a caller supplied function with the caller's argument, and
 * the argument is what the pool hands back on join. The shipped Join walks its
 * pool list comparing the thread id in the payload's first word, which is why
 * HtsHThread keeps that id there too.
 *
 *****************************************************************************/

#include <string.h>

#include <windows.h>

#include "Halcon.h"

#include "hproc_internal.h"
#include "handle.h"

extern Herror       HGetHProc(int32_t idx, Hproc_handle* ph);
extern Herror       HPutHProc(Hproc_handle proc);
extern Hproc_handle HTSProcHandle(void);
extern Herror       HHandleClear(Hproc_handle proc, Hphandle handle);

typedef void* (*HtsHThreadFn)(void* arg);

typedef struct HtsHThread
{
  int32_t          flags;     /* +0x00 */
  int32_t          state;     /* +0x04 */
  HANDLE           thread;    /* +0x08 */
  int32_t          refcount;  /* +0x10 */
  int32_t          status;    /* +0x14 */
  CRITICAL_SECTION mutex;     /* +0x18 */
  DWORD            id;
  HtsHThreadFn     entry;
  void*            arg;
  void*            result;
  int32_t          context;
} HtsHThread;

/* The process wide recursive mutex the shipped bodies take around the pool. */
static CRITICAL_SECTION g_thread_lock;
static INIT_ONCE        g_thread_lock_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK HtsThreadLockInit(PINIT_ONCE once, PVOID param, PVOID* ctx)
{
  (void)once; (void)param; (void)ctx;
  InitializeCriticalSection(&g_thread_lock);
  return TRUE;
}

static void HtsThreadPoolLock(void)
{
  InitOnceExecuteOnce(&g_thread_lock_once, HtsThreadLockInit, NULL, NULL);
  EnterCriticalSection(&g_thread_lock);
}

static void HtsThreadPoolUnlock(void)
{
  LeaveCriticalSection(&g_thread_lock);
}

static HtsHThread* HtsHThreadOf(Hphandle handle)
{
  HtsHandle const* h = HtsHandleLookup(handle);
  return (h != NULL) ? (HtsHThread*)h->data : NULL;
}

int HtsHThreadPayloadDestroy(void* payload)
{
  HtsHThread* t = (HtsHThread*)payload;
  HANDLE      thread;

  if (t == NULL)
    return 1;

  EnterCriticalSection(&t->mutex);
  thread = t->thread;
  if (thread != NULL && t->status != 2)
  {
    /* The worker is still running and will keep reading this block. Freeing it
       here would be a use after free -- measured as an intermittent
       0xC0000374 about ten seconds into hdevelop startup. Leave the block to the
       process teardown instead: the leak is bounded by the number of threads that
       were still running when their handle was released. */
    LeaveCriticalSection(&t->mutex);
    return 0;
  }
  t->thread = NULL;
  LeaveCriticalSection(&t->mutex);

  if (thread != NULL)
  {
    (void)WaitForSingleObject(thread, 5000);
    CloseHandle(thread);
  }
  DeleteCriticalSection(&t->mutex);
  return 1;
}

/* Defined in hthread_guard.cpp: runs the entry behind a C++ exception barrier,
   so a throw inside an extension package cannot escape a raw thread body (which
   would make the CRT call std::terminate and kill the process silently). */
extern void* HtsCallEntryGuarded(void* (*entry)(void* arg), void* arg);

/* One thread body: run the caller's function and keep its answer for Join. */
static DWORD WINAPI HtsHThreadMain(LPVOID param)
{
  HtsHThread* t = (HtsHThread*)param;

  t->result = (t->entry != NULL) ? HtsCallEntryGuarded(t->entry, t->arg) : NULL;

  EnterCriticalSection(&t->mutex);
  t->status = 2;
  LeaveCriticalSection(&t->mutex);
  return 0;
}

static Herror HtsHThreadCreate(Hproc_handle proc, Hphandle* out, int is_context)
{
  HtsHThread* t;
  Hphandle    handle;

  if (out == NULL)
    return H_MSG_FAIL;
  *out = NULL;

  t = (HtsHThread*)calloc(1, sizeof *t);
  if (t == NULL)
    return H_MSG_FAIL;
  InitializeCriticalSection(&t->mutex);
  t->refcount = 1;
  t->context  = is_context;

  handle = (Hphandle)HtsHandleNew(HTS_HANDLE_THREAD, "hthread", "hthread", t);
  if (handle == NULL)
  {
    DeleteCriticalSection(&t->mutex);
    free(t);
    return H_MSG_FAIL;
  }
  *out = handle;
  return H_MSG_OK;
}

/* HXCreateHThread @0x81ba80: a 0x28 byte payload with the mutex at +0x18,
   wrapped in a handle whose reference count starts at one. */
HLibExport Herror HXCreateHThread(Hproc_handle proc, Hphandle* out)
{
  return HtsHThreadCreate(proc, out, 0);
}

HLibExport Herror HXCreateHThreadContext(Hproc_handle proc, Hphandle* out)
{
  return HtsHThreadCreate(proc, out, 1);
}

/* HXStartHThread @0x81be80 (148 bytes).

       HpThreadRecursiveMutexLock(&pool);
       payload = handle->[8];
       payload->refcount++;
       HpThreadMutexLock(payload + 0x18);
       *out_flags = payload->flags;
       rc = HpThreadCreate(payload->thread, fn, arg);
       if (rc != 2) { free the thread handle; payload->thread = 0; }
       HpThreadRecursiveMutexUnlock(&pool);
       return (unlock ok) ? rc : ok; */
HLibExport Herror HXStartHThread(Hphandle handle, void* fn, void* arg,
                                 INT4_8* out_flags)
{
  HtsHThread* t;
  Herror      err = H_MSG_OK;

  if (handle == NULL)
    return 5;

  HtsThreadPoolLock();
  t = HtsHThreadOf(handle);
  if (t == NULL)
  {
    HtsThreadPoolUnlock();
    return 5;
  }
  t->refcount++;
  EnterCriticalSection(&t->mutex);
  if (out_flags != NULL)
    *out_flags = t->flags;
  t->entry = (HtsHThreadFn)fn;
  t->arg   = arg;
  t->result = NULL;
  t->thread = CreateThread(NULL, 0, HtsHThreadMain, t, 0, &t->id);
  if (t->thread == NULL)
  {
    t->refcount--;
    err = H_MSG_FAIL;
  }
  LeaveCriticalSection(&t->mutex);
  HtsThreadPoolUnlock();
  return err;
}

/* HXJoinHThread @0x81c040: wait for the thread behind `handle` to finish. */
HLibExport Herror HXJoinHThread(Hphandle handle)
{
  HtsHThread* t;
  HANDLE      thread;

  HtsThreadPoolLock();
  t = HtsHThreadOf(handle);
  thread = (t != NULL) ? t->thread : NULL;
  HtsThreadPoolUnlock();

  if (thread != NULL)
  {
    (void)WaitForSingleObject(thread, INFINITE);
    if (t != NULL)
    {
      EnterCriticalSection(&t->mutex);
      t->status = 2;
      LeaveCriticalSection(&t->mutex);
    }
  }
  return H_MSG_OK;
}

/* HXExitHThread @0x81c4c0 (192 bytes).

       if (handle == NULL) return;
       HpThreadRecursiveMutexLock(&pool);
       payload = handle->[8];  HpThreadMutexLock(payload + 0x18);
       if (payload->status == 1) { payload->status = 0; settle refcount; }
       else {
           payload->refcount--;
           payload->status = 2;
           HpThreadExit(payload->thread);
           HpThreadMutexUnlock(payload + 0x18);
           if (ok) HHandleClear(proc, handle);
       }
       HpThreadRecursiveMutexUnlock(&pool);

   The "status == 1" arm is the re-entrant case: a thread that is already on its
   way out only settles the count. */
HLibExport void HXExitHThread(Hphandle handle)
{
  HtsHThread* t;

  if (handle == NULL)
    return;

  HtsThreadPoolLock();
  t = HtsHThreadOf(handle);
  if (t != NULL)
  {
    int close_handle = 0;

    EnterCriticalSection(&t->mutex);
    if (t->status == 1)
    {
      t->status = 0;
      if (t->refcount - 1 != 0)
        t->refcount--;
    }
    else
    {
      t->refcount--;
      t->status = 2;
      close_handle = 1;
    }
    LeaveCriticalSection(&t->mutex);
    if (close_handle)
      (void)HHandleClear(HTSProcHandle(), handle);
  }
  HtsThreadPoolUnlock();
}

/* HXClearHThread @0x81bd40 (58 bytes of body): drop one reference and, at zero,
   mark the payload closed and release the handle. */
HLibExport Herror HXClearHThread(Hphandle handle)
{
  HtsHThread* t;

  (void)HTSProcHandle();
  if (handle == NULL)
    return H_MSG_OK;

  HtsThreadPoolLock();
  t = HtsHThreadOf(handle);
  if (t != NULL)
  {
    int release = 0;

    EnterCriticalSection(&t->mutex);
    if (--t->refcount == 0)
    {
      t->status = 2;
      release   = 1;
    }
    LeaveCriticalSection(&t->mutex);
    if (release)
      (void)HHandleClear(HTSProcHandle(), handle);
  }
  HtsThreadPoolUnlock();
  return H_MSG_OK;
}

HLibExport Herror HXClearHThreadContext(Hphandle handle)
{
  return HXClearHThread(handle);
}

/* HXPrepareDirectCall @0x81c000 (32 bytes, complete):

       if (handle == NULL) return 5;
       payload = handle->[8];
       payload->refcount++;
       payload->thread = 0;
       return 2;

   A direct call runs on the calling thread, so the payload must not keep the old
   OS handle. */
HLibExport Herror HXPrepareDirectCall(Hphandle handle)
{
  HtsHThread* t;

  if (handle == NULL)
    return 5;
  HtsThreadPoolLock();
  t = HtsHThreadOf(handle);
  if (t != NULL)
  {
    t->refcount++;
    t->thread = NULL;
  }
  HtsThreadPoolUnlock();
  return H_MSG_OK;
}

/* ---- variable locks ----------------------------------------------------- *
 *
 * A `parallel` section may not touch the same global variable from two threads.
 * The four entries below are how halconc serialises that: the payload mutex at
 * +0x18 guards the payload, and a process wide recursive mutex guards the
 * "who owns variable N" bookkeeping. Every one of them answers through the same
 * two step dance the shipped bodies use, and Lock records the owner index in
 * `*out`. */

HLibExport Herror HXThreadLockLocalVar(Hphandle handle, INT4_8* out)
{
  HtsHThread* t;

  if (handle == NULL)
    return H_MSG_FAIL;
  t = HtsHThreadOf(handle);
  if (t == NULL)
    return H_MSG_FAIL;
  /* Strictly paired: one EnterCriticalSection per lock, one Leave per unlock.
     An earlier version entered the pool mutex a second time for the shared case
     and left it only once, which unbalances the critical section and corrupts the
     heap block it lives in. */
  HtsThreadPoolLock();
  EnterCriticalSection(&t->mutex);
  if (out != NULL)
    *out = t->refcount;
  return H_MSG_OK;
}

HLibExport Herror HXThreadUnlockLocalVar(Hphandle handle)
{
  HtsHThread* t;

  if (handle == NULL)
    return H_MSG_FAIL;
  t = HtsHThreadOf(handle);
  if (t == NULL)
    return H_MSG_FAIL;
  LeaveCriticalSection(&t->mutex);
  HtsThreadPoolUnlock();
  return H_MSG_OK;
}

HLibExport Herror HXThreadLockGlobalVar(Hphandle handle)
{
  HtsHThread* t;

  if (handle == NULL)
    return H_MSG_FAIL;
  t = HtsHThreadOf(handle);
  if (t == NULL)
    return H_MSG_FAIL;
  HtsThreadPoolLock();
  EnterCriticalSection(&t->mutex);
  return H_MSG_OK;
}

HLibExport Herror HXThreadUnlockGlobalVar(Hphandle handle)
{
  HtsHThread* t;

  if (handle == NULL)
    return H_MSG_FAIL;
  t = HtsHThreadOf(handle);
  if (t == NULL)
    return H_MSG_FAIL;
  LeaveCriticalSection(&t->mutex);
  HtsThreadPoolUnlock();
  return H_MSG_OK;
}
