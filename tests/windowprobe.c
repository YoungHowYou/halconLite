/* windowprobe.c -- the window T_ chain through the published C API only.
 *
 * Before source/interfaces/C/windowpro.c existed every one of these symbols was
 * an empty stub in generated/stubs.c answering H_MSG_FAIL (5), which is
 * exactly what hdevelop.exe saw: T_open_window failed, so no window was ever
 * registered and every later display answered 5100.  This probe pins the new
 * bindings: open a buffer window, ask for its extents, clear it, close it.
 */

#include <stdio.h>
#include <string.h>

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>

#include "HalconC.h"

extern Herror HtsSetSystemText(char const* name, char const* value);
extern Herror HClearAllHalconHandlesAndIds(Hproc_handle proc);
extern Hphandle HHandleCopy(Hphandle handle);

static int ThreadCount(void)
{
  PROCESSENTRY32W entry;
  HANDLE          snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  int             count = 0;

  if (snapshot == INVALID_HANDLE_VALUE)
    return -1;
  entry.dwSize = sizeof entry;
  if (Process32FirstW(snapshot, &entry))
  {
    do
    {
      if (entry.th32ProcessID == GetCurrentProcessId())
      {
        HANDLE threads = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        THREADENTRY32 thread;

        if (threads == INVALID_HANDLE_VALUE)
        {
          CloseHandle(snapshot);
          return -1;
        }
        thread.dwSize = sizeof thread;
        if (Thread32First(threads, &thread))
        {
          do
          {
            if (thread.th32OwnerProcessID == GetCurrentProcessId())
              count++;
          } while (Thread32Next(threads, &thread));
        }
        CloseHandle(threads);
        break;
      }
    } while (Process32NextW(snapshot, &entry));
  }
  CloseHandle(snapshot);
  return count;
}

static int failures = 0;

