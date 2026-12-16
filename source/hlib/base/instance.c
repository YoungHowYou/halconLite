/*****************************************************************************
 * instance.c
 *****************************************************************************
 *
 * Project:     HalconLite
 * Description: HALCON operator call instances (Hproc_handle): thread local
 *              lookup, creation, usage counting and destruction.
 *
 * Reconstructed from the shipped halcon.dll:
 *
 *   HTSProcHandle @0x180837580
 *     if (!g_ts_ready) return NULL;
 *     return TlsGetValue(g_ts_index);
 *
 *   HGetHProc @0x180835b80
 *     tls = TlsGetValue(g_ts_index);
 *     if (!g_ready || tls == NULL) -> full creation path
 *     if (tls->ctx->refcount == 0) tls->creator = proc_index;
 *     tls->ctx->refcount++;
 *     tls->p58 = 0;
 *     *ph = tls;  return H_MSG_OK;
 *
 *   HPutHProc @0x180836500
 *     if (TlsGetValue(g_ts_index) == ph) { ph->ctx->refcount--; ph->p58 = 1; }
 *     else -> release path for a foreign instance
 *
 *   HCreateHProc @0x180837b00 / instance factory @0x180837f40
 *     0x60 byte instance (zeroed, [+0x58] = 0) + 0xb68 byte context (zeroed),
 *     linked into the global instance list and stored in the thread slot.
 *
 * The instance list and the thread slot are the only global state; both are
 * guarded by a critical section here (the shipped code uses its own mutex).
 */

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#pragma warning(disable : 5105)
#include <windows.h>

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "Halcon.h"
#include "hlib/HInstance.h"

#include "hproc_internal.h"

extern void HtsInstallSegvReporter(void);
#include "hlib/HpThread.h"

/* TSPSysInfo node layout, see HtsTspsNew. */
/* Size of the instance private block kept in HProcInstance::p28. */
#define HTS_P28_SIZE      0x100
/* Global-variable arena behind p50: the shipped accessor indexes up to
   0x88A8, so leave one row of slack. */
#define HTS_P50_SIZE      0x9000
/* Mutex handles inside that block, from HErrText and the extended error record. */
#define HTS_P28_TEXT_LOCK 0xA8
#define HTS_P28_EXT_LOCK  0xD0

#define HTS_TSPS_SIZE   0x90
#define HTS_TSPS_NEXT   0x80
#define HTS_TSPS_HANDLE 0x88

static DWORD           g_ts_index;
static volatile LONG   g_ts_ready;     /* mirrors the shipped ready flag     */
static HProcInstance*  g_instance_head;
static CRITICAL_SECTION g_lock;
static INIT_ONCE       g_lock_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK HtsInitLock(PINIT_ONCE once, PVOID param, PVOID* ctx)
{
  (void)once;
  (void)param;
  (void)ctx;
  InitializeCriticalSection(&g_lock);
  return TRUE;
}

static void HtsLock(void)
{
  InitOnceExecuteOnce(&g_lock_once, HtsInitLock, NULL, NULL);
  EnterCriticalSection(&g_lock);
}

static void HtsUnlock(void)
{
  LeaveCriticalSection(&g_lock);
}

/* Lazily allocate the thread slot index, mirroring the shipped ready flag. */
static bool HtsEnsureReady(void)
{
  if (g_ts_ready)
    return true;
  HtsLock();
  if (!g_ts_ready)
  {
    g_ts_index = TlsAlloc();
    if (g_ts_index != TLS_OUT_OF_INDEXES)
      g_ts_ready = 1;
  }
  HtsUnlock();
  return g_ts_ready != 0;
}

/* ------------------------------------------------------------------------- */
/* TSPSysInfo handle stack                                                   */
/* ------------------------------------------------------------------------- */

