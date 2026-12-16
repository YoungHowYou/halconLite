/*****************************************************************************
 * handle.c -- HALCON handle layer (Hphandle registry)
 *****************************************************************************/

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
/* The Windows 10 SDK expands macros inside winbase.h in a way MSVC flags as
   undefined behaviour (C5105); benign and outside this translation unit. */
#pragma warning(disable : 5105)
#include <windows.h>

#include <stdio.h>
#include <intrin.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"

#include "handle.h"

/* Defined in source/hlib/host/hthread.c; a thread payload owns a critical
   section and an OS thread handle that must go before the block itself. */
int HtsHThreadPayloadDestroy(void* payload);
void HtsEventDestroy(void* data);

/* Payload destructors declared by the owning modules. */
void HtsDictDestroy(void* data);

void HtsMessageDestroy(void* data);
void HtsMessageQueueDestroy(void* data);
void HtsFileDestroy(void* data);
void HtsWindowDestroy(void* data);
void HtsSerializedDestroy(void* data);
void HtsMetrologyDestroy(void* data);
void HtsShapeModelFree(void* data);


/* Diagnostic: HTS_HANDLE_LOG records every registry transition together with the
   immediate caller, which is the only way to tell who dropped the last
   reference of a window handle while a caller still holds it. */
extern IMAGE_DOS_HEADER __ImageBase;
static volatile LONG g_trace_seq = 0;

static void HtsHandleTrace(char const* what, void const* h, int kind, long before,
                          long after)
{
  static int enabled = -1;
  static char const* lp;
  FILE*       f;

  if (enabled < 0)
  {
    lp = getenv("HTS_HANDLE_LOG");
    enabled = lp != NULL && lp[0] != '\0';
  }
  if (!enabled)
    return;
  f = fopen(lp, "a");
  if (f == NULL)
    return;
  {
    void*  fr[6];
    USHORT got = RtlCaptureStackBackTrace(1, 6, fr, NULL);
    USHORT i;

    fprintf(f, "%ld %-8s h=%p kind=%d %ld->%ld",
            (long)InterlockedIncrement(&g_trace_seq), what, h, kind, before, after);
    for (i = 0; i < got; i++)
      fprintf(f, " %llX",
              (unsigned long long)((char*)fr[i] - (char*)&__ImageBase));
    fprintf(f, "\n");
  }
  fclose(f);
}

extern const HHandleInfo g_dict_type;
extern const HHandleInfo g_message_type;
extern const HHandleInfo g_queue_type;

#define HTS_HANDLE_CUSTOM_ID_BASE ((INT4_8)0x48430000)
#define HTS_HANDLE_POOL_RECORDS 64

typedef struct HtsHandleBlock
{
  struct HtsHandleBlock* next;
  HtsHandle records[HTS_HANDLE_POOL_RECORDS];
} HtsHandleBlock;

static const HHandleInfo g_builtin_types[] = {
    HANDLE_INFO_INITIALIZER_NOSER(0, NULL, NULL, NULL, NULL),
    HANDLE_INFO_INITIALIZER_NOSER(0, NULL, NULL, NULL, NULL),
    HANDLE_INFO_INITIALIZER_NOSER(0, NULL, NULL, NULL, NULL),
    HANDLE_INFO_INITIALIZER_NOSER(0, NULL, NULL, NULL, NULL),
    HANDLE_INFO_INITIALIZER_NOSER(HTS_HANDLE_CUSTOM_ID_BASE + 4, "window", NULL, NULL, NULL),
    HANDLE_INFO_INITIALIZER_NOSER(HTS_HANDLE_CUSTOM_ID_BASE + 5, "file", NULL, NULL, NULL),
    HANDLE_INFO_INITIALIZER_NOSER(HTS_HANDLE_CUSTOM_ID_BASE + 6, "hthread", NULL, NULL, NULL),
    HANDLE_INFO_INITIALIZER_NOSER(HTS_HANDLE_CUSTOM_ID_BASE + 7, "framegrabber", NULL, NULL, NULL),
    HANDLE_INFO_INITIALIZER_NOSER(HTS_HANDLE_CUSTOM_ID_BASE + 8, "event", NULL, NULL, NULL),
    HANDLE_INFO_INITIALIZER_NOSER(HTS_HANDLE_CUSTOM_ID_BASE + 9, "shape_model", NULL, NULL, NULL),
    HANDLE_INFO_INITIALIZER_NOSER(HTS_HANDLE_CUSTOM_ID_BASE + 10, "datacode_2d", NULL, NULL, NULL),
    HANDLE_INFO_INITIALIZER_NOSER(HTS_HANDLE_CUSTOM_ID_BASE + 11, "metrology_model", NULL, NULL, NULL),
    HANDLE_INFO_INITIALIZER_NOSER(HTS_HANDLE_CUSTOM_ID_BASE + 12, "serialized_item", NULL, NULL, NULL)
};

