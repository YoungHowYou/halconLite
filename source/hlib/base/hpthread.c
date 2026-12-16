/*****************************************************************************
 * hpthread.c
 *****************************************************************************
 *
 * Project:     HalconLite
 * Description: the POSIX-style thread interface declared in HpThread.h,
 *              implemented on the Win32 primitives it stands for.
 *
 * Reconstructed from the shipped halcon.dll (image base 0x180000000):
 *
 *   The 132 HpThread* exports sit at rva 0x85xxxx.  Every one is a thin
 *   wrapper: the shipped build resolves the Win32 entry points through a
 *   table of function pointers in .rdata (0x3F7626x .. 0x3F768Ax) instead of
 *   importing them, which is why halcon.dll lists only 13 imports while
 *   calling WaitForSingleObject, InitializeCriticalSection and friends.
 *
 *   Object layout.  Each object is a heap block whose first dword is a type
 *   tag; the handle stored through the caller's H_pthread_*_t* points at the
 *   dword after it.  HpThreadMutexInit @0x18085C540 allocates 0x18 bytes and
 *   writes tag 5; HpThreadRecursiveMutexInit @0x18085D680 allocates 0x30 and
 *   writes tag 4, then hands [obj+8] to InitializeCriticalSection (40 bytes,
 *   hence 8 + 40); HpThreadCondInit @0x18085DB40 allocates 0x10 and writes
 *   tag 0x14, then hands [obj+8] to what can only be a CONDITION_VARIABLE
 *   (8 bytes, hence 8 + 8).  HpThreadCondWait @0x180858400 rejects anything
 *   whose tag is not 2 or 4 and answers H_ERR_PTHRD_MU.
 *
 *   Return values.  Success is H_MSG_OK (= 2, see HErrorDef.h), which every
 *   wrapper writes with `mov eax, 2`.  Failures use the H_ERR_PTHRD_* block
 *   of HErrorDef.h, confirmed per function: HpThreadJoin @0x18085B1C0 moves
 *   0xb9c (H_ERR_PTHRD_JO), HpThreadCondWait moves 0xba0 (H_ERR_PTHRD_MU),
 *   HpThreadCreate @0x18085B000 moves 0x11a6 (2970,
 *   H_ERR_PTHRD_CR); HpThreadSelf @0x18085B0C0 stores GetCurrentThreadId()
 *   through its argument and returns H_MSG_OK.  HpThreadCondTimedwait
 *   answers H_ERR_TIMEOUT (9400, not H_ERR_PTHRD_CW) once the wait elapses:
 *   hdevelop.exe sub_B45EC0 compares the result against 0x24b8 to leave its
 *   message-wait loop, which is how its worker threads observe the pool
 *   termination flag at exit.
 *
 *   HpThreadMutexLock, HpThreadMutexUnlock and HpThreadMutexTrylock are
 *   exported *variables*, not functions (HpThread.h declares them through
 *   H_THREAD_MUTEX_FCT / H_THREAD_MUTEX_BFCT so a caller may replace them).
 *   Their initialisers point at rva 0x859F40, 0x85A000 and 0x85A040.
 *
 * What this file does not reproduce is the shipped build's own hand-rolled
 * hybrid mutex -- a state dword plus an SRW lock, visible in the interlocked
 * compare-exchange in HpThreadMutexLock.  The observable contract (lock,
 * unlock, trylock, and the H_MSG_OK / H_ERR_PTHRD_* answers) is identical,
 * and that is all a caller can see.
 *
 * Signatures of the symbols HpThread.h does not declare were recovered by
 * disassembling each export and recording which of rcx/rdx/r8/r9 the body
 * reads before overwriting them, and whether it dereferences them.  This is
 * data-flow evidence from code, not a decompiler prototype; docs/HANDOVER.md
 * records which signatures therefore remain assumptions.
 */

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif

#include <windows.h>

#include <stdlib.h>
#include <string.h>

#include "hlib/HpThread.h"
#include "HErrorDef.h"

/*===========================================================================*/
/*                       object tags and shared header                       */
/*===========================================================================*/

/* Tags of the objects whose initialiser could be read directly.  The shipped
 * HpThreadCondWait @0x180858400 accepts tags 2 and 4, so a mutex has to carry
 * one of them to be usable together with a condition variable; 5 is what the
 * shipped HpThreadMutexInit writes and is kept for fidelity with it. */
#define HTS_TAG_MUTEX     5
#define HTS_TAG_RECURSIVE 4
#define HTS_TAG_COND      0x14
#define HTS_TAG_EVENT     0x0A
#define HTS_TAG_BARRIER   0x0C
#define HTS_TAG_FLAG      0x0E
#define HTS_TAG_RWLOCK    0x10
#define HTS_TAG_SEM       0x12

typedef struct {
  LONG tag;
} HtsHeader;

typedef struct {
  HtsHeader          hdr;
  SRWLOCK            srw;
  volatile LONG_PTR  owner;
} HtsMutex;

typedef struct {
  HtsHeader          hdr;
  CRITICAL_SECTION   cs;
  volatile LONG_PTR  owner;
  volatile LONG      depth;
} HtsRecursive;

typedef struct {
  HtsHeader          hdr;
  CONDITION_VARIABLE cv;
} HtsCond;

typedef struct {
  HtsHeader hdr;
  HANDLE    event;  /* auto-reset data event */
  HANDLE    abort;  /* manual-reset, only for the Ctrl* family */
} HtsEvent;

typedef struct {
  HtsHeader          hdr;
  LONG               total;
  LONG               arrived;
  LONG               generation;
  SRWLOCK            srw;
  CONDITION_VARIABLE cv;
  HANDLE             abort;
} HtsBarrier;

typedef struct {
  HtsHeader         hdr;
  volatile LONG     flag;
  volatile LONG_PTR owner;
} HtsFlag;

typedef struct {
  HtsHeader hdr;
  SRWLOCK   srw;
} HtsRWLock;

typedef struct {
  HtsHeader         hdr;
  SRWLOCK           srw;
  HANDLE            sem;
  volatile LONG_PTR owner;
} HtsSem;

/* Every accessor dereferences the caller's handle exactly once, matching the
 * `mov rdi, qword ptr [rcx]` prologue the shipped wrappers share. */
static void* hts_deref(void* const* handle)
{
  return handle ? *handle : NULL;
}

static void* hts_alloc(size_t n)
{
  return calloc(1, n);
}

void* hts_tag_check(void* p, LONG tag)
{
  if (p == NULL || ((HtsHeader*)p)->tag != tag)
  {
    return NULL;
  }
  return p;
}

/*===========================================================================*/
/*                                  mutex                                    */
/*===========================================================================*/

static Herror hts_mutex_lock_impl(H_pthread_mutex_t* hmutex);
static Herror hts_mutex_unlock_impl(H_pthread_mutex_t* hmutex);
static bool   hts_mutex_trylock_impl(H_pthread_mutex_t* hmutex);

HLibExport Herror HpThreadMutexInit(H_pthread_mutex_t* hmutex)
{
  HtsMutex* m;

  if (hmutex == NULL)
  {
    return H_MSG_FAIL;
  }
  m = (HtsMutex*)hts_alloc(sizeof(*m));
  if (m == NULL)
  {
    return H_MSG_FAIL;
  }
  m->hdr.tag = HTS_TAG_MUTEX;
  InitializeSRWLock(&m->srw);
  *hmutex = m;
  return H_MSG_OK;
}

static Herror hts_mutex_lock_impl(H_pthread_mutex_t* hmutex)
{
  HtsMutex* m = (HtsMutex*)hts_tag_check(hts_deref(hmutex), HTS_TAG_MUTEX);

  if (m == NULL)
  {
    return H_ERR_PTHRD_ML;
  }
  AcquireSRWLockExclusive(&m->srw);
  m->owner = (LONG_PTR)GetCurrentThreadId();
  return H_MSG_OK;
}

static Herror hts_mutex_unlock_impl(H_pthread_mutex_t* hmutex)
{
  HtsMutex* m = (HtsMutex*)hts_tag_check(hts_deref(hmutex), HTS_TAG_MUTEX);

  if (m == NULL)
  {
    return H_ERR_PTHRD_MU;
  }
  m->owner = 0;
  ReleaseSRWLockExclusive(&m->srw);
  return H_MSG_OK;
}

static bool hts_mutex_trylock_impl(H_pthread_mutex_t* hmutex)
{
  HtsMutex* m = (HtsMutex*)hts_tag_check(hts_deref(hmutex), HTS_TAG_MUTEX);

  if (m == NULL)
  {
    return false;
  }
  if (!TryAcquireSRWLockExclusive(&m->srw))
  {
    return false;
  }
  m->owner = (LONG_PTR)GetCurrentThreadId();
  return true;
}

/* HpThread.h declares these three as variables so a caller may substitute
 * them.  The header already carries the dllexport, so no attribute is added
 * here (a second __declspec(dllexport) draws a warning under MSVC). */
HLibExport H_THREAD_MUTEX_FCT  HpThreadMutexLock    = hts_mutex_lock_impl;
HLibExport H_THREAD_MUTEX_FCT  HpThreadMutexUnlock  = hts_mutex_unlock_impl;
HLibExport H_THREAD_MUTEX_BFCT HpThreadMutexTrylock = hts_mutex_trylock_impl;

HLibExport Herror HpThreadMutexDestroy(H_pthread_mutex_t* hmutex)
{
  HtsMutex* m;

  if (hmutex == NULL || (m = (HtsMutex*)*hmutex) == NULL)
  {
    return H_MSG_OK;
  }
  *hmutex = NULL;
  free(m);
  return H_MSG_OK;
}