/* A node is opaque except for two slots the shipped bodies actually touch:

       +0x30   flags, bit 5 is the quiet bit dispatch.c reads
       +0x80   next, the node below this one on the thread's stack
       +0x88   the handle value this node reports

   HPushTSPSysInfoHandle @0x837a40 stores the old top into +0x80 and makes the
   pushed node the new top; HPopTSPSysInfoHandle @0x83bb80 walks +0x80 back and
   returns the +0x88 value after clearing +0x80; HCearTSPSysInfoHandle only
   clears +0x88.  Nothing else in the shipped code looks inside, so the size is
   padded to cover 0x88 plus a pointer. */
static void* HtsTspsNew(void)
{
  unsigned char* node = (unsigned char*)calloc(1, HTS_TSPS_SIZE);

  if (node != NULL)
    *(void**)(node + HTS_TSPS_HANDLE) = node;
  return node;
}

/* The p28 block carries two initialised mutexes. Creating and destroying them
   on every operator call dominated the cost of a dispatch: a script that makes
   a few million tuple operator calls (test_jit_speedup.hdev does) spent most of
   its time in HpThreadMutexInit/HpThreadMutexDestroy rather than on arithmetic.
   One spare block is kept per thread and its mutexes are carried over, so the
   kernel objects are created once. */
static __declspec(thread) void* t_p28_spare;

static void* HtsP28Acquire(void)
{
  void* p = t_p28_spare;

  if (p == NULL)
    return NULL;
  t_p28_spare = NULL;
  {
    H_pthread_mutex_t tl = *(H_pthread_mutex_t*)((char*)p + HTS_P28_TEXT_LOCK);
    H_pthread_mutex_t el = *(H_pthread_mutex_t*)((char*)p + HTS_P28_EXT_LOCK);

    memset(p, 0, HTS_P28_SIZE);
    *(H_pthread_mutex_t*)((char*)p + HTS_P28_TEXT_LOCK) = tl;
    *(H_pthread_mutex_t*)((char*)p + HTS_P28_EXT_LOCK)  = el;
  }
  *(int32_t*)p = H_MSG_OK;
  return p;
}

