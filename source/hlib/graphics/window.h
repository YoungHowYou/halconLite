/*****************************************************************************
 * window.h -- HALCON graphics window state (halcon.dll side)
 *****************************************************************************
 *
 * The window functions are ordinary operators in the shipped runtime
 * (baseline/operators.txt contains open_window, disp_obj, set_part, ...), so
 * they travel the same HcPreCall / HcStoreIC / HcCall / HcLoadOC path as
 * threshold.  Nothing here touches the 400 IO* / IOWIN32* exports: those are
 * the platform raster layer and will be reproduced separately when drawing
 * lands (work item w3).
 *
 * Each window handle carries a logical ID. The window registry owns the
 * corresponding HtsWindow, including its geometry, display part, appearance
 * state and the RGB raster used by iconic-object and text drawing.
 *
 * Measured behaviour (baseline/window_params.txt, probe_window_params.py):
 *
 *   Mode 'buffer' is internally "smart_buffer" (halcon.dll open_window
 *   @0x1aa9d40 clamps it at 0x1aaa263..0x1aaa29d). Only in that mode does
 *   a -1 size borrow the other dimension; every other mode turns -1 into 512.
 *
 *   Width/Height legal range is [-1, 32768] and 0 is invalid:
 *   Width=0 -> 1303, Height=0 -> 1304, Height<=-2 -> 1304.
 *
 *****************************************************************************/

#ifndef HALCONLITE_WINDOW_H
#define HALCONLITE_WINDOW_H

#include "Halcon.h"

#if defined(_WIN32)
#  include <windows.h>
#endif

#include "handle.h"