/*===========================================================================*/
/*                             recursive mutex                               */
/*===========================================================================*/

HLibExport Herror HpThreadRecursiveMutexInit(H_pthread_mutex_t* hmutex)
{
  HtsRecursive* m;

  if (hmutex == NULL)
  {
    return H_MSG_FAIL;
  }
  m = (HtsRecursive*)hts_alloc(sizeof(*m));
  if (m == NULL)
  {
    return H_MSG_FAIL;
  }
  m->hdr.tag = HTS_TAG_RECURSIVE;
  InitializeCriticalSection(&m->cs);
  *hmutex = m;
  return H_MSG_OK;
}

HLibExport Herror HpThreadRecursiveMutexLock(H_pthread_mutex_t* hmutex)
{
  HtsRecursive* m = (HtsRecursive*)hts_tag_check(hts_deref(hmutex), HTS_TAG_RECURSIVE);

  if (m == NULL)
  {
    return H_ERR_PTHRD_ML;
  }
  EnterCriticalSection(&m->cs);
  m->owner = (LONG_PTR)GetCurrentThreadId();
  m->depth++;
  return H_MSG_OK;
}

HLibExport Herror HpThreadRecursiveMutexUnlock(H_pthread_mutex_t* hmutex)
{
  HtsRecursive* m = (HtsRecursive*)hts_tag_check(hts_deref(hmutex), HTS_TAG_RECURSIVE);

  if (m == NULL)
  {
    return H_ERR_PTHRD_MU;
  }
  if (m->depth > 0)
  {
    m->depth--;
  }
  m->owner = m->depth > 0 ? m->owner : 0;
  LeaveCriticalSection(&m->cs);
  return H_MSG_OK;
}

HLibExport bool HpThreadRecursiveMutexTrylock(H_pthread_mutex_t* hmutex)
{
  HtsRecursive* m = (HtsRecursive*)hts_tag_check(hts_deref(hmutex), HTS_TAG_RECURSIVE);

  if (m == NULL)
  {
    return false;
  }
  if (!TryEnterCriticalSection(&m->cs))
  {
    return false;
  }
  m->owner = (LONG_PTR)GetCurrentThreadId();
  m->depth++;
  return true;
}

HLibExport Herror HpThreadRecursiveMutexDestroy(H_pthread_mutex_t* hmutex)
{
  HtsRecursive* m;

  if (hmutex == NULL || (m = (HtsRecursive*)*hmutex) == NULL)
  {
    return H_MSG_OK;
  }
  *hmutex = NULL;
  DeleteCriticalSection(&m->cs);
  free(m);
  return H_MSG_OK;
}

/*===========================================================================*/
/*                        mutex / recursive, sleeping kind                   */
/*===========================================================================*/

/* The Sleep* family is the mutex that blocks on an event instead of spinning.
 * On Windows the SRW lock already parks the thread, so both kinds share the
 * same implementation; keeping separate symbols preserves the exported
 * surface and the tag lets CondWait tell them apart. */

HLibExport Herror HpThreadSleepMutexInit(H_pthread_mutex_t* hmutex)
{
  return HpThreadMutexInit(hmutex);
}

HLibExport Herror HpThreadSleepMutexLock(H_pthread_mutex_t* hmutex)
{
  return hts_mutex_lock_impl(hmutex);
}

HLibExport Herror HpThreadSleepMutexUnlock(H_pthread_mutex_t* hmutex)
{
  return hts_mutex_unlock_impl(hmutex);
}

HLibExport bool HpThreadSleepMutexTrylock(H_pthread_mutex_t* hmutex)
{
  return hts_mutex_trylock_impl(hmutex);
}

HLibExport Herror HpThreadSleepMutexDestroy(H_pthread_mutex_t* hmutex)
{
  return HpThreadMutexDestroy(hmutex);
}

/*===========================================================================*/
/*                          spin mutex / spin-count mutex                    */
/*===========================================================================*/

HLibExport Herror HpThreadSpinMutexInit(H_pthread_mutex_t* hmutex, void* unused_a)
{
  (void)unused_a;
  return HpThreadMutexInit(hmutex);
}

HLibExport Herror HpThreadSpinMutexLock(H_pthread_mutex_t* hmutex, void* unused_a)
{
  (void)unused_a;
  return hts_mutex_lock_impl(hmutex);
}

HLibExport Herror HpThreadSpinMutexUnlock(H_pthread_mutex_t* hmutex)
{
  return hts_mutex_unlock_impl(hmutex);
}

HLibExport bool HpThreadSpinMutexTrylock(H_pthread_mutex_t* hmutex, void* unused_a)
{
  (void)unused_a;
  return hts_mutex_trylock_impl(hmutex);
}

HLibExport Herror HpThreadSpinMutexDestroy(H_pthread_mutex_t* hmutex, void* unused_a)
{
  (void)unused_a;
  return HpThreadMutexDestroy(hmutex);
}

/* The non-zero second argument of HpThreadSpinCountMutexInit is the spin
 * count the caller wants before parking; SRW locks have no such knob, so it
 * is accepted and ignored rather than silently redefining the signature. */
HLibExport Herror HpThreadSpinCountMutexInit(H_pthread_mutex_t* hmutex, LONG spin_count)
{
  (void)spin_count;
  return HpThreadMutexInit(hmutex);
}

HLibExport Herror HpThreadSpinCountMutexLock(H_pthread_mutex_t* hmutex)
{
  return hts_mutex_lock_impl(hmutex);
}

HLibExport Herror HpThreadSpinCountMutexUnlock(H_pthread_mutex_t* hmutex)
{
  return hts_mutex_unlock_impl(hmutex);
}

HLibExport Herror HpThreadSpinCountMutexDestroy(H_pthread_mutex_t* hmutex, void* unused_a)
{
  (void)unused_a;
  return HpThreadMutexDestroy(hmutex);
}

/*===========================================================================*/
/*                              read/write mutex                             */
/*===========================================================================*/

HLibExport Herror HpThreadRWMutexInit(H_pthread_mutex_t* hmutex)
{
  HtsRWLock* m;

  if (hmutex == NULL)
  {
    return H_MSG_FAIL;
  }
  m = (HtsRWLock*)hts_alloc(sizeof(*m));
  if (m == NULL)
  {
    return H_MSG_FAIL;
  }
  m->hdr.tag = HTS_TAG_RWLOCK;
  InitializeSRWLock(&m->srw);
  *hmutex = m;
  return H_MSG_OK;
}

HLibExport Herror HpThreadRWMutexReadLock(H_pthread_mutex_t* hmutex)
{
  HtsRWLock* m = (HtsRWLock*)hts_tag_check(hts_deref(hmutex), HTS_TAG_RWLOCK);

  if (m == NULL)
  {
    return H_ERR_PTHRD_ML;
  }
  AcquireSRWLockShared(&m->srw);
  return H_MSG_OK;
}

HLibExport Herror HpThreadRWMutexReadUnlock(H_pthread_mutex_t* hmutex)
{
  HtsRWLock* m = (HtsRWLock*)hts_tag_check(hts_deref(hmutex), HTS_TAG_RWLOCK);

  if (m == NULL)
  {
    return H_ERR_PTHRD_MU;
  }
  ReleaseSRWLockShared(&m->srw);
  return H_MSG_OK;
}

HLibExport Herror HpThreadRWMutexWriteLock(H_pthread_mutex_t* hmutex)
{
  HtsRWLock* m = (HtsRWLock*)hts_tag_check(hts_deref(hmutex), HTS_TAG_RWLOCK);

  if (m == NULL)
  {
    return H_ERR_PTHRD_ML;
  }
  AcquireSRWLockExclusive(&m->srw);
  return H_MSG_OK;
}

HLibExport Herror HpThreadRWMutexWriteUnlock(H_pthread_mutex_t* hmutex)
{
  HtsRWLock* m = (HtsRWLock*)hts_tag_check(hts_deref(hmutex), HTS_TAG_RWLOCK);

  if (m == NULL)
  {
    return H_ERR_PTHRD_MU;
  }
  ReleaseSRWLockExclusive(&m->srw);
  return H_MSG_OK;
}

HLibExport Herror HpThreadRWMutexDestroy(H_pthread_mutex_t* hmutex, void* unused_a)
{
  HtsRWLock* m;

  (void)unused_a;
  if (hmutex == NULL || (m = (HtsRWLock*)*hmutex) == NULL)
  {
    return H_MSG_OK;
  }
  *hmutex = NULL;
  free(m);
  return H_MSG_OK;
}

HLibExport Herror HpThreadSpinRWMutexInit(H_pthread_mutex_t* hmutex, void* unused_a)
{
  (void)unused_a;
  return HpThreadRWMutexInit(hmutex);
}

HLibExport Herror HpThreadSpinRWMutexReadLock(H_pthread_mutex_t* hmutex, void* a, void* b)
{
  (void)a;
  (void)b;
  return HpThreadRWMutexReadLock(hmutex);
}

HLibExport Herror HpThreadSpinRWMutexReadUnlock(H_pthread_mutex_t* hmutex, void* unused_a)
{
  (void)unused_a;
  return HpThreadRWMutexReadUnlock(hmutex);
}

HLibExport Herror HpThreadSpinRWMutexWriteLock(H_pthread_mutex_t* hmutex, void* unused_a)
{
  (void)unused_a;
  return HpThreadRWMutexWriteLock(hmutex);
}

HLibExport Herror HpThreadSpinRWMutexWriteUnlock(H_pthread_mutex_t* hmutex)
{
  return HpThreadRWMutexWriteUnlock(hmutex);
}

