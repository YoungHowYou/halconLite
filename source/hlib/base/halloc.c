/*****************************************************************************
 * halloc.c -- HX allocation layer of halcon.dll
 *****************************************************************************
 *
 * Project:     HalconLite
 * Description: The allocation primitives the whole runtime shares.
 *
 * Recovered from the shipped halcon.dll (see docs/decomp/halcon.dll):
 *
 *   HctCreateArray @0x180861300
 *     size = elem_size * capacity + 0x10
 *     HXAllocGeneral(proc, type, size, &p, "file", 0x7a0)
 *     p->[0]     = 1                  ; refcount of the tuple element block
 *     tuple->elem = p + 0x10
 *     tuple->flags = 3                ; OWNED | SHARED
 *
 *   HctFreeArray   @0x180869800
 *     HXFreeGeneral(proc, elem[i])    ; every element on its own
 *     HXFreeGeneral(proc, elem - 0x10)
 *
 *   HXFreeGeneral @0x1807cebc0
 *     hdr = (char*)mem - 0x10
 *     flags = *(size_t*)hdr
 *     if (flags & 0xc00000) { ... memcheck / clear / trace variants ... }
 *     else                  { ordinary release }
 *
 * So a payload always carries a 16 byte header in front of it and halconc.dll
 * never allocates tuple memory itself -- F_destroy_tuple forwards to
 * HctFreeArray.  HalconLite keeps the same split: the header below is the
 * allocation record, and every block that halconc releases through
 * HXFreeGeneral was handed out here.
 *
 * The flag variants of the shipped allocator (memcheck, clear-on-alloc, trace)
 * are not reproduced; flags stays 0, which is the ordinary release path.
 *
 *****************************************************************************/

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"

#include "hlib/HAlloc.h"
#include "hlib/DBNew.h"
#include "HMacro.h"
#include "hproc_internal.h"

#define HX_BLOCK_MAGIC 0x484C4B42u /* 'HLKB' */

LONG64 g_db_image_payload_live = 0;
LONG64 g_db_obj_create = 0;
LONG64 g_db_obj_retire = 0;
LONG64 g_db_img_create = 0;
LONG64 g_db_img_retire = 0;
LONG64 g_hx_alloc_calls = 0;
LONG64 g_hx_free_calls = 0;
LONG64 g_hx_live_bytes = 0;
LONG64 g_hx_alloc_bytes = 0;

static void hx_report(void)
{
  FILE* f;
  if (getenv("HTS_ALLOC_TRACK") == NULL)
    return;
  f = fopen("alloc_report.txt", "w");
  if (f == NULL)
    return;
  fprintf(f, "hx_alloc_calls=%lld hx_free_calls=%lld live_bytes=%lld image_payload_live=%lld\n",
          (long long)g_hx_alloc_calls, (long long)g_hx_free_calls,
          (long long)g_hx_live_bytes, (long long)g_db_image_payload_live);
  fprintf(f, "db_obj_create=%lld db_obj_retire=%lld db_img_create=%lld db_img_retire=%lld\n",
          (long long)g_db_obj_create, (long long)g_db_obj_retire,
          (long long)g_db_img_create, (long long)g_db_img_retire);
  fclose(f);
}

/* Live counters for a host that needs to watch one workload pass (a driver
   looping over a procedure, an acceptance run, ...): hx_report only writes at
   process exit, which hides a value that grows for the whole run. */
HLibExport void HtsRuntimeStats(LONG64* live_bytes, LONG64* image_live,
                                LONG64* image_create, LONG64* image_retire,
                                LONG64* object_create, LONG64* object_retire)
{
  if (live_bytes != NULL)
    *live_bytes = g_hx_live_bytes;
  if (image_live != NULL)
    *image_live = g_db_image_payload_live;
  if (image_create != NULL)
    *image_create = g_db_img_create;
  if (image_retire != NULL)
    *image_retire = g_db_img_retire;
  if (object_create != NULL)
    *object_create = g_db_obj_create;
  if (object_retire != NULL)
    *object_retire = g_db_obj_retire;
}

HLibExport void hts_track_alloc(size_t sz)
{
  InterlockedIncrement64((volatile LONG64*)&g_hx_alloc_calls);
  InterlockedExchangeAdd64((volatile LONG64*)&g_hx_live_bytes, (LONG64)sz);
  InterlockedExchangeAdd64((volatile LONG64*)&g_hx_alloc_bytes, (LONG64)sz);
}