static HProcInstance* HtsAllocInstance(void)
{
  HProcInstance* proc = (HProcInstance*)malloc(sizeof(HProcInstance));
  HProcContext*  ctx  = (HProcContext*)malloc(sizeof(HProcContext));
  if (proc == NULL || ctx == NULL)
  {
    free(proc);
    free(ctx);
    return NULL;
  }
  memset(proc, 0, sizeof(*proc));
  memset(ctx, 0, sizeof(*ctx));
  proc->ctx = ctx;

  /* p28 -- the stop flag this instance owns.
   *
   * HProcSetStop @0x845380 walks the instance list and, for every entry, loads
   * [entry+0x28] and runs
   *
   *     8453C0  mov  eax, 2
   *     8453C9  lock cmpxchg dword ptr [rdi], ecx
   *
   * so +0x28 must point at a dword whose initial value is H_MSG_OK.  cmpxchg
   * only stores when the old value still equals the expected 2, which makes a
   * repeated stop request idempotent and lets an operator that already consumed
   * the flag keep it.  A null +0x28 would fault inside the lock, which is why
   * the shipped instances always own one. */
  {
    /* p28 -- the instance's private block.
     *
     * Three shipped readers pin its layout from their own offsets:
     *
     *   HProcSetStop @0x845380        lock cmpxchg dword ptr [p28], mode
     *   HcPreCall                     ((unsigned char*)p28)[4] = 1
     *   HErrText @0x88b500            byte at p28+0x98, char* at p28+0xa0,
     *                                 mutex at p28+0xa8
     *   HSetExtendedErrorInfo         flags at p28+0xb0, mutex at p28+0xd0
     *
     * so the block starts with the stop mode and reaches at least 0xd8 bytes.
     * The shipped allocator (FUN_180837f40) only reveals that the instance
     * itself is 0x60 bytes and the context 0xb68; it does not name this block's
     * size. This tree therefore allocates a rounded 0x100, which covers every
     * offset any shipped body has been seen to touch, and zeroes it so the
     * error slots start empty.
     *
     * An earlier version of this file allocated eight bytes here, which was
     * enough for the two stop-flag writes but would have been written past its
     * end by the error paths as soon as they were implemented. */
    void* priv     = HtsP28Acquire();
    int   new_priv = (priv == NULL);

    if (priv == NULL)
      priv = calloc(1, HTS_P28_SIZE);
    if (priv == NULL)
    {
      free(proc);
      free(ctx);
      return NULL;
    }
    *(int32_t*)priv = H_MSG_OK;

    /* Two of the block's slots are mutex handles rather than plain words, and a
       zeroed handle is not the same thing as an initialised one: the shipped
       lock answers H_ERR_PTHRD_ML (2975) for a null handle, which is exactly
       what HSetExtendedErrorInfo returned before these two calls were added.
       The text lock guards HErrText's slots, the other guards the extended
       error record. */
    if (new_priv &&
        (HpThreadMutexInit((H_pthread_mutex_t*)((char*)priv + HTS_P28_TEXT_LOCK))
             != H_MSG_OK
         || HpThreadMutexInit(
                (H_pthread_mutex_t*)((char*)priv + HTS_P28_EXT_LOCK)) !=
                H_MSG_OK))
    {
      free(priv);
      free(ctx);
      free(proc);
      return NULL;
    }
    proc->p28 = priv;
  }

  /* p48 -- the top of this thread's TSPSysInfo handle stack.
   *
   * HCreateTSPSysInfoHandle reads it, HPushTSPSysInfoHandle overwrites it and
   * HPopTSPSysInfoHandle walks it, so a thread always needs a live root: the
   * create path does `*(node + 0x88) = node` without a null check, which faults
   * on an empty root. dispatch.c also reads byte 0x30 of it for the quiet bit. */
  proc->p48 = HtsTspsNew();
  if (proc->p48 == NULL)
  {
    free(proc->p28);
    free(ctx);
    free(proc);
    return NULL;
  }

  /* p50 -- the global-variable arena.
   *
   * HAccessGlVar reaches its per-context variables through p50 with offsets up to
   * 0x88A8, laid out as a sequence of 0x400 byte rows, so the block has to be at
   * least that large and zero filled. The shipped runtime receives this block from
   * its instance setup; HalconLite allocates it here because nothing else creates
   * one, and a null p50 would fault on the first access. */
  /* calloc of this block is cheap on Windows (zero pages), and reusing it with a
     memset measured slower, so it is not pooled. */
  proc->p50 = calloc(1, HTS_P50_SIZE);
  if (proc->p50 == NULL)
  {
    free(proc->p48);
    free(proc->p28);
    free(ctx);
    free(proc);
    return NULL;
  }

  /* The context keeps a base pointer in front of each control parameter array
     so that the shipped stores can reach a slot as (*(ctx+0x660))[par]:
       0x1808382b8  mov [ctx+0x100], ctx+0x108
       0x1808386d3  mov [ctx+0x660], ctx+0x668 */
  *(void**)(void*)((unsigned char*)ctx + HPROC_CTX_IN_CTRL_BASE) =
      (unsigned char*)ctx + HPROC_CTX_IN_CTRL_PTR;
  *(void**)(void*)((unsigned char*)ctx + HPROC_CTX_OUT_CTRL_BASE) =
      (unsigned char*)ctx + HPROC_CTX_OUT_CTRL_PTR;

  /* Every instance starts with a private DB; HPutHProc writes its active
     objects back to the global DB. */
  if (DBInitHandle((Hproc_handle)proc, false) != H_MSG_OK)
  {
    free(proc->p50);
    free(proc->p48);
    free(proc->p28);
    free(ctx);
    free(proc);
    return NULL;
  }
  return proc;
}

extern Herror HLIClearAllIOCT(Hproc_handle proc);
extern HLibExport Herror HMemResetHandle(Hproc_handle proc, int mode);

static Herror HtsResetInstance(HProcInstance* proc, int32_t current_idx)
{
  HProcContext* ctx;

  if (proc == NULL || (ctx = proc->ctx) == NULL)
    return H_MSG_FAIL;
  memset(ctx, 0, HPROC_CTX_IN_CTRL_BASE);
  memset((unsigned char*)ctx + HPROC_CTX_OUT_OBJ_DATA, 0,
         HPROC_CTX_OUT_CTRL_BASE - HPROC_CTX_OUT_OBJ_DATA);
  proc->creator = (uint32_t)current_idx;
  proc->p58 = 0;
  return H_MSG_OK;
}