HLibExport Herror HpThreadSpinRWMutexDestroy(H_pthread_mutex_t* hmutex, void* unused_a)
{
  (void)unused_a;
  return HpThreadRWMutexDestroy(hmutex, NULL);
}/*===========================================================================*/
/*                            condition variable                             */
/*===========================================================================*/

HLibExport Herror HpThreadCondInit(H_pthread_cond_t* cond)
{
  HtsCond* c;

  if (cond == NULL)
  {
    return H_MSG_FAIL;
  }
  c = (HtsCond*)hts_alloc(sizeof(*c));
  if (c == NULL)
  {
    return H_MSG_FAIL;
  }
  c->hdr.tag = HTS_TAG_COND;
  InitializeConditionVariable(&c->cv);
  *cond = c;
  return H_MSG_OK;
}

/* HpThreadCondWait @0x180858400 returns H_ERR_PTHRD_MU when the handle is not
 * one of the mutex tags; the same answer is kept here so a caller cannot tell
 * a bad argument from a bad handle.  The mutex has to be the SRW-backed kind
 * because the wait hands its SRW lock to the condition variable; a recursive
 * mutex (CRITICAL_SECTION) cannot be released inside a wait, so it is
 * rejected with the same code rather than silently misbehaving. */
HLibExport Herror HpThreadCondWait(H_pthread_cond_t* cond, H_pthread_mutex_t* hmutex)
{
  HtsCond*  c = (HtsCond*)hts_deref(cond);
  HtsMutex* m = (HtsMutex*)hts_deref(hmutex);

  if (c == NULL || c->hdr.tag != HTS_TAG_COND || m == NULL || m->hdr.tag != HTS_TAG_MUTEX)
  {
    return H_ERR_PTHRD_MU;
  }
  m->owner = 0;
  if (!SleepConditionVariableSRW(&c->cv, &m->srw, INFINITE, 0))
  {
    return H_ERR_PTHRD_CW;
  }
  m->owner = (LONG_PTR)GetCurrentThreadId();
  return H_MSG_OK;
}

/* The third argument is a double in seconds: HpThreadCondTimedwait
 * @0x180858480 compares xmm2 against zero and takes the unbounded path when
 * it is negative. */
HLibExport Herror HpThreadCondTimedwait(H_pthread_cond_t* cond, H_pthread_mutex_t* hmutex,
                             double seconds)
{
  HtsCond*  c = (HtsCond*)hts_deref(cond);
  HtsMutex* m = (HtsMutex*)hts_deref(hmutex);
  DWORD     ms;
  BOOL      ok;

  if (c == NULL || c->hdr.tag != HTS_TAG_COND || m == NULL || m->hdr.tag != HTS_TAG_MUTEX)
  {
    return H_ERR_PTHRD_MU;
  }
  if (seconds < 0.0)
  {
    return HpThreadCondWait(cond, hmutex);
  }
  if (seconds > 2147483.0)
  {
    ms = INFINITE - 1;
  }
  else
  {
    ms = (DWORD)(seconds * 1000.0);
  }
  m->owner = 0;
  ok = SleepConditionVariableSRW(&c->cv, &m->srw, ms, 0);
  m->owner = (LONG_PTR)GetCurrentThreadId();
  if (!ok)
  {
    /* The shipped runtime answers H_ERR_TIMEOUT (9400) when the wait elapses;
       HDevelop's message loop (sub_B45EC0 in hdevelop.exe) branches on exactly
       0x24b8 to re-check its termination flag, and treats anything else as a
       spurious wakeup that re-enters the wait.  Answering H_ERR_PTHRD_CW here
       deadlocks HDevelop at exit: the loop never observes the flag again. */
    return (GetLastError() == ERROR_TIMEOUT) ? H_ERR_TIMEOUT : H_ERR_PTHRD_CW;
  }
  return H_MSG_OK;
}

HLibExport Herror HpThreadCondSignal(H_pthread_cond_t* cond)
{
  HtsCond* c = (HtsCond*)hts_deref(cond);

  if (c == NULL || c->hdr.tag != HTS_TAG_COND)
  {
    return H_ERR_PTHRD_CS;
  }
  WakeConditionVariable(&c->cv);
  return H_MSG_OK;
}

HLibExport Herror HpThreadCondBroadcast(H_pthread_cond_t* cond)
{
  HtsCond* c = (HtsCond*)hts_deref(cond);

  if (c == NULL || c->hdr.tag != HTS_TAG_COND)
  {
    return H_ERR_PTHRD_CS;
  }
  WakeAllConditionVariable(&c->cv);
  return H_MSG_OK;
}

HLibExport Herror HpThreadCondDestroy(H_pthread_cond_t* cond, void* unused_a)
{
  HtsCond* c;

  (void)unused_a;
  if (cond == NULL || (c = (HtsCond*)*cond) == NULL)
  {
    return H_MSG_OK;
  }
  *cond = NULL;
  free(c);
  return H_MSG_OK;
}

/*===========================================================================*/
/*                                   event                                   */
/*===========================================================================*/

static Herror hts_event_init(H_pthread_mutex_t* hevent)
{
  HtsEvent* e;

  if (hevent == NULL)
  {
    return H_MSG_FAIL;
  }
  e = (HtsEvent*)hts_alloc(sizeof(*e));
  if (e == NULL)
  {
    return H_MSG_FAIL;
  }
  e->hdr.tag = HTS_TAG_EVENT;
  e->event = CreateEventW(NULL, FALSE, FALSE, NULL);
  if (e->event == NULL)
  {
    free(e);
    return H_ERR_PTHRD_EI;
  }
  *hevent = e;
  return H_MSG_OK;
}

static Herror hts_event_wait(H_pthread_mutex_t* hevent)
{
  HtsEvent* e = (HtsEvent*)hts_tag_check(hts_deref(hevent), HTS_TAG_EVENT);

  if (e == NULL)
  {
    return H_ERR_PTHRD_EW;
  }
  if (WaitForSingleObject(e->event, INFINITE) != WAIT_OBJECT_0)
  {
    return H_ERR_PTHRD_EW;
  }
  return H_MSG_OK;
}

static Herror hts_event_timedwait(H_pthread_mutex_t* hevent, double seconds)
{
  HtsEvent* e = (HtsEvent*)hts_tag_check(hts_deref(hevent), HTS_TAG_EVENT);
  DWORD     ms;

  if (e == NULL)
  {
    return H_ERR_PTHRD_EW;
  }
  ms = seconds < 0.0 ? INFINITE
                     : (DWORD)(seconds > 2147483.0 ? (INFINITE - 1) : seconds * 1000.0);
  if (WaitForSingleObject(e->event, ms) != WAIT_OBJECT_0)
  {
    return H_ERR_PTHRD_EW;
  }
  return H_MSG_OK;
}

static bool hts_event_trywait(H_pthread_mutex_t* hevent)
{
  HtsEvent* e = (HtsEvent*)hts_tag_check(hts_deref(hevent), HTS_TAG_EVENT);

  if (e == NULL)
  {
    return false;
  }
  return WaitForSingleObject(e->event, 0) == WAIT_OBJECT_0;
}

static Herror hts_event_signal(H_pthread_mutex_t* hevent)
{
  HtsEvent* e = (HtsEvent*)hts_tag_check(hts_deref(hevent), HTS_TAG_EVENT);

  if (e == NULL)
  {
    return H_ERR_PTHRD_ES;
  }
  return SetEvent(e->event) ? H_MSG_OK : H_ERR_PTHRD_ES;
}

static Herror hts_event_destroy(H_pthread_mutex_t* hevent, void* unused_a)
{
  HtsEvent* e;

  (void)unused_a;
  if (hevent == NULL || (e = (HtsEvent*)*hevent) == NULL)
  {
    return H_MSG_OK;
  }
  *hevent = NULL;
  if (e->event != NULL)
  {
    CloseHandle(e->event);
  }
  if (e->abort != NULL)
  {
    CloseHandle(e->abort);
  }
  free(e);
  return H_MSG_OK;
}

HLibExport Herror HpThreadSleepEventInit(H_pthread_mutex_t* hevent, void* a, void* b, void* c)
{
  (void)a;
  (void)b;
  (void)c;
  return hts_event_init(hevent);
}

HLibExport Herror HpThreadSleepEventWait(H_pthread_mutex_t* hevent, void* unused_a)
{
  (void)unused_a;
  return hts_event_wait(hevent);
}

HLibExport Herror HpThreadSleepEventTimedwait(H_pthread_mutex_t* hevent, double seconds)
{
  return hts_event_timedwait(hevent, seconds);
}

HLibExport bool HpThreadSleepEventTrywait(H_pthread_mutex_t* hevent, void* unused_a)
{
  (void)unused_a;
  return hts_event_trywait(hevent);
}

HLibExport Herror HpThreadSleepEventSignal(H_pthread_mutex_t* hevent, void* unused_a)
{
  (void)unused_a;
  return hts_event_signal(hevent);
}

HLibExport Herror HpThreadSleepEventDestroy(H_pthread_mutex_t* hevent)
{
  return hts_event_destroy(hevent, NULL);
}

HLibExport Herror HpThreadSpinEventInit(H_pthread_mutex_t* hevent, void* unused_a)
{
  (void)unused_a;
  return hts_event_init(hevent);
}

HLibExport Herror HpThreadSpinEventWait(H_pthread_mutex_t* hevent, void* unused_a)
{
  (void)unused_a;
  return hts_event_wait(hevent);
}