static HtsHandle*       g_free = NULL;
static HtsHandleBlock*  g_blocks = NULL;
static CRITICAL_SECTION g_lock;
static volatile LONG    g_lock_state = 0;
static volatile LONG    g_live = 0;
static HtsHandle*       g_retired_head = NULL;
static HtsHandle*       g_retired_tail = NULL;
static unsigned int     g_retired_count = 0;

#define HTS_HANDLE_RETIRED_LIMIT 1024

typedef char HtsHandleSizeCheck[(sizeof(HtsHandle) == HTS_HANDLE_PUBLIC_SIZE) ? 1 : -1];

/* A critical section keeps the registry consistent for a future parallel
   runtime; operator calls are serialised today. */
static void HtsHandleLockInit(void)
{
  if (InterlockedCompareExchange(&g_lock_state, 1, 0) == 0)
  {
    InitializeCriticalSection(&g_lock);
    InterlockedExchange(&g_lock_state, 2);
    return;
  }
  while (InterlockedCompareExchange(&g_lock_state, 2, 2) != 2)
    Sleep(0);
}

static const HHandleInfo* HtsHandleTypeForKind(HtsHandleKind kind)
{
  if (kind == HTS_HANDLE_DICT)
    return &g_dict_type;
  if (kind == HTS_HANDLE_MESSAGE)
    return &g_message_type;
  if (kind == HTS_HANDLE_MESSAGE_QUEUE)
    return &g_queue_type;
  if (kind >= HTS_HANDLE_WINDOW && kind <= HTS_HANDLE_SERIALIZED_ITEM)
    return &g_builtin_types[kind];
  return &g_builtin_types[HTS_HANDLE_GENERIC];
}

HtsHandleKind HtsHandleKindOf(HtsHandle const* h)
{
  INT4_8 id;

  if (h == NULL || h->type == NULL)
    return HTS_HANDLE_GENERIC;
  id = h->type->type_id;
  if (id == (INT4_8)0xFFFFFFFEBEEB0023ULL)
    return HTS_HANDLE_DICT;
  if (id == (INT4_8)0xFFFFFFFEBEEB0021ULL)
    return HTS_HANDLE_MESSAGE;
  if (id == (INT4_8)0xFFFFFFFEBEEB0022ULL)
    return HTS_HANDLE_MESSAGE_QUEUE;
  if (id >= HTS_HANDLE_CUSTOM_ID_BASE + HTS_HANDLE_WINDOW &&
      id <= HTS_HANDLE_CUSTOM_ID_BASE + HTS_HANDLE_SERIALIZED_ITEM)
    return (HtsHandleKind)(id - HTS_HANDLE_CUSTOM_ID_BASE);
  return HTS_HANDLE_GENERIC;
}

char const* HtsHandleSemType(HtsHandle const* h)
{
  return h != NULL && h->type != NULL ? h->type->sem_type : NULL;
}

static HtsHandle* HtsHandleAcquire(const HHandleInfo* type, void* data,
                                   int32_t refcount)
{
  HtsHandle* h = NULL;

  HtsHandleLockInit();
  EnterCriticalSection(&g_lock);
  if (g_free == NULL)
  {
    HtsHandleBlock* block = (HtsHandleBlock*)calloc(1, sizeof(HtsHandleBlock));
    int i;

    if (block != NULL)
    {
      block->next = g_blocks;
      g_blocks = block;
      for (i = 0; i < HTS_HANDLE_POOL_RECORDS; i++)
      {
        block->records[i].next = g_free;
        g_free = &block->records[i];
      }
    }
  }
  if (g_free != NULL)
  {
    h = g_free;
    g_free = g_free->next;
    memset(h, 0, sizeof(*h));
    h->type = type;
    h->data = data;
    h->refcount = refcount;
    h->magic = HTS_HANDLE_MAGIC;
    InterlockedIncrement(&g_live);
  }
  LeaveCriticalSection(&g_lock);
  if (h != NULL)
    HtsHandleTrace("new", h, (int)HtsHandleKindOf(h), refcount - 1, refcount);
  return h;
}