HLibExport void hts_track_free_size(size_t sz)
{
  InterlockedIncrement64((volatile LONG64*)&g_hx_free_calls);
  InterlockedExchangeAdd64((volatile LONG64*)&g_hx_live_bytes, -(LONG64)sz);
}

HLibExport void* hts_malloc_tracked(size_t sz)
{
  void* p = malloc(sz);
  if (p != NULL && getenv("HTS_ALLOC_TRACK") != NULL)
    hts_track_alloc(sz);
  return p;
}

HLibExport void* hts_calloc_tracked(size_t n, size_t sz)
{
  void* p = calloc(n, sz);
  if (p != NULL && getenv("HTS_ALLOC_TRACK") != NULL)
    hts_track_alloc(n * sz);
  return p;
}

HLibExport void* hts_realloc_tracked(void* p, size_t sz)
{
  size_t old = 0;
  int    track = getenv("HTS_ALLOC_TRACK") != NULL;
  void*  q;
  if (p != NULL && track)
    old = _msize(p);
  q = realloc(p, sz);
  if (q != NULL && track)
  {
    if (old)
      hts_track_free_size(old);
    hts_track_alloc(sz);
  }
  return q;
}

HLibExport void hts_free_tracked(void* p)
{
  if (p != NULL && getenv("HTS_ALLOC_TRACK") != NULL)
    hts_track_free_size(_msize(p));
  free(p);
}

void hx_report_register_atexit(void)
{
  static int done = 0;
  if (!done)
  {
    done = 1;
    atexit(hx_report);
  }
}

/* The shipped header is EXACTLY two words:
     flags @0, size @8
   halconc.dll and hdevenginecpp.dll build tuples with that 16 byte header and
   hand `payload - 0x10` back through HXFreeGeneral. A wider header here shifts
   the back pointer by 8 bytes for every block allocated on the other side, so
   the header must not grow. Measured: a third `magic` word made
   F_destroy_tuple -> HctFreeArray release foreign tuples and fail, which ended
   the run with exit -1 while the shipped halcon.dll finished with exit 0. */

/* ------------------------------------------------------------------------- */
/* BISECT-SEGV: a vectored handler that writes the faulting address and a
   module-annotated stack to a log file.

   hdevelop installs its own handler and turns SIGSEGV into a dialog reading
   "received signal 11", which hides the call site. A handler here runs first and
   records the real one.

   Nothing in the handler may call the CRT: an earlier version used fopen inside
   it and faulted there, so the log recorded the reporter instead of the bug. The
   handle is opened once, and the only calls made while handling an exception are
   wsprintfA and WriteFile. */
static HANDLE g_segv_log = INVALID_HANDLE_VALUE;


static void HtsSegvWrite(char const* text)
{
  if (g_segv_log == INVALID_HANDLE_VALUE)
    return;
  (void)WriteFile(g_segv_log, text, (DWORD)lstrlenA(text), NULL, NULL);
}

