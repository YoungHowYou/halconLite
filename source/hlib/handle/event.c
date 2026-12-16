
/*****************************************************************************
 * event.c -- create_event / signal_event / wait_event / clear_event
 *****************************************************************************
 *
 * HDevelop's event objects are the synchronisation primitive the multithreaded
 * examples use: producer_consumer.hdpl creates one in `init`, signals it from
 * the finalizer and waits on it in the producer and consumer threads.
 *
 * The shipped runtime backs them with the operating system primitive, and so
 * does this file: one Win32 auto-reset event per handle. An auto-reset event
 * is exactly the documented behaviour -- wait_event returns once per
 * signal_event and clears the state, so two consumers cannot both consume one
 * signal.
 *
 * create_event (558) "iio": two control inputs (attribute name and value) that
 * this tree does not interpret, and the handle as the control output.
 * signal_event (555), wait_event (557) and clear_event (554) take the handle as
 * their only control input.
 *
 *****************************************************************************/

#include <windows.h>
#include <stdlib.h>

#include "Halcon.h"

#include "tuple_op.h"
#include "handle.h"

void HtsEventDestroy(void* data)
{
  if (data != NULL)
    CloseHandle((HANDLE)data);
  /* the payload IS the Win32 handle, so there is nothing to free here */
}

void HtsOpCreateEvent(Hproc_handle proc_handle)
{
  HANDLE handle = CreateEventW(NULL, FALSE /* auto reset */, FALSE, NULL);

  if (handle == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  {
    HtsHandle* h = HtsHandleNew(HTS_HANDLE_EVENT, "event", "event",
                                (void*)handle);

    if (h == NULL)
    {
      CloseHandle(handle);
      HProcFail(proc_handle, H_MSG_FAIL);
      return;
    }
    {
      void* value = h;

      HtsOutOwnedHandles(proc_handle, 0, &value, 1);
    }
  }
}

/* The single handle argument of signal/wait/clear, or NULL. */
static HANDLE HtsEventArg(Hproc_handle proc_handle)
{
  HProcParam* slot = HtsInCtrl(proc_handle, 0);
  HtsOutElem* elems;
  INT4_8      n     = 0;
  HtsHandle*  handle;
  HANDLE      event = NULL;

  if (slot == NULL)
    return NULL;
  elems = HtsInElems(slot, &n);
  if (elems == NULL)
    return NULL;
  if (n > 0 && elems[0].kind == 3)
  {
    handle = HtsHandleLookup(elems[0].h);
    if (handle != NULL)
      event = (HANDLE)HtsHandleData(handle, HTS_HANDLE_EVENT);
  }
  free(elems);
  return event;
}

void HtsOpSignalEvent(Hproc_handle proc_handle)
{
  HANDLE event = HtsEventArg(proc_handle);

  if (event == NULL)
  {
    HProcFail(proc_handle, 5200);
    return;
  }
  SetEvent(event);
}

void HtsOpWaitEvent(Hproc_handle proc_handle)
{
  HANDLE event = HtsEventArg(proc_handle);

  if (event == NULL)
  {
    HProcFail(proc_handle, 5200);
    return;
  }
  WaitForSingleObject(event, INFINITE);
}

/* try_wait_event (556) "ie": the non blocking probe the producer procedures of
   producer_consumer.hdpl poll instead of blocking in wait_event.
 *
 * Busy answers "the event has NOT been signalled", not "it has": the producer
 * does `try_wait_event (EventStop, Busy)` and then `while (Busy)` to keep
 * producing, and the finalizer signals EventStop to stop it. Measured against
 * the shipped runtime: the producer writes messages for the whole five seconds
 * and stops when the signal arrives, so an unsignalled event has to answer 1. */
void HtsOpTryWaitEvent(Hproc_handle proc_handle)
{
  HANDLE     event = HtsEventArg(proc_handle);
  INT4_8     busy;
  DWORD      r;

  if (event == NULL)
  {
    HProcFail(proc_handle, 5200);
    return;
  }
  r    = WaitForSingleObject(event, 0);
  busy = (r == WAIT_OBJECT_0) ? 0 : 1;
  HtsOutLongs(proc_handle, 0, &busy, 1);
}

void HtsOpClearEvent(Hproc_handle proc_handle)
{
  HProcParam* slot = HtsInCtrl(proc_handle, 0);
  HtsOutElem* elems;
  INT4_8      n     = 0;
  HtsHandle*  handle;

  if (slot == NULL)
    return;
  elems = HtsInElems(slot, &n);
  if (elems == NULL)
    return;
  if (n > 0 && elems[0].kind == 3)
  {
    handle = HtsHandleLookup(elems[0].h);
    if (HtsHandleKindOf(handle) == HTS_HANDLE_EVENT)
      HtsHandleReleaseHandle(handle);
  }
  free(elems);
}