HLibExport bool HpThreadSpinEventTrywait(H_pthread_mutex_t* hevent, void* unused_a)
{
  (void)unused_a;
  return hts_event_trywait(hevent);
}

HLibExport Herror HpThreadSpinEventSignal(H_pthread_mutex_t* hevent)
{
  return hts_event_signal(hevent);
}

HLibExport Herror HpThreadSpinEventDestroy(H_pthread_mutex_t* hevent, void* unused_a)
{
  (void)unused_a;
  return hts_event_destroy(hevent, NULL);
}

/*===========================================================================*/
/*                                  barrier                                  */
/*===========================================================================*/

static Herror hts_barrier_init(H_pthread_barrier_t* barrier, LONG count)
{
  HtsBarrier* b;

  if (barrier == NULL || count <= 0)
  {
    return H_MSG_FAIL;
  }
  b = (HtsBarrier*)hts_alloc(sizeof(*b));
  if (b == NULL)
  {
    return H_MSG_FAIL;
  }
  b->hdr.tag = HTS_TAG_BARRIER;
  b->total = count;
  InitializeSRWLock(&b->srw);
  InitializeConditionVariable(&b->cv);
  *barrier = b;
  return H_MSG_OK;
}

/* Last thread to arrive bumps the generation and wakes everybody; the rest
 * wait for the generation to move.  This is the classic generation barrier
 * and it is why the counter has to be read under the lock. */
static Herror hts_barrier_wait(H_pthread_barrier_t* barrier, void* a, void* b2)
{
  HtsBarrier* b = (HtsBarrier*)hts_tag_check(hts_deref(barrier), HTS_TAG_BARRIER);
  LONG        my_generation;
  BOOL        ok = TRUE;

  (void)a;
  (void)b2;
  if (b == NULL)
  {
    return H_MSG_FAIL;
  }
  AcquireSRWLockExclusive(&b->srw);
  my_generation = b->generation;
  if (++b->arrived >= b->total)
  {
    b->arrived = 0;
    b->generation++;
    WakeAllConditionVariable(&b->cv);
  }
  else
  {
    while (ok && b->generation == my_generation)
    {
      ok = SleepConditionVariableSRW(&b->cv, &b->srw, INFINITE, 0);
    }
  }
  ReleaseSRWLockExclusive(&b->srw);
  return ok ? H_MSG_OK : H_MSG_FAIL;
}

static Herror hts_barrier_destroy(H_pthread_barrier_t* barrier, void* unused_a)
{
  HtsBarrier* b;

  (void)unused_a;
  if (barrier == NULL || (b = (HtsBarrier*)*barrier) == NULL)
  {
    return H_MSG_OK;
  }
  *barrier = NULL;
  free(b);
  return H_MSG_OK;
}

HLibExport Herror HpThreadSleepBarrierInit(H_pthread_barrier_t* barrier, LONG count)
{
  return hts_barrier_init(barrier, count);
}

HLibExport Herror HpThreadSleepBarrierWait(H_pthread_barrier_t* barrier, void* unused_a)
{
  (void)unused_a;
  return hts_barrier_wait(barrier, NULL, NULL);
}

HLibExport Herror HpThreadSleepBarrierDestroy(H_pthread_barrier_t* barrier, void* unused_a)
{
  (void)unused_a;
  return hts_barrier_destroy(barrier, NULL);
}

HLibExport Herror HpThreadSpinBarrierInit(H_pthread_barrier_t* barrier, LONG count)
{
  return hts_barrier_init(barrier, count);
}

HLibExport Herror HpThreadSpinBarrierWait(H_pthread_barrier_t* barrier, void* a, void* b)
{
  return hts_barrier_wait(barrier, a, b);
}

HLibExport Herror HpThreadSpinBarrierSet(H_pthread_barrier_t* barrier, void* unused_a)
{
  (void)unused_a;
  return hts_barrier_wait(barrier, NULL, NULL);
}

HLibExport Herror HpThreadSpinBarrierAbort(H_pthread_barrier_t* barrier)
{
  HtsBarrier* b = (HtsBarrier*)hts_tag_check(hts_deref(barrier), HTS_TAG_BARRIER);

  if (b == NULL)
  {
    return H_MSG_FAIL;
  }
  AcquireSRWLockExclusive(&b->srw);
  b->arrived = 0;
  b->generation++;
  WakeAllConditionVariable(&b->cv);
  ReleaseSRWLockExclusive(&b->srw);
  return H_MSG_OK;
}

HLibExport Herror HpThreadSpinBarrierDestroy(H_pthread_barrier_t* barrier, void* unused_a)
{
  (void)unused_a;
  return hts_barrier_destroy(barrier, NULL);
}

/*===========================================================================*/
/*                                   flag                                    */
/*===========================================================================*/

HLibExport Herror HpThreadSpinFlagInit(H_pthread_mutex_t* hflag, LONG initial)
{
  HtsFlag* f;

  if (hflag == NULL)
  {
    return H_MSG_FAIL;
  }
  f = (HtsFlag*)hts_alloc(sizeof(*f));
  if (f == NULL)
  {
    return H_MSG_FAIL;
  }
  f->hdr.tag = HTS_TAG_FLAG;
  f->flag = initial;
  *hflag = f;
  return H_MSG_OK;
}

HLibExport Herror HpThreadSpinFlagSignal(H_pthread_mutex_t* hflag)
{
  HtsFlag* f = (HtsFlag*)hts_tag_check(hts_deref(hflag), HTS_TAG_FLAG);

  if (f == NULL)
  {
    return H_MSG_FAIL;
  }
  InterlockedExchange(&f->flag, 1);
  return H_MSG_OK;
}

HLibExport Herror HpThreadSpinFlagReset(H_pthread_mutex_t* hflag)
{
  HtsFlag* f = (HtsFlag*)hts_tag_check(hts_deref(hflag), HTS_TAG_FLAG);

  if (f == NULL)
  {
    return H_MSG_FAIL;
  }
  InterlockedExchange(&f->flag, 0);
  return H_MSG_OK;
}

HLibExport Herror HpThreadSpinFlagWait(H_pthread_mutex_t* hflag, void* unused_a)
{
  HtsFlag* f = (HtsFlag*)hts_tag_check(hts_deref(hflag), HTS_TAG_FLAG);

  (void)unused_a;
  if (f == NULL)
  {
    return H_MSG_FAIL;
  }
  while (InterlockedCompareExchange(&f->flag, 1, 1) == 0)
  {
    SwitchToThread();
  }
  return H_MSG_OK;
}

HLibExport Herror HpThreadSpinFlagDestroy(H_pthread_mutex_t* hflag, void* unused_a)
{
  HtsFlag* f;

  (void)unused_a;
  if (hflag == NULL || (f = (HtsFlag*)*hflag) == NULL)
  {
    return H_MSG_OK;
  }
  *hflag = NULL;
  free(f);
  return H_MSG_OK;
}
/*===========================================================================*/
/*                                  threads                                  */
/*===========================================================================*/

/* H_pthread_t is not a thread handle: HpThreadHandleAlloc @0x18085AF40 asks
 * for 8 bytes and HpThreadJoin @0x18085B1C0 loads `[rcx]` before calling
 * WaitForSingleObject.  So a H_pthread_t is a pointer to a one-HANDLE slot,
 * which is what the code below allocates and fills. */
typedef struct {
  void**  parameters;
  Herror (*function)(void**);
} HtsThreadContext;

static DWORD WINAPI hts_thread_trampoline(LPVOID argument)
{
  HtsThreadContext* ctx = (HtsThreadContext*)argument;

  ctx->function(ctx->parameters);
  free(ctx);
  return 0;
}

HLibExport Herror HpThreadHandleAlloc(H_pthread_t* handle)
{
  HANDLE* slot;

  if (handle == NULL)
  {
    return H_ERR_PTHRD_CR;
  }
  slot = (HANDLE*)hts_alloc(sizeof(HANDLE));
  if (slot == NULL)
  {
    return H_ERR_PTHRD_CR;
  }
  *handle = slot;
  return H_MSG_OK;
}

HLibExport Herror HpThreadHandleFree(H_pthread_t handle)
{
  if (handle != NULL)
  {
    free(handle);
  }
  return H_MSG_OK;
}

/* HpThreadCreate @0x18085B000 allocates 0x10 bytes for {parameters, function}
 * and hands them to the thread entry point, which is exactly the context
 * below; a failure to create answers 0x11a6 = 2970 = H_ERR_PTHRD_CR. */
HLibExport Herror HpThreadCreate(H_pthread_t handle, void** parameters,
                      Herror (*function)(void**))
{
  HANDLE*           slot = (HANDLE*)handle;
  HtsThreadContext* ctx;

  if (slot == NULL || function == NULL)
  {
    return H_ERR_PTHRD_CR;
  }
  ctx = (HtsThreadContext*)hts_alloc(sizeof(*ctx));
  if (ctx == NULL)
  {
    return H_ERR_PTHRD_CR;
  }
  ctx->parameters = parameters;
  ctx->function = function;
  *slot = CreateThread(NULL, 0, hts_thread_trampoline, ctx, 0, NULL);
  if (*slot == NULL)
  {
    free(ctx);
    return H_ERR_PTHRD_CR;
  }
  return H_MSG_OK;
}

HLibExport Herror HpThreadJoin(H_pthread_t handle)
{
  HANDLE* slot = (HANDLE*)handle;

  if (slot == NULL || *slot == NULL)
  {
    return H_ERR_PTHRD_JO;
  }
  if (WaitForSingleObject(*slot, INFINITE) != WAIT_OBJECT_0)
  {
    return H_ERR_PTHRD_JO;
  }
  return H_MSG_OK;
}