static void HtsHandleRecycle(HtsHandle* h)
{
  HtsHandleLockInit();
  EnterCriticalSection(&g_lock);
  InterlockedDecrement(&g_live);
  h->type = NULL;
  h->data = NULL;
  h->magic = 0;
  h->pred = NULL;
  h->list = NULL;
  h->next = g_free;
  g_free = h;
  LeaveCriticalSection(&g_lock);
}

static void HtsHandleRetire(HtsHandle* h)
{
  HtsHandleLockInit();
  EnterCriticalSection(&g_lock);
  InterlockedDecrement(&g_live);
  h->type = NULL;
  h->data = NULL;
  h->magic = 0;
  h->pred = NULL;
  h->list = NULL;
  h->next = NULL;
  if (g_retired_tail != NULL)
    g_retired_tail->next = h;
  else
    g_retired_head = h;
  g_retired_tail = h;
  g_retired_count++;
  if (g_retired_count > HTS_HANDLE_RETIRED_LIMIT)
  {
    HtsHandle* oldest = g_retired_head;
    g_retired_head = oldest->next;
    if (g_retired_head == NULL)
      g_retired_tail = NULL;
    g_retired_count--;
    oldest->next = g_free;
    g_free = oldest;
  }
  LeaveCriticalSection(&g_lock);
}

static bool HtsHandlePoolContains(void const* p, bool check_magic)
{
  HtsHandleBlock* block;
  uintptr_t address = (uintptr_t)p;

  HtsHandleLockInit();
  EnterCriticalSection(&g_lock);
  for (block = g_blocks; block != NULL; block = block->next)
  {
    uintptr_t first = (uintptr_t)&block->records[0];
    uintptr_t offset = address - first;

    if (address >= first && offset < sizeof(block->records) &&
        offset % sizeof(HtsHandle) == 0)
    {
      HtsHandle const* h = (HtsHandle const*)p;
      bool valid = !check_magic || h->magic == HTS_HANDLE_MAGIC;

      LeaveCriticalSection(&g_lock);
      return valid;
    }
  }
  LeaveCriticalSection(&g_lock);
  return false;
}

HtsHandle* HtsHandleNew(HtsHandleKind kind, char const* sem_type,
                        char const* type_name, void* data)
{
  (void)sem_type;
  (void)type_name;
  return HtsHandleAcquire(HtsHandleTypeForKind(kind), data, 1);
}

HLibExport Herror HAllocHandleRef(Hproc_handle proc, Hphandle* out,
                                  const HHandleInfo* type, uint32_t flags)
{
  (void)proc;
  if (out == NULL || type == NULL)
    return H_MSG_FAIL;
  *out = (Hphandle)HtsHandleAcquire(type, NULL, (int32_t)flags);
  return *out != NULL ? H_MSG_OK : H_MSG_FAIL;
}

HLibExport Herror HFreeHandleRef(Hproc_handle proc, Hphandle handle)
{
  HtsHandle* h = (HtsHandle*)handle;
  (void)proc;
  if (h == NULL || h->magic != HTS_HANDLE_MAGIC)
    return H_MSG_OK;
  HtsHandleRecycle(h);
  return H_MSG_OK;
}

HLibExport Herror HCheckHandlePointerValid(Hphandle handle)
{
  return handle == NULL || HtsHandlePoolContains(handle, false) ? H_MSG_OK : 0x992;
}

HLibExport Herror HHandleCheckType(Hphandle handle, const HHandleInfo* expected)
{
  HtsHandle* h = (HtsHandle*)handle;
  if (h == NULL)
    return 0x995;
  if (((uintptr_t)h & ~(uintptr_t)1) == (uintptr_t)-2)
    return 0x993;
  if (h->magic != HTS_HANDLE_MAGIC || h->type == NULL || h->data == NULL)
    return 0x996;
  if (expected != NULL && h->type != expected)
    return 0x964;
  return H_MSG_OK;
}

HtsHandle* HtsHandleLookup(void const* p)
{
  return p != NULL && HtsHandlePoolContains(p, true) ? (HtsHandle*)p : NULL;
}

bool HtsHandleValid(void const* p)
{
  HtsHandle* h = HtsHandleLookup(p);
  return h != NULL && h->type != NULL;
}

static void HtsHandleDestroyPayload(HtsHandle* h);

void HtsHandleForceDestroy(HtsHandle* h)
{
  if (h == NULL || h->magic != HTS_HANDLE_MAGIC)
    return;
  HtsHandleTrace("force", h, (int)HtsHandleKindOf(h), (long)h->refcount, 0);
  HtsHandleDestroyPayload(h);
  h->type = NULL;
}