static LONG CALLBACK HtsVeHandler(EXCEPTION_POINTERS* ep)
{
  void*          frames[24];
  unsigned short n;
  int            i;
  char           line[512];

  if (ep->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION &&
      ep->ExceptionRecord->ExceptionCode != 0xC0000374 &&
      ep->ExceptionRecord->ExceptionCode != 0xC0000409)
    return EXCEPTION_CONTINUE_SEARCH;

  /* The faulting instruction, expressed as module+offset, is the useful datum:
     CaptureStackBackTrace inside the handler reports this handler. */
  {
    HMODULE fault_mod = NULL;
    char    fault_name[MAX_PATH] = "?";

    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                           | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)ep->ExceptionRecord->ExceptionAddress,
                           &fault_mod) && fault_mod != NULL)
    {
      char* slash;
      char* p2;

      GetModuleFileNameA(fault_mod, fault_name, sizeof fault_name);
      fault_name[sizeof fault_name - 1] = 0;
      slash = fault_name;
      for (p2 = fault_name; *p2 != '\0'; p2++)
        if (*p2 == '\\')
          slash = p2 + 1;
      wsprintfA(line, "DIAG SEGV %s+0x%I64x %s address 0x%I64x\r\n", slash,
                (unsigned __int64)((char*)ep->ExceptionRecord->ExceptionAddress
                                   - (char*)fault_mod),
                ep->ExceptionRecord->ExceptionInformation[0] ? "writing" : "reading",
                (unsigned __int64)ep->ExceptionRecord->ExceptionInformation[1]);
    }
    else
      wsprintfA(line, "DIAG SEGV at %p (no module)\r\n",
                (void*)ep->ExceptionRecord->ExceptionAddress);
    HtsSegvWrite(line);
  }

  /* The general purpose registers at the faulting instruction. hdevelop's
     tuple comparison keeps the two tuple pointers in R13/RBX and the element
     offset in RCX, so these four words identify the tuple that went bad without
     a second run. */
  {
    CONTEXT* c = ep->ContextRecord;

    wsprintfA(line, "DIAG REG rax=%I64x rbx=%I64x rcx=%I64x rdx=%I64x "
                    "rsi=%I64x rdi=%I64x r10=%I64x r13=%I64x rsp=%I64x\r\n",
              (unsigned __int64)c->Rax, (unsigned __int64)c->Rbx,
              (unsigned __int64)c->Rcx, (unsigned __int64)c->Rdx,
              (unsigned __int64)c->Rsi, (unsigned __int64)c->Rdi,
              (unsigned __int64)c->R10, (unsigned __int64)c->R13,
              (unsigned __int64)c->Rsp);
    HtsSegvWrite(line);
  }

  /* When the fault is hdevelop's tuple comparison, R13 holds the tuple whose
     `elem` went bad. Read its header back with ReadProcessMemory -- the tuple
     itself is readable even though the field it points at is not, and reading it
     any other way from inside a vectored handler risks a second fault. */
  {
    CONTEXT*      c = ep->ContextRecord;
    unsigned char buf[0x30];
    SIZE_T        got = 0;
    long long     value, type, num, cap, flags, elem;

    if (ReadProcessMemory(GetCurrentProcess(), (void*)(ULONG_PTR)c->R13, buf,
                          sizeof buf, &got) && got == sizeof buf)
    {
      memcpy(&value, buf + 0x00, 8);
      memcpy(&type,  buf + 0x08, 4);
      memcpy(&num,   buf + 0x10, 8);
      memcpy(&cap,   buf + 0x18, 8);
      memcpy(&flags, buf + 0x20, 4);
      memcpy(&elem,  buf + 0x28, 8);
      wsprintfA(line, "DIAG TUPLE at %I64x value=%I64x type=%I64x num=%I64x "
                      "cap=%I64x flags=%I64x elem=%I64x self=%d\r\n",
                (unsigned __int64)c->R13, (unsigned __int64)value,
                (unsigned __int64)type, (unsigned __int64)num,
                (unsigned __int64)cap, (unsigned __int64)flags,
                (unsigned __int64)elem,
                (elem == (long long)c->R13) ? 1 : 0);
      HtsSegvWrite(line);
    }
  }

  n = (unsigned short)CaptureStackBackTrace(1, 20, frames, NULL);
  for (i = 0; i < (int)n; i++)
  {
    HMODULE mod = NULL;
    char    name[MAX_PATH] = "?";

    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                           | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)frames[i], &mod) && mod != NULL)
    {
      char* slash;
      char* p2;

      GetModuleFileNameA(mod, name, sizeof name);
      name[sizeof name - 1] = 0;
      slash = name;
      for (p2 = name; *p2 != '\0'; p2++)
        if (*p2 == '\\')
          slash = p2 + 1;
      wsprintfA(line, "  [%02d] %s+0x%I64x\r\n", i, slash,
                (unsigned __int64)((char*)frames[i] - (char*)mod));
    }
    else
      wsprintfA(line, "  [%02d] %p\r\n", i, frames[i]);
    HtsSegvWrite(line);
  }
  return EXCEPTION_CONTINUE_SEARCH;
}

static INIT_ONCE g_veh_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK HtsVeInit(PINIT_ONCE once, PVOID param, PVOID* ctx)
{
  (void)once; (void)param; (void)ctx;
  g_segv_log = CreateFileA("segv.log",
                           FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, NULL);
  AddVectoredExceptionHandler(1, HtsVeHandler);
  return TRUE;
}

void HtsInstallSegvReporter(void)
{
  InitOnceExecuteOnce(&g_veh_once, HtsVeInit, NULL, NULL);
}

typedef struct
{
  size_t flags;
  size_t size;
} HxHeader;