static Herror HtsFinishInstance(HProcInstance* proc, Herror proc_result)
{
  Herror err;
  bool db_on = false;

  err = HDataBaseState(&db_on);
  if (err != H_MSG_OK)
    return err;
  if (db_on)
  {
    err = DBCloseHandle((Hproc_handle)proc);
    if (err == H_MSG_OK)
      err = DBInitHandle((Hproc_handle)proc, false);
  }
  else
    err = DBWriteBackHandle((Hproc_handle)proc);
  if (err != H_MSG_OK)
    return err;
  err = HMemResetHandle((Hproc_handle)proc, proc_result);
  if (err != H_MSG_OK)
    return err;
  return HLIClearAllIOCT((Hproc_handle)proc);
}

static void HtsFreeInstance(HProcInstance* proc)
{
  if (proc == NULL)
    return;
  if (proc->p28 != NULL)
  {
    /* Keep one block per thread with its mutexes alive; the next dispatch on
       this thread reuses them instead of creating new kernel objects. */
    if (t_p28_spare == NULL)
    {
      t_p28_spare = proc->p28;
      proc->p28   = NULL;
    }
    else
    {
      (void)HpThreadMutexDestroy(
          (H_pthread_mutex_t*)((char*)proc->p28 + HTS_P28_TEXT_LOCK));
      (void)HpThreadMutexDestroy(
          (H_pthread_mutex_t*)((char*)proc->p28 + HTS_P28_EXT_LOCK));
    }
  }
  free(proc->p50);
  proc->p50 = NULL;

  while (proc->p48 != NULL)
  {
    void* next = *(void**)((char*)proc->p48 + HTS_TSPS_NEXT);

    free(proc->p48);
    proc->p48 = next;
  }
  (void)DBCloseHandle((Hproc_handle)proc);
  free(proc->ctx);
  free(proc->p28);
  free(proc);
}

/* ------------------------------------------------------------------------- */
/* exported surface                                                          */
/* ------------------------------------------------------------------------- */

Hproc_handle HTSProcHandle(void)
{
  if (!g_ts_ready)
    return NULL;
  return (Hproc_handle)TlsGetValue(g_ts_index);
}

Hproc_handle HTSHProcIndepend(int op_id)
{
  HProcInstance* proc;

  if (!g_ts_ready)
    return NULL;
  proc = (HProcInstance*)TlsGetValue(g_ts_index);
  if (proc == NULL)
    return NULL;
  proc->creator = (uint32_t)op_id;
  return (Hproc_handle)proc;
}

/* MSVC C++ exception code: dev_update_pc and friends are reported through
   HDevEngineException, i.e. a plain C++ throw inside hdevenginecpp.dll, so a
   vectored handler sees the frames and the throw site without a debugger. */
#define HTS_CXX_EXCEPTION 0xE06D7363u

static LONG CALLBACK HtsCxxVeh(EXCEPTION_POINTERS* ep)
{
  char const* lp = getenv("HTS_CXX_LOG");

  if (lp != NULL && lp[0] != 0 &&
      ep->ExceptionRecord->ExceptionCode == HTS_CXX_EXCEPTION)
  {
    void*  frames[40];
    USHORT n = 0;
    FILE*  f;
    USHORT i;

    n = CaptureStackBackTrace(0, 40, frames, NULL);
    f = fopen(lp, "a");
    if (f != NULL)
    {
      HMODULE self = NULL;

      GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                             GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         (LPCSTR)(void*)&HtsCxxVeh, &self);
      fprintf(f, "CXX throw (code=%08x) self=%p\n",
              (unsigned)ep->ExceptionRecord->ExceptionCode, (void*)self);
      for (i = 0; i < n; i++)
      {
        HMODULE m = NULL;
        char    path[MAX_PATH];
        char*   base_name;
        char*   q;

        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                   GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               (LPCSTR)frames[i], &m))
        {
          path[0] = 0;
          GetModuleFileNameA(m, path, (DWORD)sizeof(path));
          base_name = path;
          for (q = path; *q != 0; q++)
            if (*q == '\\' || *q == '/')
              base_name = q + 1;
          fprintf(f, "  [%02u] %s+0x%llx\n", i, base_name,
                  (unsigned long long)((char*)frames[i] - (char*)m));
        }
        else
          fprintf(f, "  [%02u] %p\n", i, frames[i]);
      }
      fprintf(f, "--\n");
      fflush(f);
      fclose(f);
    }
  }
  return EXCEPTION_CONTINUE_SEARCH;
}