void HtsHandleAddRefTrusted(HtsHandle* h)
{
  LONG now;

  if (h == NULL)
    return;
  now = InterlockedIncrement(&h->refcount);
  HtsHandleTrace("addref", h, (int)HtsHandleKindOf(h), now - 1, now);
}

void HtsHandleAddRef(HtsHandle* h)
{
  HtsHandleAddRefTrusted(h);
}

static void HtsHandleDestroyPayload(HtsHandle* h)
{
  if (h->data == NULL)
    return;
  if (h->type != NULL && h->type->cb_clear != NULL)
  {
    (void)h->type->cb_clear(HTSProcHandle(), h->data);
    h->data = NULL;
    return;
  }
  switch (HtsHandleKindOf(h))
  {
    case HTS_HANDLE_FILE:
      HtsFileDestroy(h->data);
      break;
    case HTS_HANDLE_EVENT:
      HtsEventDestroy(h->data);
      break;
    case HTS_HANDLE_WINDOW:
      HtsWindowDestroy(h->data);
      break;
    case HTS_HANDLE_SERIALIZED_ITEM:
      HtsSerializedDestroy(h->data);
      break;
    case HTS_HANDLE_METROLOGY_MODEL:
      HtsMetrologyDestroy(h->data);
      break;
    case HTS_HANDLE_SHAPE_MODEL:
      HtsShapeModelFree(h->data);
      break;
    case HTS_HANDLE_THREAD:
      /* A thread payload owns a critical section and, when started, an OS thread
         handle. It answers 0 while its worker is still running, and the block
         has to stay allocated then. */
      if (HtsHThreadPayloadDestroy(h->data))
        free(h->data);
      break;
    default:
      if (HtsHandleKindOf(h) != HTS_HANDLE_GENERIC)
        free(h->data);
      break;
  }
  h->data = NULL;
}

void HtsHandleReleaseHandle(HtsHandle* h)
{
  if (h == NULL || h->magic != HTS_HANDLE_MAGIC)
    return;
  {
    LONG left = InterlockedDecrement(&h->refcount);

    HtsHandleTrace("release", h, (int)HtsHandleKindOf(h), left + 1, left);
    if (left > 0)
      return;
  }

  HtsHandleDestroyPayload(h);
  if (h->type != NULL)
    HtsHandleRecycle(h);
  else
    HtsHandleRetire(h);
}

/* HHandleCopy / HHandleClear -- the two primitives the shipped halcon.dll
 * exports and halconc's tuple layer needs to keep handle references right.
 *
 * Recovered from docs/decomp/halcon.dll:
 *   HHandleCopy  (0x18085F6C0)  lock xadd [handle+0x10], 1 ; return handle
 *   HHandleClear (0x180863880)  lock xadd [handle+0x10], -1 ; destroy at 0
 *
 * Both builds keep the reference count at handle+0x10. This is safe because
 * the two sides never mix: while halcon.dll is the shipped one, halconc.dll
 * calls the shipped bodies with shipped handles; once this tree replaces
 * halcon.dll as well, both the allocator and these bodies are this tree's.
 */
/* HLICopyHandle / HLIClearHandle -- the C interface wrappers halconc uses.
 *
 * The shipped HLI forms fetch a process context themselves (HGetHProc(-1,
 * &ph)) and pass it to HHandleClear, which dereferences it; calling
 * HHandleClear(NULL, h) against the shipped halcon.dll would therefore fault.
 * This tree's own HHandleClear ignores the context, so the wrappers below are
 * valid for both builds and halconc only ever needs the HLI names.
 */
/* defined below; declared here so the wrappers above them compile in C */
HLibExport Hphandle HHandleCopy(Hphandle handle);
HLibExport Herror   HHandleClear(Hproc_handle proc, Hphandle handle);

HLibExport Herror HLICopyHandle(Hphandle key, Hphandle* out)
{
  if (out == NULL)
    return H_MSG_FAIL;
  *out = HHandleCopy(key);
  return H_MSG_OK;
}

HLibExport Herror HLIClearHandle(Hphandle key)
{
  HHandleClear(NULL, key);
  return H_MSG_OK;
}
HLibExport Hphandle HHandleCopy(Hphandle handle)
{
  /* Match the shipped primitive: return the same pointer after adding one
     reference to the handle record. */
  HtsHandleAddRef((HtsHandle*)handle);
  return handle;
}