#define HX_HEADER_SIZE (sizeof(HxHeader))
#define HX_SMALL_MAX 64
#define HX_SMALL_BUCKET_MAX 256

static __declspec(thread) void* g_hx_small[HX_SMALL_MAX + 1];
static __declspec(thread) unsigned int g_hx_small_count[HX_SMALL_MAX + 1];

static void* HxRawAlloc(size_t size)
{
  HxHeader* h;

  if (size <= HX_SMALL_MAX)
  {
    h = (HxHeader*)g_hx_small[size];
    if (h != NULL)
    {
      g_hx_small[size] = *(void**)h;
      g_hx_small_count[size]--;
    }
    if (h != NULL)
    {
      h->flags = HX_BLOCK_MAGIC;
      h->size = size;
      return (void*)(h + 1);
    }
  }
  h = (HxHeader*)malloc(HX_HEADER_SIZE + (size != 0 ? size : 1));

  if (h == NULL)
    return NULL;
  h->flags = HX_BLOCK_MAGIC;
  h->size  = size;
  return (void*)(h + 1);
}

/* Herror HXAllocGeneral(Hproc_handle ph, int type, size_t size, void* mem,
                         const char* file, INT4_8 line)
   `mem` is the address of the caller's pointer (see HctCreateArray, which
   passes a stack slot) even though HAlloc.h declares it as void*. */
void hx_report_register_atexit(void);

static FILE* hx_track_fp(void)
{
  static FILE* fp = NULL;
  static int   inited = 0;
  if (!inited)
  {
    char const* e = getenv("HTS_ALLOC_TRACK");
    inited = 1;
    if (e != NULL && e[0] != 0)
      fp = fopen(e, "w");
  }
  return fp;
}

Herror HXAllocGeneral(Hproc_handle ph, int type, size_t size, void* mem,
                      const char* file, INT4_8 line)
{
  void* p;

  (void)ph;
  (void)type;
  (void)file;
  (void)line;
  if (mem == NULL)
    return H_MSG_FAIL;
  p = HxRawAlloc(size);
  if (p == NULL)
    return H_MSG_FAIL;
  *(void**)mem = p;
  InterlockedIncrement64((volatile LONG64*)&g_hx_alloc_calls);
  InterlockedExchangeAdd64((volatile LONG64*)&g_hx_live_bytes, (LONG64)size);
  InterlockedExchangeAdd64((volatile LONG64*)&g_hx_alloc_bytes, (LONG64)size);
  {
    FILE* tfp = hx_track_fp();
    if (tfp != NULL)
      fprintf(tfp, "A %zu %p\n", size, p);
  }
  return H_MSG_OK;
}

Herror HXAlloc(Hproc_handle proc_handle, size_t size, void* void_p)
{
  return HXAllocGeneral(proc_handle, 0, size, void_p, NULL, 0);
}

typedef struct HtsTmpBlock
{
  struct HtsTmpBlock* next;
  size_t size;
} HtsTmpBlock;

Herror HXAllocTmp(Hproc_handle proc_handle, void* ptr, size_t size,
                  const char* file, INT4_8 line)
{
  HProcInstance* inst = (HProcInstance*)proc_handle;
  HtsTmpBlock* block;
  Herror err;
  if (inst == NULL || inst->ctx == NULL || ptr == NULL)
    return H_MSG_FAIL;
  block = NULL;
  err = HXAllocGeneral(proc_handle, 0, sizeof(HtsTmpBlock) + size, &block,
                       file, line);
  if (err != H_MSG_OK)
    return err;
  block->next = (HtsTmpBlock*)inst->ctx->tmp_blocks;
  block->size = size;
  inst->ctx->tmp_blocks = block;
  *(void**)ptr = block + 1;
  return H_MSG_OK;
}

Herror HXFreeTmp(Hproc_handle proc_handle, void* ptr, const char* file,
                 INT4_8 line)
{
  HProcInstance* inst = (HProcInstance*)proc_handle;
  HtsTmpBlock* block;
  (void)file;
  (void)line;
  if (inst == NULL || inst->ctx == NULL || ptr == NULL)
    return H_MSG_FAIL;
  block = (HtsTmpBlock*)inst->ctx->tmp_blocks;
  if (block == NULL || (void*)(block + 1) != ptr)
    return H_MSG_FAIL;
  inst->ctx->tmp_blocks = block->next;
  return HXFreeGeneral(proc_handle, block);
}