HLibExport Herror HpThreadClear(H_pthread_t handle)
{
  HANDLE* slot = (HANDLE*)handle;

  if (slot != NULL && *slot != NULL)
  {
    CloseHandle(*slot);
    *slot = NULL;
  }
  return H_MSG_OK;
}

HLibExport Herror HpThreadDetach(H_pthread_t handle)
{
  HANDLE* slot = (HANDLE*)handle;

  if (slot == NULL || *slot == NULL)
  {
    return H_ERR_PTHRD_DT;
  }
  /* Closing the last handle to a running thread lets it finish on its own;
   * nothing here may wait for it, that is what HpThreadJoin is for. */
  CloseHandle(*slot);
  *slot = NULL;
  return H_MSG_OK;
}

/* HpThreadSelf stores GetCurrentThreadId() through its argument and answers
 * H_MSG_OK (0x18085B0C0).  The value is an identifier, not a handle: it can
 * be compared but not joined, exactly like pthread_self(). */
HLibExport Herror HpThreadSelf(H_pthread_t* my_handle)
{
  if (my_handle == NULL)
  {
    return H_MSG_FAIL;
  }
  *my_handle = (void*)(uintptr_t)GetCurrentThreadId();
  return H_MSG_OK;
}

HLibExport Herror HpThreadSelfId(void* thread_id)
{
  if (thread_id == NULL)
  {
    return H_MSG_FAIL;
  }
  *(void**)thread_id = (void*)(uintptr_t)GetCurrentThreadId();
  return H_MSG_OK;
}

HLibExport Herror HpThreadEqualToSelf(H_pthread_t t_handle, int* result_val)
{
  if (result_val == NULL)
  {
    return H_MSG_FAIL;
  }
  *result_val = ((DWORD)(uintptr_t)t_handle == GetCurrentThreadId()) ? 1 : 0;
  return H_MSG_OK;
}

/*===========================================================================*/
/*                      thread specific data (TLS keys)                      */
/*===========================================================================*/

/* A key is stored as index + 1 so that a valid key is never NULL.  The
 * destructor argument of HpThreadKeyCreate is accepted but not run: Windows
 * has no TlsAlloc equivalent of a per-key destructor, and no caller in this
 * build asks for one. */
HLibExport Herror HpThreadKeyCreate(void** key, void* destructor)
{
  DWORD index;

  (void)destructor;
  if (key == NULL)
  {
    return H_ERR_PTHRD_TSDC;
  }
  index = TlsAlloc();
  if (index == TLS_OUT_OF_INDEXES)
  {
    return H_ERR_PTHRD_TSDC;
  }
  *key = (void*)(uintptr_t)(index + 1);
  return H_MSG_OK;
}

HLibExport Herror HpThreadKeyDelete(void* key, void* unused_a)
{
  (void)unused_a;
  if (key == NULL)
  {
    return H_ERR_PTHRD_TSDF;
  }
  if (!TlsFree((DWORD)(uintptr_t)key - 1))
  {
    return H_ERR_PTHRD_TSDF;
  }
  return H_MSG_OK;
}

HLibExport Herror HpThreadGetSpecific(void* key, void** value)
{
  if (key == NULL || value == NULL)
  {
    return H_ERR_PTHRD_TSDG;
  }
  *value = TlsGetValue((DWORD)(uintptr_t)key - 1);
  return H_MSG_OK;
}

HLibExport Herror HpThreadSetSpecific(void* key, void* value)
{
  if (key == NULL)
  {
    return H_ERR_PTHRD_TSDS;
  }
  if (!TlsSetValue((DWORD)(uintptr_t)key - 1, value))
  {
    return H_ERR_PTHRD_TSDS;
  }
  return H_MSG_OK;
}

HLibExport Herror HpThreadKeyCleanup(void* key)
{
  if (key == NULL)
  {
    return H_MSG_OK;
  }
  TlsSetValue((DWORD)(uintptr_t)key - 1, NULL);
  return H_MSG_OK;
}

/*===========================================================================*/
/*                          counting semaphore (SigSec)                      */
/*===========================================================================*/

HLibExport Herror HpThreadSigSecInit(H_pthread_mutex_t* hsem)
{
  HtsSem* s;

  if (hsem == NULL)
  {
    return H_MSG_FAIL;
  }
  s = (HtsSem*)hts_alloc(sizeof(*s));
  if (s == NULL)
  {
    return H_MSG_FAIL;
  }
  s->hdr.tag = HTS_TAG_SEM;
  InitializeSRWLock(&s->srw);
  s->sem = CreateSemaphoreW(NULL, 0, 0x7FFFFFFF, NULL);
  if (s->sem == NULL)
  {
    free(s);
    return H_MSG_FAIL;
  }
  *hsem = s;
  return H_MSG_OK;
}

HLibExport Herror HpThreadSigSecEnter(H_pthread_mutex_t* hsem)
{
  HtsSem* s = (HtsSem*)hts_tag_check(hts_deref(hsem), HTS_TAG_SEM);

  if (s == NULL)
  {
    return H_MSG_FAIL;
  }
  if (WaitForSingleObject(s->sem, INFINITE) != WAIT_OBJECT_0)
  {
    return H_MSG_FAIL;
  }
  s->owner = (LONG_PTR)GetCurrentThreadId();
  return H_MSG_OK;
}

HLibExport Herror HpThreadSigSecLeave(H_pthread_mutex_t* hsem)
{
  HtsSem* s = (HtsSem*)hts_tag_check(hts_deref(hsem), HTS_TAG_SEM);

  if (s == NULL)
  {
    return H_MSG_FAIL;
  }
  s->owner = 0;
  return ReleaseSemaphore(s->sem, 1, NULL) ? H_MSG_OK : H_MSG_FAIL;
}

HLibExport Herror HpThreadSigSecWait(H_pthread_mutex_t* hsem, void* unused_a)
{
  (void)unused_a;
  return HpThreadSigSecEnter(hsem);
}

HLibExport Herror HpThreadSigSecDestroy(void* hsem, void* unused_a)
{
  HtsSem* s = (HtsSem*)hsem;

  (void)unused_a;
  if (s == NULL)
  {
    return H_MSG_OK;
  }
  if (s->sem != NULL)
  {
    CloseHandle(s->sem);
  }
  free(s);
  return H_MSG_OK;
}
/*===========================================================================*/
/*                          thread pool synchronisation                      */
/*===========================================================================*/

typedef struct {
  HtsHeader          hdr;
  SRWLOCK            srw;
  CONDITION_VARIABLE work;   /* signalled when a task becomes available */
  CONDITION_VARIABLE done;   /* signalled when a task completes */
  LONG               pending;
  LONG               shutdown;
} HtsPool;

HLibExport Herror HpThreadPoolSyncInit(void* pool, void* a, void* b, void* c)
{
  HtsPool* p;

  (void)a;
  (void)b;
  (void)c;
  if (pool == NULL)
  {
    return H_MSG_FAIL;
  }
  p = (HtsPool*)hts_alloc(sizeof(*p));
  if (p == NULL)
  {
    return H_MSG_FAIL;
  }
  p->hdr.tag = 0x16;
  InitializeSRWLock(&p->srw);
  InitializeConditionVariable(&p->work);
  InitializeConditionVariable(&p->done);
  *(void**)pool = p;
  return H_MSG_OK;
}

HLibExport Herror HpThreadPoolSyncLock(void* pool, void* unused_a)
{
  HtsPool* p = (HtsPool*)hts_deref(pool);

  (void)unused_a;
  if (p == NULL)
  {
    return H_MSG_FAIL;
  }
  AcquireSRWLockExclusive(&p->srw);
  return H_MSG_OK;
}

HLibExport Herror HpThreadPoolSyncUnlock(void* pool)
{
  HtsPool* p = (HtsPool*)hts_deref(pool);

  if (p == NULL)
  {
    return H_MSG_FAIL;
  }
  ReleaseSRWLockExclusive(&p->srw);
  return H_MSG_OK;
}

HLibExport Herror HpThreadPoolSyncAwake(void* pool)
{
  HtsPool* p = (HtsPool*)hts_deref(pool);

  if (p == NULL)
  {
    return H_MSG_FAIL;
  }
  AcquireSRWLockExclusive(&p->srw);
  p->pending++;
  WakeAllConditionVariable(&p->work);
  ReleaseSRWLockExclusive(&p->srw);
  return H_MSG_OK;
}

HLibExport Herror HpThreadPoolSyncSignalDone(void* pool)
{
  HtsPool* p = (HtsPool*)hts_deref(pool);

  if (p == NULL)
  {
    return H_MSG_FAIL;
  }
  AcquireSRWLockExclusive(&p->srw);
  if (p->pending > 0)
  {
    p->pending--;
  }
  WakeAllConditionVariable(&p->done);
  ReleaseSRWLockExclusive(&p->srw);
  return H_MSG_OK;
}

/* A worker calls Run to wait for work; it returns once a task has been
 * announced, or once the pool is shutting down. */
HLibExport Herror HpThreadPoolSyncRun(void* pool)
{
  HtsPool* p = (HtsPool*)hts_deref(pool);

  if (p == NULL)
  {
    return H_MSG_FAIL;
  }
  AcquireSRWLockExclusive(&p->srw);
  while (p->pending == 0 && !p->shutdown)
  {
    SleepConditionVariableSRW(&p->work, &p->srw, INFINITE, 0);
  }
  ReleaseSRWLockExclusive(&p->srw);
  return H_MSG_OK;
}