#define CHECK(cond)                                              \
  do                                                             \
  {                                                              \
    if (!(cond))                                                 \
    {                                                            \
      printf("FAIL line %d: %s\n", __LINE__, #cond);             \
      failures++;                                                \
    }                                                            \
  } while (0)

static DWORD WINAPI WindowProbeStress(LPVOID unused)
{
  Htuple row;
  Htuple col;
  Htuple width;
  Htuple height;
  Htuple father;
  Htuple mode;
  Htuple machine;
  Htuple wh;
  int    i;

  (void)unused;
  F_create_tuple_i(&row, 0);
  F_create_tuple_i(&col, 0);
  F_create_tuple_i(&width, 128);
  F_create_tuple_i(&height, 96);
  F_create_tuple_i(&father, 0);
  F_create_tuple_s(&mode, "buffer");
  F_create_tuple_s(&machine, "");
  for (i = 0; i < 25; i++)
  {
    if (T_open_window(row, col, width, height, father, mode, machine, &wh) !=
        H_MSG_OK)
      return 1;
    if (T_close_window(wh) != H_MSG_OK)
      return 1;
  }
  return 0;
}

int main(void)
{
  Htuple row;
  Htuple col;
  Htuple width;
  Htuple height;
  Htuple father;
  Htuple mode;
  Htuple machine;
  Htuple wh;
  Htuple ext[4];
  Htuple param;
  Htuple value;
  Herror err;

  memset(&wh, 0, sizeof wh);
  memset(ext, 0, sizeof ext);

  err = HtsSetSystemText("use_window_thread", "true");
  CHECK(err == H_MSG_OK);

  F_create_tuple_i(&row, 0);
  F_create_tuple_i(&col, 0);
  F_create_tuple_i(&width, 128);
  F_create_tuple_i(&height, 96);
  F_create_tuple_i(&father, 0);
  F_create_tuple_s(&mode, "buffer");
  F_create_tuple_s(&machine, "");

  err = T_open_window(row, col, width, height, father, mode, machine, &wh);
  /* The window is a HANDLE tuple (type 16), not a long: the handle *is* the
     value the later calls take, so it is passed straight through. */
  printf("T_open_window err=%d type=%d num=%lld\n", (int)err, (int)wh.val.type,
         (long long)wh.num);
  CHECK(err == H_MSG_OK);
  CHECK(err == H_MSG_OK && wh.num == 1 && wh.val.type == 16);

  if (err == H_MSG_OK)
  {
    Htuple h = wh;

    err = T_get_window_extents(h, &ext[0], &ext[1], &ext[2], &ext[3]);
    printf("T_get_window_extents err=%d w=%lld h=%lld\n", (int)err,
           (long long)(err == H_MSG_OK ? ext[2].val.par.l : -1),
           (long long)(err == H_MSG_OK ? ext[3].val.par.l : -1));
    CHECK(err == H_MSG_OK);

    F_create_tuple_s(&param, "flush");
    /* "window_title" is the wrong probe for a buffer window: the shipped
       runtime answers 5190 for it there (see HtsWinParamsInit), so ask for a
       parameter every mode carries. */
    err = T_get_window_param(h, param, &value);
    printf("T_get_window_param(flush) err=%d\n", (int)err);
    CHECK(err == H_MSG_OK);

    err = T_clear_window(h);
    printf("T_clear_window err=%d\n", (int)err);
    CHECK(err == H_MSG_OK);

    err = T_close_window(h);
    printf("T_close_window err=%d\n", (int)err);
    CHECK(err == H_MSG_OK);
  }

  {
    Htuple first;
    Htuple second;
    int    baseline = ThreadCount();
    int    count;

    CHECK(baseline > 0);
    err = T_open_window(row, col, width, height, father, mode, machine, &first);
    CHECK(err == H_MSG_OK);
    count = ThreadCount();
    printf("one open window: threads=%d baseline=%d\n", count, baseline);
    CHECK(count == baseline + 1);

    err = T_open_window(row, col, width, height, father, mode, machine, &second);
    CHECK(err == H_MSG_OK);
    count = ThreadCount();
    printf("two open windows: threads=%d baseline=%d\n", count, baseline);
    CHECK(count == baseline + 1);

    err = T_close_window(first);
    CHECK(err == H_MSG_OK);
    count = ThreadCount();
    printf("one remaining window: threads=%d baseline=%d\n", count, baseline);
    CHECK(count == baseline + 1);

    err = T_close_window(second);
    CHECK(err == H_MSG_OK);
    count = ThreadCount();
    printf("last window closed: threads=%d baseline=%d\n", count, baseline);
    CHECK(count == baseline);

    err = T_open_window(row, col, width, height, father, mode, machine, &first);
    CHECK(err == H_MSG_OK);
    CHECK(ThreadCount() == baseline + 1);
    err = T_close_window(first);
    CHECK(err == H_MSG_OK);
    CHECK(ThreadCount() == baseline);

    {
      HANDLE workers[2];
      DWORD  exit_code[2] = {1, 1};

      workers[0] = CreateThread(NULL, 0, WindowProbeStress, NULL, 0, NULL);
      workers[1] = CreateThread(NULL, 0, WindowProbeStress, NULL, 0, NULL);
      CHECK(workers[0] != NULL && workers[1] != NULL);
      if (workers[0] != NULL && workers[1] != NULL)
      {
        WaitForMultipleObjects(2, workers, TRUE, INFINITE);
        GetExitCodeThread(workers[0], &exit_code[0]);
        GetExitCodeThread(workers[1], &exit_code[1]);
        CHECK(exit_code[0] == 0 && exit_code[1] == 0);
      }
      if (workers[0] != NULL)
        CloseHandle(workers[0]);
      if (workers[1] != NULL)
        CloseHandle(workers[1]);
      CHECK(ThreadCount() == baseline);
    }

    err = T_open_window(row, col, width, height, father, mode, machine, &first);
    CHECK(err == H_MSG_OK);
    CHECK(ThreadCount() == baseline + 1);
    CHECK(HHandleCopy(first.val.par.h) != NULL);
    err = HClearAllHalconHandlesAndIds(NULL);
    printf("HClearAllHalconHandlesAndIds err=%d threads=%d baseline=%d\n",
           (int)err, ThreadCount(), baseline);
    CHECK(err == H_MSG_OK);
    CHECK(ThreadCount() == baseline + 1);
    CHECK(T_close_window(first) == H_MSG_OK);
    CHECK(ThreadCount() == baseline);

    err = T_open_window(row, col, width, height, father, mode, machine, &first);
    CHECK(err == H_MSG_OK);
    CHECK(ThreadCount() == baseline + 1);
    err = T_close_window(first);
    CHECK(err == H_MSG_OK);
    CHECK(ThreadCount() == baseline);
  }

  printf(failures == 0 ? "windowprobe: OK\n" : "windowprobe: FAILED\n");
  return failures == 0 ? 0 : 1;
}