static void HtsCxxInstall(void)
{
  static int enabled = -1;

  if (enabled < 0)
  {
    enabled = getenv("HTS_CXX_LOG") != NULL;
    if (enabled)
      AddVectoredExceptionHandler(1, HtsCxxVeh);
  }
}

static void HtsTrace2(char const* what, int a, int b)
{
  static int enabled = -1;
  static char const* lp;

  if (enabled < 0)
  {
    lp = getenv("HTS_ENTRY_LOG");
    enabled = lp != NULL && lp[0] != 0;
  }
  if (!enabled)
    return;
  {
    FILE* f = fopen(lp, "a");

    if (f != NULL)
    {
      fprintf(f, "%s a=%d b=%d\n", what, a, b);
      fclose(f);
    }
  }
}

Herror HCreateHProc(int32_t current_idx, Hproc_handle* proc_handle)
{
  HtsCxxInstall();
  HtsTrace2("HCreateHProc", current_idx, 0);
  HtsInstallSegvReporter();
  HProcInstance* proc;
  Herror err;

  if (proc_handle == NULL)
    return H_MSG_FAIL;
  *proc_handle = NULL;
  if (!HtsEnsureReady())
    return H_MSG_FAIL;

  proc = (HProcInstance*)TlsGetValue(g_ts_index);
  if (proc != NULL)
  {
    if (proc->ctx->refcount == 0)
    {
      err = HtsResetInstance(proc, current_idx);
      if (err != H_MSG_OK)
        return err;
      proc->ctx->refcount = 1;
      proc->p58 = 0;
      *proc_handle = (Hproc_handle)proc;
      return H_MSG_OK;
    }
    /* A call is already in flight on this thread (an expression inside the
       argument list calls another operator).  The shipped runtime hands the
       nested call an instance of its own -- popped from the free list or
       freshly allocated -- so the nested dispatch runs the new opid instead
       of re-entering the outer one; FUN_180843240 links parent and child
       there.  Returning the live instance with only its refcount raised
       leaves creator at the outer opid and CCallHProc dispatches the wrong
       body (measured: tuple_neg(-8) inside move_region staging executed
       move_region with the neg argument as its Row parameter). */
    {
      HProcInstance* child = HtsAllocInstance();

      if (child == NULL)
        return H_MSG_FAIL;
      child->creator       = (uint32_t)current_idx;
      child->ctx->refcount = 1;
      child->p10           = proc; /* the parent this child returns the slot to */

      HtsLock();
      child->succ = g_instance_head;
      if (g_instance_head != NULL)
        g_instance_head->pred = child;
      g_instance_head = child;
      HtsUnlock();

      if (!TlsSetValue(g_ts_index, child))
      {
        HtsLock();
        if (child->pred != NULL)
          child->pred->succ = child->succ;
        else
          g_instance_head = child->succ;
        if (child->succ != NULL)
          child->succ->pred = child->pred;
        HtsUnlock();
        HtsFreeInstance(child);
        return H_MSG_FAIL;
      }
      *proc_handle = (Hproc_handle)child;
      return H_MSG_OK;
    }
  }

  proc = HtsAllocInstance();
  if (proc == NULL)
    return H_MSG_FAIL;

  /* 0x1808432d2  mov dword ptr [rsi+0x18], edi  -- rsi is the instance and
     edi the operator index, so the id really lands in +0x18 (not +0x1c).
     CCallHProc reads it back with `movsxd rbp,[rdi+0x18]` @0x180750c5d. */
  proc->creator = (uint32_t)current_idx;
  proc->ctx->refcount = 1;

  HtsLock();
  proc->succ = g_instance_head;
  if (g_instance_head != NULL)
    g_instance_head->pred = proc;
  g_instance_head = proc;
  HtsUnlock();

  if (!TlsSetValue(g_ts_index, proc))
  {
    HtsLock();
    if (proc->pred != NULL)
      proc->pred->succ = proc->succ;
    else
      g_instance_head = proc->succ;
    if (proc->succ != NULL)
      proc->succ->pred = proc->pred;
    HtsUnlock();
    HtsFreeInstance(proc);
    return H_MSG_FAIL;
  }
  *proc_handle = (Hproc_handle)proc;
  return H_MSG_OK;
}