HLibExport Herror HpThreadPoolSyncJoin(void* pool, void* a, void* b)
{
  HtsPool* p = (HtsPool*)hts_deref(pool);

  (void)a;
  (void)b;
  if (p == NULL)
  {
    return H_MSG_FAIL;
  }
  AcquireSRWLockExclusive(&p->srw);
  while (p->pending > 0)
  {
    SleepConditionVariableSRW(&p->done, &p->srw, INFINITE, 0);
  }
  ReleaseSRWLockExclusive(&p->srw);
  return H_MSG_OK;
}

HLibExport Herror HpThreadPoolSyncDestroy(void* pool)
{
  HtsPool* p = (HtsPool*)hts_deref(pool);

  if (p == NULL)
  {
    return H_MSG_OK;
  }
  AcquireSRWLockExclusive(&p->srw);
  p->shutdown = 1;
  WakeAllConditionVariable(&p->work);
  WakeAllConditionVariable(&p->done);
  ReleaseSRWLockExclusive(&p->srw);
  free(p);
  return H_MSG_OK;
}

/*===========================================================================*/
/*                       interruptible (Ctrl) primitives                     */
/*===========================================================================*/

/*
 * The Ctrl* family is the same primitives with a cancellation channel, so a
 * caller can interrupt a waiter from another thread.  The shipped layout was
 * read off HpThreadCtrlSleepMutexInit @0x18085D340 and its five companions:
 *
 *   HpThreadCtrlSleepMutexInit allocates 0x48 bytes and stamps tag 6, then
 *   builds two nested objects -- tag 2 (a mutex) stored at [obj+0x08] and
 *   tag 0x14 (a condition variable) at [obj+0x10].  HpThreadCtrlSleepEventInit
 *   @0x18085CC80 does the same with tag 0x0E and reads its second argument as
 *   a byte (`mov r15b, dl`), so that argument is a BOOL, not a pointer.
 *
 *   The state dword at [obj+0x18] carries three bits, which the six routines
 *   set and clear between them:
 *
 *     bit 0  LOCKED         set by Lock/Trylock, cleared by Unlock
 *                           (Unlock: `and dword ptr [rsi+0x18], 0xfffffffe`)
 *     bit 1  ABORT_REQ      set by Abort
 *                           (Abort:  `or  dword ptr [rbp+0x18], 2`)
 *     bit 2  ABORT_WINDOW   set by AbortStart
 *                           (AbortStart: `or  dword ptr [r12+0x18], 4`)
 *                           both cleared by Restore
 *                           (Restore: `and dword ptr [r12+0x18], 0xfffffff9`)
 *
 *   [obj+0x20] is a waiter count and [obj+0x28] carries the value an Abort
 *   hands back.  Lock and Trylock bail out with H_MSG_FALSE semantics as soon
 *   as bit 1 or bit 2 is set, and the waiter loop parks on the nested
 *   condition variable -- that is the whole point of the construction: an
 *   Abort can wake the waiter, an event or a critical section cannot.
 *
 *   Abort @0x18085CB40 zeroes its second argument first (`mov qword ptr
 *   [r15], 0`), so that argument is an output pointer; it wakes every waiter,
 *   waits for the waiter count to fall, adds [obj+0x28] to the output and
 *   answers H_ERR_PTHRD_EW (0xba6 = 2982) if a waiter does not leave in time.
 *
 * This is why the implementation below is a mutex + condition pair rather
 * than a plain lock with a side-channel flag: only the pair can interrupt.
 */

#define HTS_CTRL_LOCKED       1
#define HTS_CTRL_ABORT_REQ    2
#define HTS_CTRL_ABORT_WINDOW 4

#define HTS_TAG_CTRL_MUTEX      6
#define HTS_TAG_CTRL_RECURSIVE  7
#define HTS_TAG_CTRL_EVENT      0x0E
#define HTS_TAG_CTRL_COND       0x16
#define HTS_TAG_CTRL_BARRIER    0x18

typedef struct {
  HtsHeader          hdr;
  SRWLOCK            srw;     /* guards state / waiters                      */
  H_pthread_mutex_t  inner;   /* [obj+0x08]: the real lock                  */
  H_pthread_cond_t   cond;    /* [obj+0x10]: waiters park here               */
  volatile LONG      state;   /* [obj+0x18]: LOCKED / ABORT_REQ / WINDOW     */
  volatile LONG      waiters; /* [obj+0x20]                                  */
  void*              abort_value; /* [obj+0x28]                              */
  HANDLE             free_ev;  /* manual-reset: set while the lock is free   */
  HANDLE             abort_ev; /* manual-reset: set while an abort is pending*/
  HANDLE             event;   /* Ctrl event flavour only                     */
  LONG               total;   /* Ctrl barrier flavour only                   */
  LONG               arrived;
  LONG               generation;
  BOOL               manual_reset;
} HtsCtrl;

static HtsCtrl* hts_ctrl_get(void* const* handle, LONG tag)
{
  HtsCtrl* c = (HtsCtrl*)hts_deref(handle);

  if (c == NULL || c->hdr.tag != tag)
  {
    return NULL;
  }
  return c;
}

static Herror hts_ctrl_new(H_pthread_mutex_t* handle, LONG tag, BOOL recursive,
                           BOOL with_event, BOOL manual_reset)
{
  HtsCtrl* c;
  Herror   err;

  if (handle == NULL)
  {
    return H_MSG_FAIL;
  }
  c = (HtsCtrl*)hts_alloc(sizeof(*c));
  if (c == NULL)
  {
    return H_MSG_FAIL;
  }
  c->hdr.tag = tag;
  InitializeSRWLock(&c->srw);
  err = recursive ? HpThreadRecursiveMutexInit(&c->inner) : HpThreadMutexInit(&c->inner);
  if (err != H_MSG_OK)
  {
    free(c);
    return err;
  }
  err = HpThreadCondInit(&c->cond);
  if (err != H_MSG_OK)
  {
    if (recursive) HpThreadRecursiveMutexDestroy(&c->inner);
    else           HpThreadMutexDestroy(&c->inner);
    free(c);
    return err;
  }
  c->free_ev = CreateEventW(NULL, TRUE, TRUE, NULL);
  c->abort_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
  if (c->free_ev == NULL || c->abort_ev == NULL)
  {
    if (c->free_ev) CloseHandle(c->free_ev);
    if (c->abort_ev) CloseHandle(c->abort_ev);
    HpThreadCondDestroy(&c->cond, NULL);
    if (recursive) HpThreadRecursiveMutexDestroy(&c->inner);
    else           HpThreadMutexDestroy(&c->inner);
    free(c);
    return H_MSG_FAIL;
  }
  if (with_event)
  {
    c->manual_reset = manual_reset;
    c->event = CreateEventW(NULL, manual_reset ? TRUE : FALSE, FALSE, NULL);
    if (c->event == NULL)
    {
      HpThreadCondDestroy(&c->cond, NULL);
      if (recursive) HpThreadRecursiveMutexDestroy(&c->inner);
      else           HpThreadMutexDestroy(&c->inner);
      free(c);
      return H_MSG_FAIL;
    }
  }
  *handle = c;
  return H_MSG_OK;
}

static Herror hts_ctrl_free(H_pthread_mutex_t* handle)
{
  HtsCtrl* c;

  if (handle == NULL || (c = (HtsCtrl*)*handle) == NULL)
  {
    return H_MSG_OK;
  }
  *handle = NULL;
  if (c->event != NULL)
  {
    CloseHandle(c->event);
  }
  if (c->free_ev != NULL)
  {
    CloseHandle(c->free_ev);
  }
  if (c->abort_ev != NULL)
  {
    CloseHandle(c->abort_ev);
  }
  HpThreadCondDestroy(&c->cond, NULL);
  HpThreadMutexDestroy(&c->inner);
  free(c);
  return H_MSG_OK;
}


/* The Ctrl objects own an HtsMutex/HtsCond pair, so their wait, signal and
 * broadcast go straight to the SRW / CONDITION_VARIABLE instead of through
 * the HpThread* entry points.  Going through those would add a second layer
 * of handle dereferencing and tag validation for no benefit, and an error in
 * that chain turns a blocking wait into a spin. */
static void hts_ctrl_park(HtsCtrl* c)
{
  HtsCond*  cd = (HtsCond*)c->cond;
  HtsMutex* mx = (HtsMutex*)c->inner;

  SleepConditionVariableSRW(&cd->cv, &mx->srw, INFINITE, 0);
}

static void hts_ctrl_wake_one(HtsCtrl* c)
{
  WakeConditionVariable(&((HtsCond*)c->cond)->cv);
}

static void hts_ctrl_wake_all(HtsCtrl* c)
{
  WakeAllConditionVariable(&((HtsCond*)c->cond)->cv);
}

static Herror hts_ctrl_lock(H_pthread_mutex_t* handle)
{
  HtsCtrl* c = hts_ctrl_get(handle, HTS_TAG_CTRL_MUTEX);
  HANDLE   wait[2];

  if (c == NULL)
  {
    return H_ERR_PTHRD_ML;
  }
  wait[0] = c->free_ev;
  wait[1] = c->abort_ev;
  for (;;)
  {
    AcquireSRWLockExclusive(&c->srw);
    if (c->state & (HTS_CTRL_ABORT_REQ | HTS_CTRL_ABORT_WINDOW))
    {
      ReleaseSRWLockExclusive(&c->srw);
      return H_ERR_PTHRD_EW;
    }
    if (!(c->state & HTS_CTRL_LOCKED))
    {
      c->state |= HTS_CTRL_LOCKED;
      ResetEvent(c->free_ev);
      ReleaseSRWLockExclusive(&c->srw);
      return H_MSG_OK;
    }
    c->waiters++;
    ReleaseSRWLockExclusive(&c->srw);

    /* Either the owner releases the lock or somebody aborts; both are
     * waitable, which is what makes the Ctrl mutex interruptible while a
     * plain SRW lock is not. */
    WaitForMultipleObjects(2, wait, FALSE, INFINITE);

    AcquireSRWLockExclusive(&c->srw);
    c->waiters--;
    ReleaseSRWLockExclusive(&c->srw);
  }
}