#ifdef __cplusplus
extern "C" {
#endif

/* open_window Mode, in the order the shipped body tests them. */
typedef enum
{
  HTS_WIN_MODE_VISIBLE = 0,
  HTS_WIN_MODE_INVISIBLE = 1,
  HTS_WIN_MODE_TRANSPARENT = 2,
  HTS_WIN_MODE_BUFFER = 3
} HtsWinMode;

/* One row of get/set_window_param.  `type` mirrors the tuple type the shipped
   runtime answers (1 integer, 2 real, 4 string, 8 mixed of strings). */
typedef struct
{
  char        name[40];
  int         type;
  INT4_8      i;
  double      d;
  char        s[128];
  char        mixed[3][64];
  int         mixed_n;
} HtsWinParam;

#define HTS_WIN_PARAM_COUNT 21
/* Part a freshly opened window starts with (bin/hrun.exe: 0,0,511,511). */
#define HTS_WIN_PART_DEFAULT 512
#define HTS_WIN_CAPTION_LEN 64

/* One mouse event injected through send_mouse_*_event.  `row' and `col' are
   the window coordinates exactly as the caller passed them (measured: after
   send_mouse_down_event (WH, 74, 266, 1) a following get_mposition answers
   74, 266, 1), `type' is 0 down, 1 up, 2 drag, 3 double click. */
typedef struct
{
  INT4_8 type;
  INT4_8 row;
  INT4_8 col;
  INT4_8 button;
} HtsWinEvent;

#define HTS_WIN_EVENT_MAX 64
/* How long get_mbutton and the draw_* operators wait for the next injected
   event before answering H_MSG_FAIL instead of blocking the caller forever. */
#define HTS_WIN_EVENT_WAIT_MS 30000

typedef struct
{
  /* geometry, already resolved from -1 */
  INT4_8      row, col, width, height;
  /* display part, defaults to the full window */
  INT4_8      part_r1, part_c1, part_r2, part_c2;
  HtsWinMode  mode;
  char        type[24];        /* 'WIN32-Window' */

  /* appearance, set by set_color / set_draw / ... */
  char        color[512];
  double      line_width;
  /* get_line_width mirrors the type set_line_width was given: measured,
     the default answers the integer 1, set_line_width (W, 3) keeps an
     integer and set_line_width (W, 2.5) answers a real. */
  int         line_width_is_int;
  INT4_8      line_approx;
  INT4_8*     line_style;
  INT4_8      line_style_num;
  INT4_8      colored;
  char        draw[16];
  char        shape[32];
  char        paint[128];
  char        lut[128];
  char        contour_style[32];
  char        font[128];
  INT4_8      tpos_row, tpos_col;

  /* the 19 get/set_window_param attributes */
  HtsWinParam params[HTS_WIN_PARAM_COUNT];

  /* raster buffer, allocated by w3 (NULL until drawing lands).  The size it
     was allocated for is kept so a later set_window_extents cannot make the
     drawing code write past the end of it. */
  unsigned char* raster;
  int            raster_channels;
  int            raster_width;
  int            raster_height;

  /* get_window_pointer3 hands out three separate byte planes, while the
     drawing code keeps one interleaved RGB buffer.  The planes are allocated on
     the first query and refreshed from the raster whenever it changed, so the
     pointers stay valid for as long as the window lives -- HDevelop reads them
     directly after the call returns. */
  unsigned char* plane[3];
  int            plane_w, plane_h;
  int            plane_dirty;

  /* Content-update callback registered by the front end (HDevelop) through
     set_content_update_callback.  Recovered from hdevelop.exe: the hook is
       longlong fn(longlong ctx)  ->  QMetaObject::invokeMethod(ctx,
                                      "TriggerUpdate", Qt::QueuedConnection)
     i.e. it only queues a repaint of the caller's widget, so calling it after
     every change is both safe and required -- without it the front end never
     learns that the surface changed and shows a blank window. */
  void*          update_fn;
  void*          update_ctx;

  /* open_window's FatherWindow is a live HWND (measured: mode 'invisible',
     640x480, father valid), so the shipped runtime creates a child window there
     and paints into it.  dib is the BGRA staging buffer StretchDIBits needs
     because the raster is interleaved RGB. */
  void*          hwnd;
  void*          parent_hwnd;
  unsigned long  owner_thread;
  unsigned char* dib;
  int            dib_w, dib_h;

  /* Pointer state and the queue the interactive operators drain.  The front
     end injects events asynchronously while get_mbutton or a draw_* operator
     sits waiting, which is why a plain "read the last value" is not enough. */
  INT4_8         mouse_row, mouse_col, mouse_button;
  HtsWinEvent    events[HTS_WIN_EVENT_MAX];
  int            ev_head, ev_tail;
#if defined(_WIN32)
  CRITICAL_SECTION event_lock;
  CONDITION_VARIABLE event_cv;
#endif
} HtsWindow;

/* Payload of the HTS_HANDLE_WINDOW kind.  Returns NULL for a missing or
   foreign handle. */
HtsWindow* HtsWindowOf(Hproc_handle proc_handle, int par);

/* The window operators.  Registered from opdispatch.c. */
/* Payload destructor for HTS_HANDLE_WINDOW (handle.c dispatches here). */
void HtsWindowDestroy(void* data);

void HtsOpOpenWindow(Hproc_handle proc_handle);
void HtsOpCloseWindow(Hproc_handle proc_handle);
void HtsOpClearWindow(Hproc_handle proc_handle);
void HtsOpGetWindowExtents(Hproc_handle proc_handle);
void HtsOpSetWindowExtents(Hproc_handle proc_handle);
void HtsOpGetWindowPointer3(Hproc_handle proc_handle);
void HtsOpSetPart(Hproc_handle proc_handle);
void HtsOpGetPart(Hproc_handle proc_handle);
void HtsOpGetTposition(Hproc_handle proc_handle);
void HtsOpGetMposition(Hproc_handle proc_handle);
void HtsOpGetMbutton(Hproc_handle proc_handle);
void HtsOpSendMouseDownEvent(Hproc_handle proc_handle);
void HtsOpSendMouseUpEvent(Hproc_handle proc_handle);
void HtsOpSendMouseDragEvent(Hproc_handle proc_handle);
void HtsOpSendMouseDoubleClickEvent(Hproc_handle proc_handle);
void HtsOpDrawRectangle1(Hproc_handle proc_handle);
void HtsOpDrawLine(Hproc_handle proc_handle);
void HtsOpDrawPoint(Hproc_handle proc_handle);
void HtsOpDrawCircle(Hproc_handle proc_handle);
void HtsOpDrawEllipse(Hproc_handle proc_handle);
void HtsOpConvertCoordinatesImageToWindow(Hproc_handle proc_handle);
void HtsOpConvertCoordinatesWindowToImage(Hproc_handle proc_handle);
void HtsOpGetShape(Hproc_handle proc_handle);
void HtsOpGetPaint(Hproc_handle proc_handle);
void HtsOpGetDraw(Hproc_handle proc_handle);
void HtsOpGetLineWidth(Hproc_handle proc_handle);
void HtsOpGetLineApprox(Hproc_handle proc_handle);
void HtsOpGetLineStyle(Hproc_handle proc_handle);
void HtsOpGetLut(Hproc_handle proc_handle);
void HtsOpGetContourStyle(Hproc_handle proc_handle);
void HtsOpSetColor(Hproc_handle proc_handle);
void HtsOpSetColored(Hproc_handle proc_handle);
void HtsOpSetDraw(Hproc_handle proc_handle);
void HtsOpSetLineWidth(Hproc_handle proc_handle);
void HtsOpSetLineApprox(Hproc_handle proc_handle);
void HtsOpSetLineStyle(Hproc_handle proc_handle);
void HtsOpSetPaint(Hproc_handle proc_handle);
void HtsOpSetShape(Hproc_handle proc_handle);
void HtsOpSetLut(Hproc_handle proc_handle);
void HtsOpSetContourStyle(Hproc_handle proc_handle);
void HtsOpGetWindowParam(Hproc_handle proc_handle);
void HtsOpSetWindowParam(Hproc_handle proc_handle);
void HtsOpSetContentUpdateCallback(Hproc_handle proc_handle);
void HtsOpQueryWindowType(Hproc_handle proc_handle);
void HtsOpGetWindowType(Hproc_handle proc_handle);
void HtsOpSetFont(Hproc_handle proc_handle);
void HtsOpGetFont(Hproc_handle proc_handle);
void HtsOpGetFontExtents(Hproc_handle proc_handle);
void HtsOpGetStringExtents(Hproc_handle proc_handle);
void HtsOpSetTposition(Hproc_handle proc_handle);
void HtsOpWriteString(Hproc_handle proc_handle);
void HtsOpDispObj(Hproc_handle proc_handle);
void HtsOpDispRegion(Hproc_handle proc_handle);
void HtsOpDispImage(Hproc_handle proc_handle);
void HtsOpDispXld(Hproc_handle proc_handle);
void HtsOpDispText(Hproc_handle proc_handle);
void HtsOpDumpWindowImage(Hproc_handle proc_handle);

#ifdef __cplusplus
}
#endif

#endif /* HALCONLITE_WINDOW_H */