/* A nested child (p10 names its parent) gave the thread slot to its
   descendant for the duration of the nested call; hand the slot back,
   unlink it and free it.  Top level instances stay in the slot with
   refcount 0 for the next reuse, like the shipped runtime keeps them. */
static void HtsReleaseNested(HProcInstance* proc)
{
  HProcInstance* parent = (HProcInstance*)proc->p10;

  if (TlsGetValue(g_ts_index) == (void*)proc)
    TlsSetValue(g_ts_index, parent);

  HtsLock();
  if (proc->pred != NULL)
    proc->pred->succ = proc->succ;
  else if (g_instance_head == proc)
    g_instance_head = proc->succ;
  if (proc->succ != NULL)
    proc->succ->pred = proc->pred;
  HtsUnlock();

  proc->p10 = NULL;
  HtsFreeInstance(proc);
}

Herror HDeleteHProc(Hproc_handle proc_handle, bool last, Herror proc_result)
{
  HProcInstance* proc = (HProcInstance*)proc_handle;

  Herror err;
  if (proc == NULL || proc->ctx == NULL)
    return H_MSG_FAIL;
  if (!last)
  {
    if (proc->ctx->refcount > 0)
      proc->ctx->refcount--;
    if (proc->ctx->refcount != 0)
      return H_MSG_OK;
    err = HtsFinishInstance(proc, proc_result);
    if (proc->p10 != NULL)
      HtsReleaseNested(proc);
    return err;
  }
  err = HtsFinishInstance(proc, proc_result);
  if (err != H_MSG_OK)
    return err;

  if (proc->p10 != NULL)
  {
    HtsReleaseNested(proc);
    return H_MSG_OK;
  }

  if ((HProcInstance*)TlsGetValue(g_ts_index) == proc)
    TlsSetValue(g_ts_index, NULL);

  HtsLock();
  if (proc->pred != NULL)
    proc->pred->succ = proc->succ;
  else if (g_instance_head == proc)
    g_instance_head = proc->succ;
  if (proc->succ != NULL)
    proc->succ->pred = proc->pred;
  HtsUnlock();

  HtsFreeInstance(proc);
  return H_MSG_OK;
}

Herror HGetHProc(int32_t proc_index, Hproc_handle* ph)
{
  HtsInstallSegvReporter();
  HProcInstance* proc;

  if (ph == NULL)
    return H_MSG_FAIL;
  *ph = NULL;

  if (!g_ts_ready)
    return HCreateHProc(proc_index, ph);

  proc = (HProcInstance*)TlsGetValue(g_ts_index);
  if (proc == NULL)
    return HCreateHProc(proc_index, ph);

  if (proc->ctx->refcount == 0)
  {
    Herror err = HtsResetInstance(proc, proc_index);
    if (err != H_MSG_OK)
      return err;
    proc->ctx->refcount = 1;
  }
  else
    proc->ctx->refcount++;
  proc->p58 = 0;
  *ph = (Hproc_handle)proc;
  return H_MSG_OK;
}