Herror HXFreeAllTmp(Hproc_handle proc_handle, const char* file, INT4_8 line)
{
  HProcInstance* inst = (HProcInstance*)proc_handle;
  HtsTmpBlock* block;
  (void)file;
  (void)line;
  if (inst == NULL || inst->ctx == NULL)
    return H_MSG_FAIL;
  block = (HtsTmpBlock*)inst->ctx->tmp_blocks;
  while (block != NULL)
  {
    HtsTmpBlock* next = block->next;
    Herror err = HXFreeGeneral(proc_handle, block);
    if (err != H_MSG_OK)
      return err;
    block = next;
  }
  inst->ctx->tmp_blocks = NULL;
  inst->ctx->string_next = NULL;
  inst->ctx->string_end = NULL;
  return H_MSG_OK;
}

Herror HPAllocStringMem(Hproc_handle proc_handle, size_t size)
{
  HProcInstance* inst = (HProcInstance*)proc_handle;
  unsigned char* mem = NULL;
  Herror err;
  if (inst == NULL || inst->ctx == NULL)
    return H_MSG_FAIL;
  err = HXAllocTmp(proc_handle, &mem, size,
                   "../../source/hlib/base/CORE1.c", 0x1e2);
  if (err != H_MSG_OK)
    return err;
  inst->ctx->string_next = mem;
  inst->ctx->string_end = mem + size - 1;
  return H_MSG_OK;
}

Herror HXAllocAlign(Hproc_handle proc_handle, size_t size, size_t alignment,
                    void* void_p)
{
  (void)alignment; /* malloc already answers 16 byte aligned memory on x64 */
  return HXAlloc(proc_handle, size, void_p);
}

/* HXAllocRLNumTmp @0x7cce80: temporary runlength region sized for `num` runs.
   The header is initialised exactly like HtsRegionAlloc (see
   source/hlib/image/imgbase.c); the block lives on the proc tmp stack and is
   released by HXFreeRLTmp/HXFreeAllTmp at proc end. */
HLibExport Herror HXAllocRLNumTmp(Hproc_handle proc_handle,
                                  Hrlregion* H_RESTRICT* H_RESTRICT region,
                                  size_t num, const char* file, INT4_8 line)
{
  Hrlregion* rl;
  Herror     err;

  if (region == NULL)
    return H_MSG_FAIL;
  *region = NULL;
  if (num >= 0x80000000u)
    return 0xdb6;
  err = HXAllocTmp(proc_handle, &rl, HRLSize(num), file, line);
  if (err != H_MSG_OK)
    return err;
  memset(rl, 0, sizeof(*rl));
  rl->rl = (Hrun*)((uint8_t*)(void*)&rl->rl + sizeof(rl->rl));
  rl->num_max = (HITEMCNT)num;
  HRLReset(rl);
  rl->num_max = (HITEMCNT)num;
  *region = rl;
  return H_MSG_OK;
}

/* HXFreeRLTmp @0x7d1700: the region block is an ordinary topmost tmp stack
   element, so the stack free answers it. */
HLibExport Herror HXFreeRLTmp(Hproc_handle proc_handle, Hrlregion* region,
                              const char* file, INT4_8 line)
{
  return HXFreeTmp(proc_handle, region, file, line);
}

Herror HXAllocMemCheck(Hproc_handle proc_handle, size_t size, const char* file,
                       INT4_8 line, int32_t level, void* void_p)
{
  (void)level;
  return HXAllocGeneral(proc_handle, 0, size, void_p, file, line);
}

Herror HXAllocAlignMemCheck(Hproc_handle proc_handle, size_t size,
                            size_t alignment, const char* file, INT4_8 line,
                            int32_t level, void* void_p)
{
  (void)alignment;
  (void)level;
  return HXAllocGeneral(proc_handle, 0, size, void_p, file, line);
}