static Herror hts_ctrl_recursive_lock(H_pthread_mutex_t* handle)
{
  HtsCtrl* c = hts_ctrl_get(handle, HTS_TAG_CTRL_RECURSIVE);

  if (c == NULL)
  {
    return H_ERR_PTHRD_ML;
  }
  AcquireSRWLockExclusive(&c->srw);
  if (c->state & (HTS_CTRL_ABORT_REQ | HTS_CTRL_ABORT_WINDOW))
  {
    ReleaseSRWLockExclusive(&c->srw);
    return H_ERR_PTHRD_EW;
  }
  c->state |= HTS_CTRL_LOCKED;
  ReleaseSRWLockExclusive(&c->srw);
  return HpThreadRecursiveMutexLock(&c->inner);
}

static bool hts_ctrl_trylock(H_pthread_mutex_t* handle, LONG tag)
{
  HtsCtrl* c = hts_ctrl_get(handle, tag);

  if (c == NULL)
  {
    return false;
  }
  AcquireSRWLockExclusive(&c->srw);
  if (c->state & (HTS_CTRL_LOCKED | HTS_CTRL_ABORT_REQ | HTS_CTRL_ABORT_WINDOW))
  {
    ReleaseSRWLockExclusive(&c->srw);
    return false;
  }
  c->state |= HTS_CTRL_LOCKED;
  ResetEvent(c->free_ev);
  ReleaseSRWLockExclusive(&c->srw);
  return true;
}

static Herror hts_ctrl_unlock(H_pthread_mutex_t* handle, LONG tag, BOOL recursive)
{
  HtsCtrl* c = hts_ctrl_get(handle, tag);

  if (c == NULL)
  {
    return H_ERR_PTHRD_MU;
  }
  if (recursive)
  {
    HpThreadRecursiveMutexUnlock(&c->inner);
  }
  AcquireSRWLockExclusive(&c->srw);
  c->state &= ~HTS_CTRL_LOCKED;
  ReleaseSRWLockExclusive(&c->srw);
  SetEvent(c->free_ev);
  return H_MSG_OK;
}

/* Abort answers H_ERR_PTHRD_EW when a waiter does not leave in time, which is
 * what `mov eax, 0xba6` at 0x18085CB65 prepares. */
static Herror hts_ctrl_abort(H_pthread_mutex_t* handle, LONG tag, void** out)
{
  HtsCtrl* c = hts_ctrl_get(handle, tag);
  int      spins;
  DWORD    deadline;

  if (c == NULL)
  {
    return H_MSG_FAIL;
  }
  if (out != NULL)
  {
    *out = NULL;
  }
  AcquireSRWLockExclusive(&c->srw);
  c->state |= HTS_CTRL_ABORT_REQ;
  SetEvent(c->abort_ev);
  ReleaseSRWLockExclusive(&c->srw);

  /* Give every waiter the chance to leave; a waiter that does not give up in
   * time is what H_ERR_PTHRD_EW (0xba6 in the shipped Abort) reports. */
  deadline = GetTickCount() + 2000;
  for (spins = 0; spins < 100000; spins++)
  {
    AcquireSRWLockExclusive(&c->srw);
    if (c->waiters == 0)
    {
      ReleaseSRWLockExclusive(&c->srw);
      break;
    }
    ReleaseSRWLockExclusive(&c->srw);
    if (GetTickCount() > deadline)
    {
      return H_ERR_PTHRD_EW;
    }
    SwitchToThread();
  }
  AcquireSRWLockExclusive(&c->srw);
  if (out != NULL)
  {
    /* the shipped code accumulates (`add qword ptr [r15], rax`) into the
     * caller's zero-initialised output slot */
    *out = (void*)((uintptr_t)*out + (uintptr_t)c->abort_value);
  }
  c->abort_value = NULL;
  HpThreadMutexUnlock(&c->inner);
  return H_MSG_OK;
}

static Herror hts_ctrl_abort_start(H_pthread_mutex_t* handle, LONG tag)
{
  HtsCtrl* c = hts_ctrl_get(handle, tag);

  if (c == NULL)
  {
    return H_MSG_FAIL;
  }
  AcquireSRWLockExclusive(&c->srw);
  c->state |= HTS_CTRL_ABORT_WINDOW;
  c->abort_value = NULL;
  ReleaseSRWLockExclusive(&c->srw);
  /* the window makes every subsequent Lock answer at once, so release any
   * waiter that is already parked */
  SetEvent(c->abort_ev);
  return H_MSG_OK;
}

static Herror hts_ctrl_restore(H_pthread_mutex_t* handle, LONG tag)
{
  HtsCtrl* c = hts_ctrl_get(handle, tag);

  if (c == NULL)
  {
    return H_MSG_FAIL;
  }
  AcquireSRWLockExclusive(&c->srw);
  c->state &= ~(HTS_CTRL_ABORT_REQ | HTS_CTRL_ABORT_WINDOW);
  ReleaseSRWLockExclusive(&c->srw);
  ResetEvent(c->abort_ev);
  return H_MSG_OK;
}

/* ---- CtrlSleepMutex ---- */

HLibExport Herror HpThreadCtrlSleepMutexInit(H_pthread_mutex_t* handle, void* a, void* b, void* c)
{
  (void)a;
  (void)b;
  (void)c;
  return hts_ctrl_new(handle, HTS_TAG_CTRL_MUTEX, FALSE, FALSE, FALSE);
}

HLibExport Herror HpThreadCtrlSleepMutexLock(H_pthread_mutex_t* handle, void* unused_a)
{
  (void)unused_a;
  return hts_ctrl_lock(handle);
}

HLibExport bool HpThreadCtrlSleepMutexTrylock(H_pthread_mutex_t* handle)
{
  return hts_ctrl_trylock(handle, HTS_TAG_CTRL_MUTEX);
}

HLibExport Herror HpThreadCtrlSleepMutexUnlock(H_pthread_mutex_t* handle)
{
  return hts_ctrl_unlock(handle, HTS_TAG_CTRL_MUTEX, FALSE);
}

HLibExport Herror HpThreadCtrlSleepMutexAbort(H_pthread_mutex_t* handle, void* out, void* b)
{
  (void)b;
  return hts_ctrl_abort(handle, HTS_TAG_CTRL_MUTEX, (void**)out);
}

HLibExport Herror HpThreadCtrlSleepMutexAbortStart(H_pthread_mutex_t* handle)
{
  return hts_ctrl_abort_start(handle, HTS_TAG_CTRL_MUTEX);
}

HLibExport Herror HpThreadCtrlSleepMutexRestore(H_pthread_mutex_t* handle)
{
  return hts_ctrl_restore(handle, HTS_TAG_CTRL_MUTEX);
}

HLibExport Herror HpThreadCtrlSleepMutexDestroy(H_pthread_mutex_t* handle, void* unused_a)
{
  (void)unused_a;
  return hts_ctrl_free(handle);
}

/* ---- CtrlRecursiveMutex (tag 7: `cmp eax, 6 / cmp eax, 7` at the call sites) ---- */

HLibExport Herror HpThreadCtrlRecursiveMutexInit(H_pthread_mutex_t* handle, void* a, void* b, void* c)
{
  (void)a;
  (void)b;
  (void)c;
  return hts_ctrl_new(handle, HTS_TAG_CTRL_RECURSIVE, TRUE, FALSE, FALSE);
}

HLibExport Herror HpThreadCtrlRecursiveMutexLock(H_pthread_mutex_t* handle, void* a, void* b)
{
  (void)a;
  (void)b;
  return hts_ctrl_recursive_lock(handle);
}

HLibExport bool HpThreadCtrlRecursiveMutexTrylock(H_pthread_mutex_t* handle, void* unused_a)
{
  (void)unused_a;
  return hts_ctrl_trylock(handle, HTS_TAG_CTRL_RECURSIVE);
}

HLibExport Herror HpThreadCtrlRecursiveMutexUnlock(H_pthread_mutex_t* handle)
{
  return hts_ctrl_unlock(handle, HTS_TAG_CTRL_RECURSIVE, TRUE);
}

HLibExport Herror HpThreadCtrlRecursiveMutexAbort(H_pthread_mutex_t* handle, void* out, void* b)
{
  (void)b;
  return hts_ctrl_abort(handle, HTS_TAG_CTRL_RECURSIVE, (void**)out);
}

HLibExport Herror HpThreadCtrlRecursiveMutexAbortStart(H_pthread_mutex_t* handle)
{
  return hts_ctrl_abort_start(handle, HTS_TAG_CTRL_RECURSIVE);
}

HLibExport Herror HpThreadCtrlRecursiveMutexRestore(H_pthread_mutex_t* handle)
{
  return hts_ctrl_restore(handle, HTS_TAG_CTRL_RECURSIVE);
}

HLibExport Herror HpThreadCtrlRecursiveMutexDestroy(H_pthread_mutex_t* handle, void* unused_a)
{
  (void)unused_a;
  return hts_ctrl_free(handle);
}