Herror HPutHProc(Hproc_handle proc_handle)
{
  HProcInstance* proc = (HProcInstance*)proc_handle;

  if (proc == NULL)
    return H_MSG_FAIL;
  {
    Herror err = DBWriteBackHandle(proc_handle);
    if (err != H_MSG_OK)
      return err;
  }

  if ((HProcInstance*)TlsGetValue(g_ts_index) == proc)
  {
    if (proc->ctx->refcount > 0)
      proc->ctx->refcount--;
    proc->p58 = 1;
    return H_MSG_OK;
  }

  /* Foreign instance: only the usage counter is released, the instance
     itself stays owned by the thread that created it. */
  if (proc->ctx->refcount > 0)
    proc->ctx->refcount--;
  proc->p58 = 1;
  return H_MSG_OK;
}

/* HPHGet_proc_index -- the operator index that owns this call instance.
   halconcpp uses it to build the error message after a failure. */
HLibExport int32_t HPHGet_proc_index(Hproc_handle proc_handle)
{
  HProcInstance* proc = (HProcInstance*)proc_handle;

  return proc != NULL ? (int32_t)proc->creator : 0;
}

/* HProcSetStop @0x180845380.

   Takes the instance lock, then walks the global instance list and applies
   `lock cmpxchg [entry+0x28], mode` with 2 as the expected value, so only an
   instance that is still OK is stopped.  The walk is bounded by the list, not by
   a count, and the shipped tail leaves the lock again before returning H_MSG_OK.

   The shipped traversal stops when the next node's +0x08 is zero, which reads
   like a sentinel-terminated ring; this tree keeps a plain singly linked list, so
   the loop simply follows succ until it runs out.  Both visit every instance
   exactly once, which is the observable behaviour that matters. */
Herror HProcSetStop(int mode)
{
  HProcInstance* proc;

  HtsLock();
  for (proc = g_instance_head; proc != NULL;
       proc = (HProcInstance*)proc->succ)
  {
    if (proc->p28 != NULL)
      InterlockedCompareExchange((volatile LONG*)proc->p28, (LONG)mode,
                                 (LONG)H_MSG_OK);
  }
  HtsUnlock();
  return H_MSG_OK;
}

/* HCreateTSPSysInfoHandle @0x8379c0.

   Reads the thread's current top, makes the node point at itself through +0x88
   and answers that node as the handle. The shipped body does the same after
   borrowing a temporary HProc when the thread has none, and deletes that
   temporary before returning; here the instance already owns a root, so only
   the self-reference is left to do. */
HLibExport void* HCreateTSPSysInfoHandle(void)
{
  HProcInstance* proc = (HProcInstance*)HTSProcHandle();

  if (proc == NULL)
    return NULL;
  if (proc->p48 == NULL)
    proc->p48 = HtsTspsNew();
  if (proc->p48 == NULL)
    return NULL;
  *(void**)((char*)proc->p48 + HTS_TSPS_HANDLE) = proc->p48;
  return proc->p48;
}

/* HPushTSPSysInfoHandle @0x837a40 -- link the new node under the current top and
   make it the top. The shipped body does this with the same temporary-HProc
   dance as the create path when the thread has no instance yet. */
HLibExport Herror HPushTSPSysInfoHandle(void* handle)
{
  HProcInstance* proc = (HProcInstance*)HTSProcHandle();

  if (proc == NULL || handle == NULL)
    return H_MSG_FAIL;
  *(void**)((char*)handle + HTS_TSPS_NEXT) = proc->p48;
  proc->p48 = handle;
  return H_MSG_OK;
}

/* HPopTSPSysInfoHandle @0x83bb80 -- answers zero when there is nothing to pop,
   which happens both on an empty thread slot and when the top node has no node
   beneath it. Otherwise the top is unlinked, its +0x80 cleared and the +0x88
   value of the popped node returned. */
HLibExport void* HPopTSPSysInfoHandle(void)
{
  HProcInstance* proc = (HProcInstance*)HTSProcHandle();
  void*          node;
  void*          next;
  void*          handle;

  if (proc == NULL || proc->p48 == NULL)
    return NULL;
  node = proc->p48;
  next = *(void**)((char*)node + HTS_TSPS_NEXT);
  if (next == NULL)
    return NULL;
  handle = *(void**)((char*)node + HTS_TSPS_HANDLE);
  proc->p48 = next;
  *(void**)((char*)node + HTS_TSPS_NEXT) = NULL;
  return handle;
}