Herror HXFreeGeneral(Hproc_handle proc_handle, void* mem)
{
  HxHeader* h;
  (void)proc_handle;
  if (mem == NULL)
    return H_MSG_OK;
  h = ((HxHeader*)mem) - 1;
  if (h->flags != HX_BLOCK_MAGIC)
    return H_MSG_FAIL;
  h->flags = 0;
  InterlockedIncrement64((volatile LONG64*)&g_hx_free_calls);
  InterlockedExchangeAdd64((volatile LONG64*)&g_hx_live_bytes, -(LONG64)h->size);
  {
    FILE* tfp = hx_track_fp();
    if (tfp != NULL)
      fprintf(tfp, "F %p\n", mem);
  }
  if (h->size <= HX_SMALL_MAX && g_hx_small_count[h->size] < HX_SMALL_BUCKET_MAX)
  {
    if (g_hx_small_count[h->size] < HX_SMALL_BUCKET_MAX)
    {
      *(void**)h = g_hx_small[h->size];
      g_hx_small[h->size] = h;
      g_hx_small_count[h->size]++;
      h = NULL;
    }
  }
  if (h != NULL)
    free(h);
  return H_MSG_OK;
}

Herror HXFree(Hproc_handle proc_handle, void* mem)
{
  return HXFreeGeneral(proc_handle, mem);
}

Herror HXFreeRL(Hproc_handle proc_handle, Hrlregion* region,
                const char* file, INT4_8 line)
{
  (void)proc_handle;
  (void)file;
  (void)line;
  /* Regions in this tree are single raw malloc blocks (struct plus the
     inline run array, see HtsRegionAlloc/HRLSize), so retiring a DB region
     releases the whole block here.  Leaving this a no-op leaked every
     region ever produced -- threshold on a 1600x1200 image pre-sizes the
     block to HRLNumMaxImage (~11 MB), which dominated both memory and
     runtime in long sessions. */
  free(region);
  return H_MSG_OK;
}

Herror HXFreeMemCheck(Hproc_handle proc_handle, void* mem, const char* file,
                      INT4_8 line)
{
  (void)file;
  (void)line;
  return HXFreeGeneral(proc_handle, mem);
}

Herror HXFreeGeneralMemCheck(Hproc_handle proc_handle, void* mem,
                             char const* file, INT4_8 line)
{
  (void)file;
  (void)line;
  return HXFreeGeneral(proc_handle, mem);
}

HLibExport Herror HXFreePinnedCachedOpenCL(Hproc_handle proc_handle, void* ptr,
                                            HCDPinnedPtr pinned)
{
  (void)proc_handle;
  if (ptr != NULL && ((HxHeader*)ptr)[-1].flags == HX_BLOCK_MAGIC)
    (void)HXFreeGeneral(proc_handle, ptr);
  else
    free(ptr);
  (void)pinned;
  return H_MSG_OK;
}

/* A resize only ever grows or shrinks in place when the block is the same;
   realloc would move the payload away from its header, so the copy is made
   through the header aware primitives. */
Herror HXReallocGeneral(Hproc_handle proc_handle, void* ptr, size_t size,
                        void* void_p, const char* file, INT4_8 line)
{
  HxHeader* old;
  void*     fresh;

  if (void_p == NULL)
    return H_MSG_FAIL;
  if (ptr == NULL)
    return HXAllocGeneral(proc_handle, 0, size, void_p, file, line);
  old = ((HxHeader*)ptr) - 1;
  if (old->size >= size)
  {
    old->size = size;
    *(void**)void_p = ptr;
    return H_MSG_OK;
  }
  fresh = HxRawAlloc(size);
  if (fresh == NULL)
    return H_MSG_FAIL;
  memcpy(fresh, ptr, old->size);
  free(old);
  *(void**)void_p = fresh;
  return H_MSG_OK;
}

Herror HXRealloc(Hproc_handle proc_handle, void* ptr, size_t size,
                 void* void_p, const char* file, INT4_8 line)
{
  return HXReallocGeneral(proc_handle, ptr, size, void_p, file, line);
}

/* ------------------------------------------------------------------------- */
/* exported data symbols the language interfaces link against                */
/* ------------------------------------------------------------------------- */

/* HTraceMemory @0x4AA4440.
 *
 * A single byte that selects the allocation tracing variant: the shipped
 * allocator and every release path test it and take the plain `HXfree` branch
 * when it is zero. The initialised value in the shipped image is zero, so this
 * runtime never emits trace output. */
HLibExport char HTraceMemory = 0;

/* __HA_VS_d @0x4AA43C0 and __Hs_fT_nE @0x4AA43B8 are two zeroed words the
 * shipped image exports; both adjacent slots read as all zero bytes. Nothing in
 * the shipped code reads them, so they exist only so a caller linking against
 * them resolves. */
