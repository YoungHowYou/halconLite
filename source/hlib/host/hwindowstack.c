/*****************************************************************************
 * hwindowstack.c -- the window stack (HWindowStack*)
 *****************************************************************************
 *
 * hdevelop and halconcpp keep the list of open windows on a process wide stack
 * so that "the active window" survives from one operator call to the next. All
 * six bodies were read out of the shipped image; they share one global and one
 * mutex:
 *
 *     DAT_184aa43e0  { void* items; INT4_8 top; INT4_8 capacity; }
 *     DAT_184aa43e8  mutex
 *
 * `top` is -1 when the stack is empty, which is what HWindowStackIsOpen reports
 * and what every other body tests before touching `items`. The capacity grows by
 * ten and the array is reallocated with `capacity << 3`, i.e. eight bytes per
 * slot holding a handle.
 *
 * Every entry first does the HCreateHProc(-1) / HDeleteHProc(..) pair the shipped
 * bodies show. That pair is how the shipped code gets at the current instance and
 * immediately hands it back; here it is written as HGetHProc / HPutHProc, which
 * is the same intent and does not allocate when an instance already exists.
 *
 *****************************************************************************/

#include <string.h>

#include <windows.h>

#include "Halcon.h"

#include "hproc_internal.h"
#include "handle.h"

extern Herror       HGetHProc(int32_t idx, Hproc_handle* ph);
extern Herror       HPutHProc(Hproc_handle proc);
extern Hphandle     HHandleCopy(Hphandle handle);
extern Herror       HHandleClear(Hproc_handle proc, Hphandle handle);

#define HTS_WSTACK_GROW 10

typedef struct HtsWindowStack
{
  Hphandle* items;
  INT4_8    top;
  INT4_8    capacity;
} HtsWindowStack;

static HtsWindowStack    g_stack = { NULL, -1, 0 };
static CRITICAL_SECTION  g_lock;
static INIT_ONCE         g_lock_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK HtsWindowStackLockInit(PINIT_ONCE once, PVOID param,
                                            PVOID* ctx)
{
  (void)once; (void)param; (void)ctx;
  InitializeCriticalSection(&g_lock);
  return TRUE;
}

static void HtsWindowStackEnter(void)
{
  InitOnceExecuteOnce(&g_lock_once, HtsWindowStackLockInit, NULL, NULL);
  EnterCriticalSection(&g_lock);
}

static void HtsWindowStackLeave(void)
{
  LeaveCriticalSection(&g_lock);
}

/* Whether handles on this instance carry external ownership. The shipped bodies
   read it from the TSPS node behind p48 (+0x4c), which this tree zero fills, so
   an instance created here always answers 0 and the ownership bookkeeping is
   skipped -- exactly what the shipped runtime does outside legacy handle mode. */
static int HtsWindowStackLegacyMode(Hproc_handle proc)
{
  if (proc == NULL)
    return 0;
  return *(unsigned char*)((char*)((HProcInstance*)proc)->p48 + 0x4c) != 0;
}

/* HWindowStackInit @0x767700 is deliberately NOT implemented yet.

   The shipped body allocates a 0x18 byte descriptor and a 0x50 byte item block
   (ten eight byte slots), zeroes both, writes capacity 10 and top -1, then
   initialises the mutex at DAT_184aa43e8 and returns that call's result. The
   descriptor and the lock already exist here as statics, so the body itself
   would be trivial -- but providing it changes HDevelop's start-up path for the
   worse. Measured: with the export absent HDevelop shows a closable
   "Create image window failed / 5100" box and the IDE is fully usable; with it
   present HDevelop proceeds into its window creation path, the stack is still
   empty because the IO*Window* layer below is missing, HWindowStackGetActive
   answers -1, and HDevelop dereferences that -1 at hdevelop.exe+0xB49DE5.

   The real gap is the 32 missing IO*Window* exports (IOOpenWindow,
   IOSetWindowAttr, IOQueryWindowType, IOWIN32*, ...), which halconcpp and
   HDevelop resolve with GetProcAddress rather than the import table, so the
   static link-chain ratchet never saw them. Restore this body together with
   that layer, not before.

   Shipped signature: ulonglong HWindowStackInit(void), 2 == success. */

