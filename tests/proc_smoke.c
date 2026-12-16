/* proc_smoke.c -- behaviour check for the operator call instance layer.
 *
 * Verifies the semantics recovered from halcon.dll:
 *   HTSProcHandle  returns the thread local instance or NULL
 *   HGetHProc      creates one on demand, sets creator while unused,
 *                  increments the usage counter
 *   HPutHProc      decrements the usage counter
 *   HDeleteHProc   unlinks and frees, clearing the thread slot
 *   instances are thread local
 *
 * Build:
 *   cl /nologo /W4 /MT /I include /I source\hlib\base tests\proc_smoke.c ^
 *      /link /LIBPATH:build\vs2019-x64\out\lib\Release halcon.lib
 */

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <stdio.h>

#include "Halcon.h"
#include "hlib/HInstance.h"
#include "hproc_internal.h"

static int failures = 0;

#define CHECK(cond)                                                           \
  do                                                                          \
  {                                                                           \
    if (!(cond))                                                              \
    {                                                                         \
      printf("FAIL line %d: %s\n", __LINE__, #cond);                          \
      failures++;                                                             \
    }                                                                         \
  } while (0)

typedef struct
{
  Hproc_handle handle;
  int          created;
} ThreadProbe;

static DWORD WINAPI probe_thread(LPVOID arg)
{
  ThreadProbe*   probe = (ThreadProbe*)arg;
  Hproc_handle   ph    = NULL;

  probe->handle  = HTSProcHandle(); /* must be NULL: new thread, no slot */
  probe->created = (HGetHProc(99, &ph) == H_MSG_OK) ? 1 : 0;
  if (probe->created)
  {
    probe->handle = ph;
    HPutHProc(ph);
  }
  return 0;
}

int main(void)
{
  Hproc_handle      ph  = NULL;
  Hproc_handle      ph2 = NULL;
  HProcInstance*    inst;
  ThreadProbe       probe;
  HANDLE            thread;

  /* nothing created yet: the thread slot is empty */
  CHECK(HTSProcHandle() == NULL);

  /* HGetHProc creates on demand and installs the instance */
  CHECK(HGetHProc(7, &ph) == H_MSG_OK);
  CHECK(ph != NULL);
  CHECK(HTSProcHandle() == ph);

  inst = (HProcInstance*)ph;
  CHECK(inst->creator == 7);       /* creator written while refcount == 0 */
  CHECK(inst->ctx->refcount == 1);
  CHECK(inst->p58 == 0);

  /* second acquisition keeps the same instance and bumps the counter */
  CHECK(HGetHProc(11, &ph2) == H_MSG_OK);
  CHECK(ph2 == ph);
  CHECK(inst->ctx->refcount == 2);
  CHECK(inst->creator == 7); /* not overwritten while the instance is in use */

  /* returning it twice brings the counter back to zero */
  CHECK(HPutHProc(ph) == H_MSG_OK);
  CHECK(inst->p58 == 1);
  CHECK(inst->ctx->refcount == 1);
  CHECK(HPutHProc(ph) == H_MSG_OK);
  CHECK(inst->ctx->refcount == 0);

  /* with refcount back at zero the next acquisition may set the creator */
  CHECK(HGetHProc(13, &ph2) == H_MSG_OK);
  CHECK(inst->creator == 13);
  HPutHProc(ph2);

  /* instances are thread local */
  probe.handle  = NULL;
  probe.created = 0;
  thread = CreateThread(NULL, 0, probe_thread, &probe, 0, NULL);
  CHECK(thread != NULL);
  WaitForSingleObject(thread, INFINITE);
  CloseHandle(thread);
  CHECK(probe.created == 1);
  CHECK(probe.handle != NULL);
  CHECK(probe.handle != ph);

  /* deleting clears the thread slot and unlinks the instance */
  CHECK(HDeleteHProc(ph, true, H_MSG_OK) == H_MSG_OK);
  CHECK(HTSProcHandle() == NULL);

  /* the other thread's instance is still alive and can be deleted */
  CHECK(HDeleteHProc(probe.handle, true, H_MSG_OK) == H_MSG_OK);

  if (failures == 0)
  {
    printf("proc_smoke: OK\n");
    return 0;
  }
  printf("proc_smoke: %d failure(s)\n", failures);
  return 1;
}