/* HClearTSPSysInfoHandle @0x83bc00 is two instructions: clear +0x88, answer
   H_MSG_OK. The null guard is ours; the shipped body would fault. */
HLibExport Herror HClearTSPSysInfoHandle(void* handle)
{
  if (handle != NULL)
    *(void**)((char*)handle + HTS_TSPS_HANDLE) = NULL;
  return H_MSG_OK;
}

/* HHandleToLong @0x85FD40.

   Answers the handle pointer itself as a long, which is what makes a handle
   usable as a dictionary key or a tuple element of type long. There is one
   side effect: when the instance's TSPS node carries a non-zero byte at +0x4C the
   handle is tagged before it is returned, so the runtime can tell later that this
   handle was handed out as a long.

   A NULL handle answers 0 without fetching anything. When the caller passes no
   instance one is fetched for the duration of the call and released again, and a
   failure at either point is returned as the result.

   This tree zeroes every TSPS node, so +0x4C is always zero and the tag is never
   written -- which is exactly the branch the shipped body takes for such an
   instance. */
HLibExport Hlong HHandleToLong(Hproc_handle proc, void* handle)
{
  Hproc_handle local = proc;
  bool         owned = false;
  Herror       err;

  if (handle == NULL)
    return 0;

  if (proc == NULL)
  {
    err = HGetHProc(0xffffffff, &local);
    if (err != H_MSG_OK)
      return (Hlong)err;
    owned = true;
  }

  {
    HProcInstance* inst = (HProcInstance*)local;

    if (inst != NULL && inst->p48 != NULL
        && *(char const*)((char const*)inst->p48 + 0x4C) != (char)0)
      (void)InterlockedOr8((volatile char*)((char*)handle + 0x14), 1);
  }

  if (owned)
  {
    err = HPutHProc(local);
    if (err != H_MSG_OK)
      return (Hlong)err;
  }
  return (Hlong)(INT4_8)(intptr_t)handle;
}

/* HGetRecHProc @0x835740 (537 bytes).

   The shipped body first asks thread local storage whether the calling thread
   already owns an instance it can reuse:

       if (!ready || (tls = HpThreadGetSpecific(key)) == 0
           || tls->ctx->refcount != 0)
           return HCreateHProc(idx, out);
       tls->creator = idx;  tls->ctx->refcount = 1;  tls->p58 = 0;
       *out = tls;
       ... record timer bookkeeping from the operator table ...

   This tree keeps no reusable per-thread instance, so the first test is always
   taken and every call creates one -- the same answer the shipped body gives on a
   thread that has not run an operator yet. The operator timer table the tail reads
   does not exist here either, which is the second reason to stop at that branch. */
HLibExport Herror HGetRecHProc(int32_t idx, Hproc_handle* out)
{
  return HCreateHProc(idx, out);
}

/* HMemResetHandle @0x7d8fc0 releases temporary blocks left by an operator.
   Mode 2 clears the whole chain; the other modes retain the oldest block. */
HLibExport Herror HMemResetHandle(Hproc_handle proc, int mode)
{
  HProcInstance* inst = (HProcInstance*)proc;
  if (inst == NULL || inst->ctx == NULL)
    return H_MSG_FAIL;
  if (mode == 2)
    return HXFreeAllTmp(proc, "../../source/hlib/base/CORE1.c", 0x7d8fc0);
  while (inst->ctx->tmp_blocks != NULL &&
         *(void**)inst->ctx->tmp_blocks != NULL)
  {
    void* block = inst->ctx->tmp_blocks;
    Herror err = HXFreeTmp(proc, (unsigned char*)block + 0x10,
                           "../../source/hlib/base/CORE1.c", 0x7d8fc0);
    if (err != H_MSG_OK)
      return err;
  }
  return H_MSG_OK;
}