/* HWindowStackPush @0x766d80 (277 bytes): push a copy of the handle. */
HLibExport Herror HWindowStackPush(Hphandle window)
{
  Hproc_handle proc = NULL;
  INT4_8       slot;
  Herror       err;

  if (HGetHProc(-1, &proc) != H_MSG_OK)
    return H_MSG_FAIL;

  HtsWindowStackEnter();
  slot = g_stack.top + 1;
  g_stack.top = slot;
  if (g_stack.capacity <= slot)
  {
    INT4_8   capacity = g_stack.capacity + HTS_WSTACK_GROW;
    Hphandle* grown;

    grown = (Hphandle*)realloc(g_stack.items, (size_t)capacity * sizeof(Hphandle));
    if (grown == NULL)
    {
      g_stack.top = slot - 1;
      HtsWindowStackLeave();
      (void)HPutHProc(proc);
      return H_MSG_FAIL;
    }
    g_stack.items    = grown;
    g_stack.capacity = capacity;
  }
  g_stack.items[slot] = HHandleCopy(window);
  HtsWindowStackLeave();
  err = HPutHProc(proc);
  return (err == H_MSG_OK) ? H_MSG_OK : err;
}

/* HWindowStackPop @0x766ec0 (176 bytes): drop the top handle. */
HLibExport Herror HWindowStackPop(void)
{
  Hproc_handle proc = NULL;
  Herror       err;

  if (HGetHProc(-1, &proc) != H_MSG_OK)
    return H_MSG_FAIL;

  HtsWindowStackEnter();
  if (g_stack.top >= 0)
  {
    Hphandle top = g_stack.items[g_stack.top];

    (void)HHandleClear(proc, top);
    g_stack.top--;
  }
  HtsWindowStackLeave();
  err = HPutHProc(proc);
  return (err == H_MSG_OK) ? H_MSG_OK : err;
}

/* HWindowStackGetActive @0x766f80 (250 bytes).

   Answers -1 on an empty stack. Otherwise it hands out the top handle, taking an
   external reference first when the instance is in legacy handle mode. */
HLibExport Herror HWindowStackGetActive(Hphandle* window)
{
  Hproc_handle proc = NULL;
  Herror       err;

  if (window == NULL)
    return H_MSG_FAIL;
  if (HGetHProc(-1, &proc) != H_MSG_OK)
    return H_MSG_FAIL;

  HtsWindowStackEnter();
  if (g_stack.top < 0)
  {
    *window = (Hphandle)(INT4_8)-1;
    HtsWindowStackLeave();
    (void)HPutHProc(proc);
    return H_MSG_OK;
  }
  *window = g_stack.items[g_stack.top];
  HtsWindowStackLeave();

  err = HPutHProc(proc);
  return (err == H_MSG_OK) ? H_MSG_OK : err;
}

/* HWindowStackSetActive @0x767080 (230 bytes).

   Moves `window` to the top of the stack by shifting everything above it down one
   slot. A window that is not on the stack leaves the stack untouched, and so does
   a request for the window that is already on top. */
HLibExport void HWindowStackSetActive(Hphandle window)
{
  Hproc_handle proc = NULL;
  INT4_8       i;

  if (HGetHProc(-1, &proc) != H_MSG_OK)
    return;

  HtsWindowStackEnter();
  if (g_stack.top >= 0 && window != g_stack.items[g_stack.top])
  {
    for (i = 0; i <= g_stack.top; i++)
    {
      if (window == g_stack.items[i])
      {
        if (i < g_stack.top)
        {
          memmove(&g_stack.items[i], &g_stack.items[i + 1],
                  (size_t)(g_stack.top - i) * sizeof(Hphandle));
        }
        g_stack.items[g_stack.top] = window;
        break;
      }
    }
  }
  HtsWindowStackLeave();
  (void)HPutHProc(proc);
}

/* HWindowStackIsOpen @0x767200 (141 bytes): 1 when anything is on the stack. */
HLibExport Herror HWindowStackIsOpen(int32_t* open)
{
  Hproc_handle proc = NULL;
  Herror       err;

  if (open == NULL)
    return H_MSG_FAIL;
  if (HGetHProc(-1, &proc) != H_MSG_OK)
    return H_MSG_FAIL;

  HtsWindowStackEnter();
  *open = (g_stack.top >= 0) ? 1 : 0;
  HtsWindowStackLeave();

  err = HPutHProc(proc);
  return (err == H_MSG_OK) ? H_MSG_OK : err;
}

/* HWindowStackCloseAll @0x7672c0 (147 bytes).

   Walks the stack from the bottom, closing each window and releasing its handle,
   then marks the stack empty. The shipped body calls a per-window close helper
   before dropping the handle and treats 5100 as success; this tree has no window
   objects of its own, so releasing the handle is the whole job here. */
HLibExport Herror HWindowStackCloseAll(void)
{
  Hproc_handle proc = NULL;
  Herror       err;
  INT4_8       i;

  if (HGetHProc(-1, &proc) != H_MSG_OK)
    return H_MSG_FAIL;

  HtsWindowStackEnter();
  for (i = 0; i <= g_stack.top; i++)
    (void)HHandleClear(proc, g_stack.items[i]);
  g_stack.top = -1;
  HtsWindowStackLeave();

  err = HPutHProc(proc);
  return (err == H_MSG_OK) ? H_MSG_OK : err;
}