HLibExport Herror HHandleClear(Hproc_handle proc, Hphandle handle)
{
  (void)proc;
  HtsHandleReleaseHandle((HtsHandle*)handle);
  return H_MSG_OK;
}

INT4_8 HtsHandleToInt(void const* p)
{
  if (!HtsHandleValid(p))
    return 0;
  return (INT4_8)(intptr_t)p;
}

void* HtsHandleFromInt(INT4_8 value)
{
  void* p;

  if (value == 0)
    return NULL;
  p = (void*)(intptr_t)value;
  return HtsHandleValid(p) ? p : NULL;
}

int HtsHandleLiveCount(void)
{
  return (int)g_live;
}

void* HtsHandleDictData(void const* p)
{
  HtsHandle* h = HtsHandleLookup(p);
  HtsHandleKind kind = HtsHandleKindOf(h);

  if (h == NULL || (kind != HTS_HANDLE_DICT && kind != HTS_HANDLE_MESSAGE))
    return NULL;
  return h->data;
}

void* HtsHandleData(void const* p, HtsHandleKind kind)
{
  HtsHandle* h = HtsHandleLookup(p);

  if (h == NULL || HtsHandleKindOf(h) != kind)
    return NULL;
  return h->data;
}

/* HHandleToDict @0xD6F340.

   Returns the payload of a handle after checking its type, or NULL when the
   handle is not a dictionary. The shipped body asks
   `HHandleCheckType(handle, &dict_type) == 2` and then reads the payload word at
   +0x08; this registry keeps the same meaning with a kind test, and a NULL or
   foreign handle answers NULL either way. */
HLibExport void* HHandleToDict(void* handle)
{
  return HtsHandleData((void const*)handle, HTS_HANDLE_DICT);
}

/* HCheckMatrixHandle @0x28396C0.

   The shipped body answers 1 only when the pointer is non-null, its payload word
   at +0x08 is non-null, and its first word is the address of the matrix class
   descriptor at 0x1840D7440. Everything else is 0.

   This tree has no matrix handle kind -- nothing here allocates one -- so no
   reachable input can ever be a valid matrix handle and 0 is the honest answer.
   The symbol exists because the language interfaces link against it. */
HLibExport int32_t HCheckMatrixHandle(Hproc_handle proc, void** handle)
{
  (void)proc;
  (void)handle;
  return 0;
}

/* Release pool records that have no external tuple owner and quarantined
   records. Window records are eligible too once their last tuple reference is
   gone: the shipped HClearAllHalconHandlesAndIds releases ordinary window
   handles, and keeping them here leaves HDevelop's persistent buffer window
   (and its window thread) alive at IDE shutdown. Destruction happens after
   dropping the pool lock because a payload destructor can touch handles. */
void HtsHandleClearAll(void)
{
  HtsHandle* dead = NULL;

  HtsHandleLockInit();
  EnterCriticalSection(&g_lock);
  {
    HtsHandleBlock* block;

    for (block = g_blocks; block != NULL; block = block->next)
    {
      int i;

      for (i = 0; i < HTS_HANDLE_POOL_RECORDS; i++)
      {
        HtsHandle* h = &block->records[i];

        if (h->magic == HTS_HANDLE_MAGIC &&
            (h->type == NULL || h->refcount <= 1))
        {
          h->next = dead;
          dead = h;
        }
      }
    }
  }
  LeaveCriticalSection(&g_lock);

  while (dead != NULL)
  {
    HtsHandle* next = dead->next;

    dead->refcount = 0;
    HtsHandleForceDestroy(dead);
    HtsHandleRecycle(dead);
    dead = next;
  }
  EnterCriticalSection(&g_lock);
  while (g_retired_head != NULL)
  {
    HtsHandle* next = g_retired_head->next;
    g_retired_head->next = g_free;
    g_free = g_retired_head;
    g_retired_head = next;
  }
  g_retired_tail = NULL;
  g_retired_count = 0;
  LeaveCriticalSection(&g_lock);
}

/* HClearAllHalconHandlesAndIds @0x82F080.

   When the caller passes no instance the body fetches the calling one and
   releases it again afterwards, which is what the boolean below tracks. */
HLibExport Herror HClearAllHalconHandlesAndIds(Hproc_handle proc)
{
  Hproc_handle local = proc;
  bool         owned = false;

  if (proc == NULL)
  {
    Herror const err = HGetHProc(0xffffffff, &local);

    if (err != H_MSG_OK)
      return err;
    owned = true;
  }

  HtsHandleClearAll();

  if (owned)
    return HPutHProc(local);
  return H_MSG_OK;
}
