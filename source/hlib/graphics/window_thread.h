#ifndef HALCONLITE_WINDOW_THREAD_H
#define HALCONLITE_WINDOW_THREAD_H

#include "Halcon.h"
#include "window.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*HtsWindowThreadFn)(Hproc_handle proc);
typedef void (*HtsWindowThreadDestroyFn)(void* data);

void HtsWindowThreadInvoke(Hproc_handle proc, int opid, HtsWindowThreadFn fn);
void HtsWindowThreadDestroy(HtsWindow* w, HtsWindowThreadDestroyFn fn);
void HtsWindowThreadWindowOpened(HtsWindow* w);
bool HtsSystemUseWindowThread(void);

#ifdef __cplusplus
}
#endif

#endif