HLibExport double __HA_VS_d = 0.0;
HLibExport double __Hs_fT_nE = 0.0;

/* s_default @0x3FC4848.
 *
 * An eight byte pointer, and the shipped image initialises it to the address of
 * an empty string (0x183FC5858, whose first byte is zero). get_s_default returns
 * that same pointer, so a caller may either read the variable or call the
 * accessor. */
static char HtsDefaultString[1];

HLibExport char* s_default = HtsDefaultString;

/* h_default @0x3FC4850, initialised to NULL: the default "no handle" value. */
HLibExport void* h_default = NULL;

/* get_s_default @0x882A00 -- the whole body is `return &DAT_183FC5858;`. */
HLibExport char* get_s_default(void)
{
  return s_default;
}

/* HDoLicenseError @0x4AA52AC and HDoLowError @0x4AA52A8.
 *
 * Two four byte slots sitting next to each other in .data, both zero in the
 * shipped image and surrounded by zero bytes. The language interfaces export
 * them so a caller can link against the names; nothing in halcon.dll itself
 * reads them during ordinary work, so zero is the honest initial value. */
HLibExport int32_t HDoLicenseError = 0;
HLibExport int32_t HDoLowError = 0;

/* __sS_t_dA @0x2EBF3C0.
 *
 * A three state nesting counter over one byte flag, which is what the odd name
 * hides. A positive argument enters: the counter goes up and the first entrant
 * saves the flag and clears it. Zero leaves: the counter goes down, the last
 * leaver restores the saved flag, and a counter that went negative is clamped to
 * zero. Anything negative is a hard reset -- counter cleared and flag restored.
 *
 * The flag itself lives at 0x4AA48DD in the shipped image and is not exported, so
 * the only observable effect is this state machine's own bookkeeping. */
static int32_t HtsSstCounter;  /* 0x4B86B38 */
static int32_t HtsSstSaved;    /* 0x4B86B10 */
static char    HtsSstFlag;     /* 0x4AA48DD */

HLibExport void __sS_t_dA(int mode)
{
  if (mode > 0)
  {
    HtsSstCounter++;
    if (HtsSstCounter == 1)
    {
      HtsSstSaved = HtsSstFlag;
      HtsSstFlag  = 0;
    }
    return;
  }

  if (mode == 0)
  {
    HtsSstCounter--;
    if (HtsSstCounter == 0)
    {
      HtsSstFlag = (char)HtsSstSaved;
      return;
    }
    HtsSstCounter = ~(HtsSstCounter >> 31) & HtsSstCounter;
    return;
  }

  HtsSstCounter = 0;
  HtsSstFlag    = (char)HtsSstSaved;
}

/* HQSort @0x84C080.

   A sort over a raw array: base, element count, element size and a comparison
   function, returning the usual 2 on success. Callers pass count 0 or 1 freely,
   so those are not errors.

   The shipped body resolves to a wrapper around an introsort with an allocation
   guard and a trace twin; IOListFiles calls it as
   `HQSort(proc, items, count, 8, HCmpString)` to order a char* vector. Since the
   result of sorting is fully determined by the comparison function, delegating to
   the C library gives the same answer for every input the callers produce. */
typedef int (*HQSortCmp)(void const*, void const*);

HLibExport Herror HQSort(Hproc_handle proc, void* base, INT4_8 count,
                         INT4_8 elem_size, HQSortCmp cmp)
{
  (void)proc;
  if (base == NULL || count <= 1 || elem_size <= 0 || cmp == NULL)
    return H_MSG_OK;
  qsort(base, (size_t)count, (size_t)elem_size, cmp);
  return H_MSG_OK;
}

/* cpar_default @0x3FC4820.
 *
 * A 0x28 byte block between the two neighbouring exported symbols, s_default at
 * 0x3FC4848 and h_default at 0x3FC4850, so its size is pinned by the layout even
 * though its meaning is not documented anywhere readable. Nothing inside
 * halcon.dll references it -- xrefs to 0x3FC4820 come back empty -- so it exists
 * for external consumers only.
 *
 * The bytes below are the shipped image's own, copied verbatim rather than
 * interpreted: an eight byte zero, an eight byte one, the double 0.5, and two
 * more zero words. Reading it as anything richer would be a guess, and any
 * consumer that does read it gets exactly what the shipped runtime holds. */
HLibExport unsigned char cpar_default[0x28] = {
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xE0, 0x3F,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};