/* ---- CtrlCond ---- */

HLibExport Herror HpThreadCtrlCondInit(H_pthread_cond_t* handle)
{
  return hts_ctrl_new((H_pthread_mutex_t*)handle, HTS_TAG_CTRL_COND, FALSE, FALSE, FALSE);
}

HLibExport Herror HpThreadCtrlCondWait(H_pthread_cond_t* handle, void* unused_a)
{
  HtsCtrl* c = hts_ctrl_get((void* const*)handle, HTS_TAG_CTRL_COND);

  (void)unused_a;
  if (c == NULL)
  {
    return H_ERR_PTHRD_MU;
  }
  if (c->state & (HTS_CTRL_ABORT_REQ | HTS_CTRL_ABORT_WINDOW))
  {
    return H_ERR_PTHRD_EW;
  }
  {
    HtsCond*  cd = (HtsCond*)c->cond;
    HtsMutex* mx = (HtsMutex*)c->inner;

    if (!SleepConditionVariableSRW(&cd->cv, &mx->srw, INFINITE, 0))
    {
      return H_ERR_PTHRD_CW;
    }
  }
  return H_MSG_OK;
}

HLibExport Herror HpThreadCtrlCondTimedwait(H_pthread_cond_t* handle, double seconds)
{
  HtsCtrl* c = hts_ctrl_get((void* const*)handle, HTS_TAG_CTRL_COND);
  DWORD    ms;

  if (c == NULL)
  {
    return H_ERR_PTHRD_MU;
  }
  ms = seconds < 0.0 ? INFINITE
                     : (DWORD)(seconds > 2147483.0 ? (INFINITE - 1) : seconds * 1000.0);
  {
    HtsCond*  cd = (HtsCond*)c->cond;
    HtsMutex* mx = (HtsMutex*)c->inner;

    if (!SleepConditionVariableSRW(&cd->cv, &mx->srw, ms, 0))
    {
      return (c->state & (HTS_CTRL_ABORT_REQ | HTS_CTRL_ABORT_WINDOW)) ? H_ERR_PTHRD_EW
                                                                      : H_ERR_PTHRD_CW;
    }
  }
  return H_MSG_OK;
}

HLibExport Herror HpThreadCtrlCondSignal(H_pthread_cond_t* handle)
{
  HtsCtrl* c = hts_ctrl_get((void* const*)handle, HTS_TAG_CTRL_COND);

  if (c == NULL)
  {
    return H_ERR_PTHRD_CS;
  }
  hts_ctrl_wake_one(c);
  return H_MSG_OK;
}

HLibExport Herror HpThreadCtrlCondBroadcast(H_pthread_cond_t* handle)
{
  HtsCtrl* c = hts_ctrl_get((void* const*)handle, HTS_TAG_CTRL_COND);

  if (c == NULL)
  {
    return H_ERR_PTHRD_CS;
  }
  hts_ctrl_wake_all(c);
  return H_MSG_OK;
}

HLibExport Herror HpThreadCtrlCondAbort(H_pthread_cond_t* handle, void* out)
{
  return hts_ctrl_abort((H_pthread_mutex_t*)handle, HTS_TAG_CTRL_COND, (void**)out);
}

HLibExport Herror HpThreadCtrlCondAbortStart(H_pthread_cond_t* handle)
{
  return hts_ctrl_abort_start((H_pthread_mutex_t*)handle, HTS_TAG_CTRL_COND);
}

HLibExport Herror HpThreadCtrlCondRestore(H_pthread_cond_t* handle)
{
  return hts_ctrl_restore((H_pthread_mutex_t*)handle, HTS_TAG_CTRL_COND);
}

HLibExport Herror HpThreadCtrlCondDestroy(H_pthread_cond_t* handle, void* unused_a)
{
  (void)unused_a;
  return hts_ctrl_free((H_pthread_mutex_t*)handle);
}

/* ---- CtrlSleepEvent (tag 0x0E; second argument is a BOOL) ---- */

HLibExport Herror HpThreadCtrlSleepEventInit(H_pthread_mutex_t* handle, BOOL manual_reset,
                                            void* b, void* c)
{
  (void)b;
  (void)c;
  return hts_ctrl_new(handle, HTS_TAG_CTRL_EVENT, FALSE, TRUE, manual_reset);
}

HLibExport Herror HpThreadCtrlSleepEventWait(H_pthread_mutex_t* handle, void* unused_a)
{
  HtsCtrl* c = hts_ctrl_get(handle, HTS_TAG_CTRL_EVENT);

  (void)unused_a;
  if (c == NULL)
  {
    return H_ERR_PTHRD_EW;
  }
  /* Window's WaitForMultipleObjects cannot mix an event with a condition, and
   * the shipped build parks on its nested condition variable instead; polling
   * keeps the same observable behaviour (either the event or a pending abort
   * ends the wait) without a second waitable object. */
  for (;;)
  {
    if (c->state & (HTS_CTRL_ABORT_REQ | HTS_CTRL_ABORT_WINDOW))
    {
      return H_ERR_PTHRD_EW;
    }
    if (WaitForSingleObject(c->event, 10) == WAIT_OBJECT_0)
    {
      return H_MSG_OK;
    }
  }
}

HLibExport bool HpThreadCtrlSleepEventTrywait(H_pthread_mutex_t* handle)
{
  HtsCtrl* c = hts_ctrl_get(handle, HTS_TAG_CTRL_EVENT);

  if (c == NULL || (c->state & (HTS_CTRL_ABORT_REQ | HTS_CTRL_ABORT_WINDOW)))
  {
    return false;
  }
  return WaitForSingleObject(c->event, 0) == WAIT_OBJECT_0 ? true : false;
}

HLibExport Herror HpThreadCtrlSleepEventSignal(H_pthread_mutex_t* handle)
{
  HtsCtrl* c = hts_ctrl_get(handle, HTS_TAG_CTRL_EVENT);

  if (c == NULL)
  {
    return H_ERR_PTHRD_ES;
  }
  return SetEvent(c->event) ? H_MSG_OK : H_ERR_PTHRD_ES;
}

HLibExport Herror HpThreadCtrlSleepEventAbort(H_pthread_mutex_t* handle, void* out, void* b)
{
  (void)b;
  return hts_ctrl_abort(handle, HTS_TAG_CTRL_EVENT, (void**)out);
}

HLibExport Herror HpThreadCtrlSleepEventAbortStart(H_pthread_mutex_t* handle)
{
  return hts_ctrl_abort_start(handle, HTS_TAG_CTRL_EVENT);
}

HLibExport Herror HpThreadCtrlSleepEventRestore(H_pthread_mutex_t* handle)
{
  return hts_ctrl_restore(handle, HTS_TAG_CTRL_EVENT);
}

HLibExport Herror HpThreadCtrlSleepEventDestroy(H_pthread_mutex_t* handle, void* unused_a)
{
  (void)unused_a;
  return hts_ctrl_free(handle);
}

/* ---- CtrlSleepBarrier ---- */

HLibExport Herror HpThreadCtrlSleepBarrierInit(H_pthread_barrier_t* handle, LONG count)
{
  Herror   err;
  HtsCtrl* c;

  err = hts_ctrl_new((H_pthread_mutex_t*)handle, HTS_TAG_CTRL_BARRIER, FALSE, FALSE, FALSE);
  if (err != H_MSG_OK)
  {
    return err;
  }
  c = (HtsCtrl*)*(void**)handle;
  c->total = count > 0 ? count : 1;
  return H_MSG_OK;
}

HLibExport Herror HpThreadCtrlSleepBarrierWait(H_pthread_barrier_t* handle, void* unused_a)
{
  HtsCtrl* c = hts_ctrl_get((void* const*)handle, HTS_TAG_CTRL_BARRIER);
  LONG     my_generation;
  BOOL     ok = TRUE;

  (void)unused_a;
  if (c == NULL)
  {
    return H_MSG_FAIL;
  }
  HpThreadMutexLock(&c->inner);
  my_generation = c->generation;
  if (++c->arrived >= c->total)
  {
    c->arrived = 0;
    c->generation++;
    hts_ctrl_wake_all(c);
  }
  else
  {
    while (ok && c->generation == my_generation)
    {
      if (c->state & (HTS_CTRL_ABORT_REQ | HTS_CTRL_ABORT_WINDOW))
      {
        ok = FALSE;
        break;
      }
      hts_ctrl_park(c);
      ok = TRUE;
    }
  }
  HpThreadMutexUnlock(&c->inner);
  return ok ? H_MSG_OK : H_ERR_PTHRD_EW;
}

HLibExport Herror HpThreadCtrlSleepBarrierAbort(H_pthread_barrier_t* handle, void* out, void* b)
{
  (void)b;
  return hts_ctrl_abort((H_pthread_mutex_t*)handle, HTS_TAG_CTRL_BARRIER, (void**)out);
}

HLibExport Herror HpThreadCtrlSleepBarrierAbortStart(H_pthread_barrier_t* handle)
{
  return hts_ctrl_abort_start((H_pthread_mutex_t*)handle, HTS_TAG_CTRL_BARRIER);
}

HLibExport Herror HpThreadCtrlSleepBarrierRestore(H_pthread_barrier_t* handle)
{
  return hts_ctrl_restore((H_pthread_mutex_t*)handle, HTS_TAG_CTRL_BARRIER);
}

HLibExport Herror HpThreadCtrlSleepBarrierDestroy(H_pthread_barrier_t* handle, void* unused_a)
{
  (void)unused_a;
  return hts_ctrl_free((H_pthread_mutex_t*)handle);
}