/*****************************************************************************
 * window.c -- HALCON graphics window state (halcon.dll side)
 *****************************************************************************
 *
 * See window.h for the ordinary operator path and the measured -1 size and
 * parameter rules. Window state, the RGB raster, iconic-object drawing and
 * text rendering live here; dump_window_image exposes the raster for tests.
 *
 *****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif


#include "Halcon.h"

#include "tuple_op.h"
#include "objparam.h"
#include "handle.h"
#include "window.h"
#include "window_thread.h"
#include "imgbase.h"

extern HProcParam* HtsInCtrlSlotOf(HProcContext* ctx, int par);

/* Error codes, all from baseline/error_text.txt. */
#define HTS_ERR_WRONG_VAL_3   1303  /* Wrong value of control parameter 3 */
#define HTS_ERR_WRONG_VAL_4   1304  /* Wrong value of control parameter 4 */
#define HTS_ERR_WRONG_NUM_5   1405  /* Wrong number of values of ctrl par 5 */
#define HTS_ERR_WRONG_NUM_6   1406
#define HTS_ERR_WRONG_VAL_6   1306
#define HTS_ERR_WIN_NUMBER    5100  /* Wrong (logical) window number */
#define HTS_ERR_WIN_OPEN      5101  /* Error while opening the window */
#define HTS_ERR_WIN_COORD     5102  /* Wrong window coordinates */
#define HTS_ERR_PART_HEIGHT   5174 /* 0x1436 */
#define HTS_ERR_PART_WIDTH    5175 /* 0x1437 */
#define HTS_ERR_CTRL_COUNT    1402 /* wrong number of values of control param */
#define HTS_ERR_CTRL_VALUE    1302 /* wrong value of control parameter        */
#define HTS_ERR_COLOR         5105 /* Unknown color                           */
#define HTS_ERR_DRAW_MODE     5107 /* Wrong filling mode for regions          */
#define HTS_ERR_NO_WINDOW     5106  /* No window has been opened ... */
#define HTS_ERR_WIN_SIZE      5122  /* Wrong window size */
#define HTS_ERR_WIN_TYPE      5123  /* Wrong window type */
#define HTS_ERR_WIN_MODE      5145  /* Wrong mode while opening a window */
#define HTS_ERR_HANDLE_CLEARED 2454  /* HALCON handle was already cleared */
#define HTS_ERR_WIN_PARAM     5190  /* Invalid window parameter */
#define HTS_ERR_WIN_PARAM_VAL 5191  /* Invalid value for window parameter */

/* Size limits, measured: legal [-1, 32768], 0 invalid. */
#define HTS_WIN_SIZE_MAX      32768
#define HTS_WIN_SIZE_DEFAULT  512

/* The window type every window reports.  query_window_type and get_window_type
   never appear in the 921 official example scripts, so this follows the shipped
   Windows build rather than trying to describe our headless reality. */
#define HTS_WIN_TYPE_NAME     "WIN32-Window"

/* set_window_type selects the output device that the *next* open_window
   creates: its documented signature is set_window_type ( : : WindowType : ),
   i.e. one control parameter and no window handle.  The front end relies on
   that ordering, so the type has to be a global that open_window reads. */
static char g_window_type_name[64] = "WIN32-Window";

/* Font of a fresh window, measured with get_font. */
#define HTS_WIN_FONT_DEFAULT  "default-Normal-12"

/* get_font_extents, measured; get_string_extents answers the first two of these
   as its Ascent and Descent for every string. */
#define HTS_FONT_MAX_WIDTH    12.9492
#define HTS_FONT_MAX_HEIGHT   3.01172
#define HTS_FONT_MAX_ASCENT   30.8613
#define HTS_FONT_MAX_DESCENT  20.5137
#define HTS_STRING_HEIGHT     9.0

/* Per-character advance width for U+0020..U+007E with 'default-Normal-12'.
   Measured from the shipped runtime with tools/probe_window_params.py; the
   table is linear, width(s) == sum(width(c) for c in s) holds to 1e-5. */
static double const g_char_width[95] = {
  3.287109375, 3.41015625, 4.705078125, 7.08984375, 6.46875, 9.8203125,
  9.603515625, 2.759765625, 3.62109375, 3.62109375, 5.00390625, 8.208984375,
  2.6015625, 4.798828125, 2.6015625, 4.67578125, 6.46875, 6.46875,
  6.46875, 6.46875, 6.46875, 6.46875, 6.46875, 6.46875,
  6.46875, 6.46875, 2.6015625, 2.6015625, 8.208984375, 8.208984375,
  8.208984375, 5.37890625, 11.4609375, 7.740234375, 6.87890625, 7.4296875,
  8.4140625, 6.0703125, 5.859375, 8.232421875, 8.51953125, 3.193359375,
  4.283203125, 6.9609375, 5.6484375, 10.775390625, 8.9765625, 9.046875,
  6.720703125, 9.046875, 7.177734375, 6.375, 6.287109375, 8.244140625,
  7.453125, 11.208984375, 7.078125, 6.6328125, 6.84375, 3.62109375,
  4.546875, 3.62109375, 8.208984375, 4.98046875, 3.216796875, 6.10546875,
  7.0546875, 5.54296875, 7.06640625, 6.275390625, 3.755859375, 7.06640625,
  6.791015625, 2.90625, 2.90625, 5.96484375, 2.90625, 10.3359375,
  6.791015625, 7.03125, 7.0546875, 7.06640625, 4.171875, 5.091796875,
  4.06640625, 6.791015625, 5.748046875, 8.671875, 5.5078125, 5.806640625,
  5.42578125, 3.62109375, 2.87109375, 3.62109375, 8.208984375,
};static double HtsCharWidth(unsigned char c)
{
  if (c >= 0x20 && c <= 0x7e)
    return g_char_width[c - 0x20];
  return 0.0;
}

/* ---- parameter slot helpers --------------------------------------------- */

static char const* HtsSlotText(HProcParam const* p, int i, char* buf,
                               size_t size)
{
  if (p == NULL || i >= p->num)
  {
    buf[0] = 0;
    return buf;
  }
  if (HtsElemIsString(p, i))
  {
    char const* s = HtsElemString(p, i);

    snprintf(buf, size, "%s", s != NULL ? s : "");
    return buf;
  }
  if (p->type == HPROC_PARAM_TYPE_DOUBLE)
    snprintf(buf, size, "%g", HtsElemDouble(p, i));
  else
    snprintf(buf, size, "%lld", (long long)HtsElemLong(p, i));
  return buf;
}

/* hdevelop hands dump_window_image a two element mixed tuple instead of the
   bare handle: T_dump_window_image stores its Hphandle argument verbatim with
   HcStoreICT (see the disassembly of bin/halconc.dll rva 0x117300) and that
   Hphandle carries num 2.  The shipped runtime accepts it, so the first
   handle element is taken. */
static void* HtsSlotHandle(HProcParam const* p)
{
  if (p == NULL || p->num < 1)
    return NULL;
  if (p->type == HPROC_PARAM_TYPE_HANDLE)
  {
    if (p->capacity == 0)
      return p->value.p;
    return p->elem.p != NULL ? ((void**)p->elem.p)[0] : NULL;
  }
  if (p->type == HPROC_PARAM_TYPE_MIXED && p->elem.p != NULL)
  {
    Hcpar const* e = (Hcpar const*)p->elem.p;
    char const*  dbg = getenv("HTS_WIN_DBG");

    if (dbg != NULL && dbg[0] != '\0')
    {
      FILE* f = fopen(dbg, "a");

      if (f != NULL)
      {
        int k;

        for (k = 0; k < (int)p->num && k < 4; k++)
          fprintf(f, "  handle-elem[%d] type=%d l=%lld h=%p\n", k,
                  (int)e[k].type, (long long)e[k].par.l,
                  (void*)e[k].par.h);
        fflush(f);
        fclose(f);
      }
    }
    if (e[0].type == HPROC_PARAM_TYPE_HANDLE)
      return (void*)e[0].par.h;
  }
  return NULL;
}

/* Number of elements of a control parameter, 0 when absent. */
static INT4_8 HtsSlotCount(HProcParam const* p)
{
  return p != NULL ? p->num : 0;
}

/* A numeric control parameter with exactly one element; returns false when the
   slot is not scalar. */
static bool HtsSlotOne(HProcParam const* p, INT4_8* out)
{
  if (p == NULL || p->num != 1)
    return false;
  if (p->type == HPROC_PARAM_TYPE_DOUBLE)
    *out = (INT4_8)HtsElemDouble(p, 0);
  else
    *out = HtsElemLong(p, 0);
  return true;
}

/* ---- the 20 get/set_window_param attributes ----------------------------- */

/* Defaults measured with the shipped runtime (baseline/window_params.txt).
   The order is the order of the disassembled name table at halcon.dll rva
   0x3f89aa8..0x3f89bdc plus anti_aliasing and interactive_plot, which the
   documentation omits but real scripts pass. */
static void HtsWinParamsInit(HtsWinParam* v, HtsWinMode mode)
{
  int k;

  memset(v, 0, sizeof(HtsWinParam) * HTS_WIN_PARAM_COUNT);
  for (k = 0; k < HTS_WIN_PARAM_COUNT; k++)
    v[k].type = HPROC_PARAM_TYPE_STRING;

  snprintf(v[0].name, sizeof v[0].name, "flush");
  snprintf(v[0].s, sizeof v[0].s, "true");
  snprintf(v[1].name, sizeof v[1].name, "region_quality");
  snprintf(v[1].s, sizeof v[1].s, "low");
  snprintf(v[2].name, sizeof v[2].name, "background_color");
  snprintf(v[2].s, sizeof v[2].s, "#000000");
  snprintf(v[3].name, sizeof v[3].name, "window_title");
  if (mode == HTS_WIN_MODE_BUFFER)
    v[3].type = -HTS_ERR_WIN_PARAM;  /* buffered windows reject the query */
  else
    snprintf(v[3].s, sizeof v[3].s, "HALCON-window");
  snprintf(v[4].name, sizeof v[4].name, "anti_aliasing");
  snprintf(v[4].s, sizeof v[4].s, "true");
  snprintf(v[5].name, sizeof v[5].name, "graphics_stack");
  snprintf(v[5].s, sizeof v[5].s, "false");
  snprintf(v[6].name, sizeof v[6].name, "graphics_stack_max_element_num");
  v[6].type = HPROC_PARAM_TYPE_LONG;
  v[6].i = -1;
  snprintf(v[7].name, sizeof v[7].name, "graphics_stack_max_memory_size");
  v[7].type = HPROC_PARAM_TYPE_LONG;
  v[7].i = -1;
  snprintf(v[8].name, sizeof v[8].name, "pixel_grid_enable");
  snprintf(v[8].s, sizeof v[8].s, "false");
  snprintf(v[9].name, sizeof v[9].name, "pixel_grid_min_resolution");
  v[9].type = HPROC_PARAM_TYPE_DOUBLE;
  v[9].d = 20.0;
  snprintf(v[10].name, sizeof v[10].name, "pixel_grid_color");
  snprintf(v[10].s, sizeof v[10].s, "#696969c0");
  snprintf(v[11].name, sizeof v[11].name, "pixel_grid_line_width");
  v[11].type = HPROC_PARAM_TYPE_DOUBLE;
  v[11].d = 1.0;
  snprintf(v[12].name, sizeof v[12].name, "angle_of_view");
  v[12].type = HPROC_PARAM_TYPE_DOUBLE;
  v[12].d = 1.22173;
  snprintf(v[13].name, sizeof v[13].name, "axis_captions");
  v[13].type = 8;
  v[13].mixed_n = 3;
  snprintf(v[14].name, sizeof v[14].name, "plot_quality");
  snprintf(v[14].s, sizeof v[14].s, "medium");
  snprintf(v[15].name, sizeof v[15].name, "scale_plot");
  snprintf(v[15].s, sizeof v[15].s, "true");
  snprintf(v[16].name, sizeof v[16].name, "display_grid");
  snprintf(v[16].s, sizeof v[16].s, "true");
  snprintf(v[17].name, sizeof v[17].name, "display_axes");
  snprintf(v[17].s, sizeof v[17].s, "true");
  snprintf(v[18].name, sizeof v[18].name, "interactive_plot");
  snprintf(v[18].s, sizeof v[18].s, "false");
  snprintf(v[19].name, sizeof v[19].name, "event_handling_on");
  snprintf(v[19].s, sizeof v[19].s, "true");
  /* get_window_param (WindowHandle, 'type', Value) answers the back end name,
     the same string get_window_type reports for this window. HDevelop asks for
     it right after dev_open_window and reports "creating the image window
     failed" when the query is rejected with 5190. */
  snprintf(v[20].name, sizeof v[20].name, "type");
  snprintf(v[20].s, sizeof v[20].s, "%s", HTS_WIN_TYPE_NAME);

  (void)k;
}

/* HTS_WINPARAM_LOG: record the parameter names HDevelop sets, so the table can
   be completed from observation instead of guesswork. */
static void HtsLogWinParam(char const* what, char const* name)
{
  static FILE* f = NULL;
  static int   init = 0;

  if (!init)
  {
    char const* p = getenv("HTS_WINPARAM_LOG");

    init = 1;
    if (p != NULL && p[0] != '\0')
      f = fopen(p, "a");
  }
  if (f != NULL)
  {
    fprintf(f, "%s|%s\n", what, name != NULL ? name : "");
    fflush(f);
  }
}

static HtsWinParam* HtsWinParamFind(HtsWindow* w, char const* name)
{
  int k;

  for (k = 0; k < HTS_WIN_PARAM_COUNT; k++)
    if (strcmp(w->params[k].name, name) == 0)
      return &w->params[k];
  return NULL;
}

/* ---- raster surface ----------------------------------------------------- */

/* Colour table.  HALCON names a fixed palette; the values are the ones the
   shipped runtime paints with, verified against dump_window_image in
   tests/hdev/window_draw.hdev. */
typedef struct
{
  char const*   name;
  unsigned char r, g, b;
} HtsWinColor;

/* The 64 named colours, in the order the shipped table holds them (halcon.dll
   file offset 0x495f400, stride 0x2b = 3 RGB bytes plus a 40 byte name field,
   ending at 0x495fec0). Values cross-checked with the runtime through
   dump_window_image. The table holds 'gray'; 'grey' spellings are redirected by
   HtsParseColor because the runtime accepts them (measured). */
static HtsWinColor const g_colors[] = {
  {"black",   0,   0,   0}, {"white", 255, 255, 255},
  {"red", 255,   0,   0}, {"green",   0, 255,   0},
  {"blue",   0,   0, 255}, {"dim gray", 105, 105, 105},
  {"gray", 190, 190, 190}, {"light gray", 211, 211, 211},
  {"cyan",   0, 255, 255}, {"magenta", 255,   0, 255},
  {"yellow", 255, 255,   0}, {"medium slate blue", 123, 104, 238},
  {"coral", 255, 127,  80}, {"slate blue", 106,  90, 205},
  {"spring green",   0, 255, 127}, {"orange red", 255,  69,   0},
  {"dark olive green",  85, 107,  47}, {"pink", 255, 192, 203},
  {"cadet blue",  95, 158, 160}, {"goldenrod", 218, 165,  32},
  {"orange", 255, 165,   0}, {"gold", 255, 215,   0},
  {"forest green",  34, 139,  34}, {"cornflower blue", 100, 149, 237},
  {"navy",   0,   0, 128}, {"turquoise",  64, 224, 208},
  {"dark slate blue",  72,  61, 139}, {"light blue", 173, 216, 230},
  {"indian red", 205,  92,  92}, {"violet red", 208,  32, 144},
  {"light steel blue", 176, 196, 222}, {"medium blue",   0,   0, 205},
  {"khaki", 240, 230, 140}, {"violet", 238, 130, 238},
  {"firebrick", 178,  34,  34}, {"midnight blue",  25,  25, 112},
  {"sea green",  46, 139,  87}, {"dark turquoise",   0, 206, 209},
  {"orchid", 218, 112, 214}, {"sienna", 160,  82,  45},
  {"medium orchid", 186,  85, 211}, {"medium forest green", 107, 142,  35},
  {"medium turquoise",  72, 209, 204}, {"medium violet red", 199,  21, 133},
  {"salmon", 250, 128, 114}, {"blue violet", 138,  43, 226},
  {"tan", 210, 180, 140}, {"pale green", 152, 251, 152},
  {"sky blue", 135, 206, 235}, {"medium goldenrod", 234, 234, 173},
  {"plum", 221, 160, 221}, {"thistle", 216, 191, 216},
  {"dark orchid", 153,  50, 204}, {"maroon", 176,  48,  96},
  {"dark green",   0, 100,   0}, {"steel blue",  70, 130, 180},
  {"medium spring green",   0, 250, 154}, {"medium sea green",  60, 179, 113},
  {"yellow green", 154, 205,  50}, {"medium aquamarine", 102, 205, 170},
  {"lime green",  50, 205,  50}, {"aquamarine", 127, 255, 212},
  {"wheat", 245, 222, 179}, {"green yellow", 173, 255,  47},
};
#define HTS_COLOR_COUNT ((int)(sizeof(g_colors) / sizeof(g_colors[0])))

static int HtsHexDigit(char c)
{
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;
  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;
  return -1;
}

/* Parse a colour the way the shipped runtime does (measured with hrun):
 *
 *   '#rrggbb'       exactly seven characters, either hex case
 *   '#rrggbbaa'     alpha blends the colour with what is already in the
 *                   window, truncated: painting (0,0,128) at alpha 128 over
 *                   (190,190,190) answers (94,94,158), i.e.
 *                   out = (fg*a + bg*(255-a)) / 255
 *   palette name    case sensitive; a 'grey' spelling that misses the table is
 *                   retried as 'gray'
 *
 * Anything else is an unknown colour, which set_color reports as 5105. */
static bool HtsParseColorAlpha(char const* text, unsigned char rgb[3],
                              unsigned int* alpha)
{
  size_t k;
  size_t n;

  *alpha = 255u;

  if (text == NULL || text[0] == 0)
    return false;
  if (text[0] == '#')
  {
    unsigned int v[8];
    unsigned int a = 255;

    n = strlen(text);
    if (n != 7 && n != 9)
      return false;
    for (k = 1; k < n; k++)
    {
      int d = HtsHexDigit(text[k]);

      if (d < 0)
        return false;
      v[k - 1] = (unsigned int)d;
    }
    rgb[0] = (unsigned char)((v[0] << 4) | v[1]);
    rgb[1] = (unsigned char)((v[2] << 4) | v[3]);
    rgb[2] = (unsigned char)((v[4] << 4) | v[5]);
    if (n == 9)
      a = (v[6] << 4) | v[7];
    *alpha = a;
    return true;
  }
  for (k = 0; k < (size_t)HTS_COLOR_COUNT; k++)
    if (strcmp(g_colors[k].name, text) == 0)
    {
      rgb[0] = g_colors[k].r;
      rgb[1] = g_colors[k].g;
      rgb[2] = g_colors[k].b;
      return true;
    }
  if (strstr(text, "grey") != NULL)
  {
    char alt[64];
    char* p;

    if (strlen(text) < sizeof alt)
    {
      strcpy(alt, text);
      while ((p = strstr(alt, "grey")) != NULL)
      {
        *p = 'g'; p[1] = 'r'; p[2] = 'a'; p[3] = 'y';
      }
      return HtsParseColorAlpha(alt, rgb, alpha);
    }
  }
  return false;
}

static bool HtsParseColor(char const* text, unsigned char rgb[3])
{
  unsigned int alpha;

  return HtsParseColorAlpha(text, rgb, &alpha);
}

/* The window owns a width*height RGB buffer once something is drawn. */
static bool HtsRasterEnsure(HtsWindow* w)
{
  size_t bytes;

  if (w->width <= 0 || w->height <= 0)
    return false;
  if (w->raster != NULL && w->raster_width == (int)w->width &&
      w->raster_height == (int)w->height)
    return true;
  free(w->raster);
  w->raster = NULL;
  w->raster_width = 0;
  w->raster_height = 0;
  /* the planes mirror this buffer, so they have to go with it */
  free(w->plane[0]);
  free(w->plane[1]);
  free(w->plane[2]);
  w->plane[0] = w->plane[1] = w->plane[2] = NULL;
  w->plane_w = w->plane_h = 0;
  w->plane_dirty = 1;
  bytes = (size_t)w->width * (size_t)w->height * 3u;
  w->raster = (unsigned char*)malloc(bytes);
  if (w->raster == NULL)
    return false;
  w->raster_channels = 3;
  w->raster_width = (int)w->width;
  w->raster_height = (int)w->height;
  return true;
}

static void HtsRasterFill(HtsWindow* w, unsigned char r, unsigned char g,
                          unsigned char b)
{
  size_t bytes;
  size_t words;
  size_t i;
  uint32_t pattern;
  uint32_t* out;

  if (!HtsRasterEnsure(w))
    return;
  w->plane_dirty = 1;
  bytes = (size_t)w->width * (size_t)w->height * 3u;
  pattern = (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16) |
            ((uint32_t)r << 24);
  out = (uint32_t*)w->raster;
  words = bytes / 4u;
  for (i = 0; i < words; i++)
    out[i] = pattern;
  for (i = words * 4u; i < bytes; i++)
    w->raster[i] = (i % 3u == 0) ? r : (i % 3u == 1 ? g : b);
}

/* Write one pixel, alpha blending with what is already there. The shipped
   runtime truncates (measured: see HtsParseColorAlpha). alpha == 255 is the
   common case and writes straight through. */
static void HtsRasterSet(HtsWindow* w, INT4_8 row, INT4_8 col,
                         unsigned char const rgb[3], unsigned int alpha)
{
  size_t off;

  if (row < 0 || col < 0 || row >= w->height || col >= w->width)
    return;
  if (!HtsRasterEnsure(w))
    return;
  w->plane_dirty = 1;
  off = ((size_t)row * (size_t)w->width + (size_t)col) * 3u;
  if (alpha >= 255u)
  {
    w->raster[off + 0] = rgb[0];
    w->raster[off + 1] = rgb[1];
    w->raster[off + 2] = rgb[2];
    return;
  }
  w->raster[off + 0] = (unsigned char)(((unsigned int)rgb[0] * alpha +
                                       (unsigned int)w->raster[off + 0] *
                                           (255u - alpha)) / 255u);
  w->raster[off + 1] = (unsigned char)(((unsigned int)rgb[1] * alpha +
                                       (unsigned int)w->raster[off + 1] *
                                           (255u - alpha)) / 255u);
  w->raster[off + 2] = (unsigned char)(((unsigned int)rgb[2] * alpha +
                                       (unsigned int)w->raster[off + 2] *
                                           (255u - alpha)) / 255u);
}

static HtsWindow* HtsRequireWindow(Hproc_handle proc_handle, int par);

/* ---- native window surface ---------------------------------------------- *
 *
 * open_window creates a child window in FatherWindow when one is given.  The
 * front end passes a live HWND (measured: mode 'invisible', 640x480, father
 * answers IsWindow() == 1 at call time), so the window has to exist and paint
 * the raster for anything to appear. */
#if defined(_WIN32)

static void HtsWinBlit(HtsWindow* w, HDC dc, int cx, int cy)
{
  BITMAPINFO bi;
  size_t     n;
  size_t     i;

  if (!HtsRasterEnsure(w))
    return;
  n = (size_t)w->width * (size_t)w->height;
  if (w->dib == NULL || w->dib_w != (int)w->width || w->dib_h != (int)w->height)
  {
    free(w->dib);
    w->dib = (unsigned char*)malloc(n * 4u);
    if (w->dib == NULL)
    {
      w->dib_w = w->dib_h = 0;
      return;
    }
    w->dib_w = (int)w->width;
    w->dib_h = (int)w->height;
  }
  for (i = 0; i < n; i++)
  {
    w->dib[i * 4u + 0] = w->raster[i * 3u + 2]; /* B */
    w->dib[i * 4u + 1] = w->raster[i * 3u + 1]; /* G */
    w->dib[i * 4u + 2] = w->raster[i * 3u + 0]; /* R */
    w->dib[i * 4u + 3] = 0;
  }
  memset(&bi, 0, sizeof bi);
  bi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth       = (LONG)w->width;
  bi.bmiHeader.biHeight      = -(LONG)w->height; /* top-down */
  bi.bmiHeader.biPlanes      = 1;
  bi.bmiHeader.biBitCount    = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  StretchDIBits(dc, 0, 0, cx, cy, 0, 0, (int)w->width, (int)w->height, w->dib,
                &bi, DIB_RGB_COLORS, SRCCOPY);
}

static LRESULT CALLBACK HtsWinProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
  HtsWindow* w = (HtsWindow*)GetWindowLongPtrW(h, GWLP_USERDATA);

  if (msg == WM_PAINT)
  {
    PAINTSTRUCT ps;
    HDC         dc = BeginPaint(h, &ps);

    if (w != NULL)
    {
      RECT rc;

      GetClientRect(h, &rc);
      HtsWinBlit(w, dc, rc.right - rc.left, rc.bottom - rc.top);
    }
    EndPaint(h, &ps);
    return 0;
  }
  if (msg == WM_ERASEBKGND)
    return 1;
  return DefWindowProcW(h, msg, wp, lp);
}

static void HtsWinLog(char const* fmt, ...)
{
  char const* p = getenv("HTS_WIN_DBG");
  FILE*       f;
  va_list     ap;

  if ((p == NULL) || (p[0] == 0))
    return;
  f = fopen(p, "a");
  if (f == NULL)
    return;
  va_start(ap, fmt);
  vfprintf(f, fmt, ap);
  va_end(ap);
  fclose(f);
}

static void HtsWinRepaint(HtsWindow* w);

static void HtsWinCreateSurface(HtsWindow* w, void* father)
{
  static bool registered = false;
  HINSTANCE   inst;
  HWND        h;
  bool        top_level;

  if (getenv("HTS_WIN_NOSURFACE") != NULL)
  {
    /* No child window: paint into the caller's widget instead.  HDevelop hides
       any child window we create and repaints the widget itself, so writing the
       pixels into that widget is the only way it can ever show them. */
    w->parent_hwnd = father;
    HtsWinLog("surface parent-paint father=%p %dx%d\n", father,
              (int)w->width, (int)w->height);
    return;
  }
  /* A 'visible' window without a father is a top level window of its own, not
     a child: measured, HDevelop never opens one that way, but a script that
     calls open_window (Row, Column, Width, Height, 0, 'visible', Title, W)
     expects a window on the desktop.  Everything else without a father stays
     surface-less (a buffer window has no device). */
  top_level = (father == NULL || father == (void*)(intptr_t)-1);
  if (top_level && w->mode != HTS_WIN_MODE_VISIBLE)
  {
    HtsWinLog("surface skip father=%p mode=%d\n", father, (int)w->mode);
    return;
  }
  inst = (HINSTANCE)GetModuleHandleW(NULL);
  if (!registered)
  {
    WNDCLASSEXW wc;

    memset(&wc, 0, sizeof wc);
    wc.cbSize        = sizeof wc;
    wc.style         = CS_OWNDC;
    wc.lpfnWndProc   = HtsWinProc;
    wc.hInstance     = inst;
    wc.hCursor       = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.lpszClassName = L"HALCON";
    if (RegisterClassExW(&wc) == 0 &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    {
      HtsWinLog("surface RegisterClass failed err=%lu\n", GetLastError());
      return;
    }
    registered = true;
  }
  if (top_level)
  {
    RECT  rc;
    DWORD style = WS_POPUP | WS_CLIPCHILDREN | WS_CAPTION | WS_GROUP;
    int   ww = (int)w->width;
    int   hh = (int)w->height;

    rc.left = 0; rc.top = 0; rc.right = ww; rc.bottom = hh;
    AdjustWindowRectEx(&rc, style, FALSE, 0);
    h = CreateWindowExW(0, L"HALCON", L"HALCON/WIN32-3600", style,
                        (int)w->col, (int)w->row, rc.right - rc.left,
                        rc.bottom - rc.top, NULL, NULL, inst, NULL);
  }
  else
    h = CreateWindowExW(0, L"HALCON", L"HALCON/WIN32-3600",
                        WS_CHILD | WS_CLIPSIBLINGS | WS_DLGFRAME | WS_THICKFRAME,
                        (int)w->col, (int)w->row, (int)w->width, (int)w->height,
                        (HWND)father, NULL, inst, NULL);
  if (h == NULL)
  {
    HtsWinLog("surface CreateWindow failed err=%lu father=%p %dx%d\n",
              GetLastError(), father, (int)w->width, (int)w->height);
    return;
  }
  SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)w);
  w->hwnd = (void*)h;
  ShowWindow(h, SW_SHOW);
  HtsWinRepaint(w);
  HtsWinLog("surface created hwnd=%p father=%p %dx%d\n", (void*)h, father,
            (int)w->width, (int)w->height);
}

static void HtsWinDestroySurface(HtsWindow* w)
{
  HWND h = (HWND)w->hwnd;

  HtsWinLog("surface destroy hwnd=%p %dx%d\n", (void*)h, (int)w->width,
            (int)w->height);
  if (h != NULL && IsWindow(h))
    DestroyWindow(h);
  w->hwnd = NULL;
  w->parent_hwnd = NULL;
  free(w->dib);
  w->dib = NULL;
  w->dib_w = w->dib_h = 0;
}

/* Keep the child window in step with the geometry: set_window_extents changes
   w->width/w->height and the raster is reallocated for the new size, so a child
   window left at the old extent would clip the picture. */
static void HtsWinResize(HtsWindow* w)
{
  HWND h;

  if (w == NULL || w->hwnd == NULL)
    return;
  h = (HWND)w->hwnd;
  if (!IsWindow(h))
    return;
  HtsWinLog("resize hwnd=%p -> %dx%d at (%d,%d)\n", (void*)h, (int)w->width,
            (int)w->height, (int)w->col, (int)w->row);
  SetWindowPos(h, NULL, (int)w->col, (int)w->row, (int)w->width,
               (int)w->height, SWP_NOZORDER | SWP_NOACTIVATE);
  InvalidateRect(h, NULL, FALSE);
  UpdateWindow(h);
}

static void HtsWinRepaint(HtsWindow* w)
{
  HWND h;

  if (w == NULL)
    return;
  if (w->parent_hwnd != NULL)
  {
    HWND par = (HWND)w->parent_hwnd;
    HDC  dc;
    RECT rc;

    if (!IsWindow(par))
      return;
    dc = GetDC(par);
    if (dc == NULL)
      return;
    GetClientRect(par, &rc);
    HtsWinBlit(w, dc, rc.right - rc.left, rc.bottom - rc.top);
    ReleaseDC(par, dc);
    HtsWinLog("repaint-parent %p %dx%d\n", w->parent_hwnd, (int)w->width,
              (int)w->height);
    return;
  }
  if (w->hwnd == NULL)
    return;
  h = (HWND)w->hwnd;
  if (!IsWindow(h))
    return;
  /* Restore a hidden surface once; repeated content updates only need repaint. */
  if (!IsWindowVisible(h))
  {
    ShowWindow(h, SW_SHOWNOACTIVATE);
    SetWindowPos(h, HWND_TOP, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  }
  InvalidateRect(h, NULL, FALSE);
}

#else

static void HtsWinCreateSurface(HtsWindow* w, void* father) { (void)w; (void)father; }
static void HtsWinDestroySurface(HtsWindow* w) { (void)w; }
static void HtsWinRepaint(HtsWindow* w) { (void)w; }
static void HtsWinResize(HtsWindow* w) { (void)w; }

#endif

/* ---- content-update notification ---------------------------------------- *
 *
 * HDevelop opens its graphics window with Mode 'invisible' and a FatherWindow
 * that is not even a live HWND (measured: 0x110690 answers IsWindow() == 0), so
 * it does not expect this library to create a window at all.  It reads the
 * pixels back through get_window_pointer3 and repaints its own widget -- but
 * only when it is told to.  That is what the callback registered through
 * set_content_update_callback is for; dropping it left the graphics window
 * blank while every pixel was already correct.
 *
 * The hook is invoked once per change.  It queues a Qt event, so calling it
 * from inside an operator cannot re-enter this library. */
static void        HtsWinLog(char const* fmt, ...);
static void        HtsDispXldObject(Hproc_handle proc_handle, HtsWindow* w);
static void        HtsDispXldObjectAt(Hproc_handle proc_handle, HtsWindow* w,
                                      INT4_8 index);
static void        HtsWinResize(HtsWindow* w);
static void        HtsWinCreateSurface(HtsWindow* w, void* father);
static void        HtsWinDestroySurface(HtsWindow* w);

static void HtsWinNotify(HtsWindow* w)
{
  long long (*fn)(long long);
  long long   rc = -1;
  char const* dbg;

  if (w == NULL)
    return;
  /* paint first: dev_display usually runs before the front end registers its
     callback, so gating the repaint on update_fn would drop the very first
     picture */
  HtsWinRepaint(w);
  if (w->update_fn == NULL)
    return;
  fn = (long long (*)(long long))w->update_fn;
  rc = fn((long long)(intptr_t)w->update_ctx);
  dbg = getenv("HTS_WIN_DBG");
  if (dbg != NULL && dbg[0] != '\0')
  {
    FILE* f = fopen(dbg, "a");

    if (f != NULL)
    {
      fprintf(f, "notify fn=0x%p ctx=0x%p rc=%lld\n", w->update_fn,
              w->update_ctx, (long long)rc);
      fclose(f);
    }
  }
}

/* ---- get_window_pointer3 planes ----------------------------------------- *
 *
 * The operator answers three separate byte planes plus the extent, and HDevelop
 * reads the pixels straight out of them: this is how it paints the graphics
 * window, so without it the IDE shows an empty window even though the same
 * pixels are available through dump_window_image.  The planes are kept in the
 * window so the pointers stay valid after the call returns; they are refreshed
 * from the interleaved raster only when it changed. */

static bool HtsPlanesEnsure(HtsWindow* w)
{
  size_t n;

  if (w->width <= 0 || w->height <= 0)
    return false;
  n = (size_t)w->width * (size_t)w->height;
  if (w->plane[0] != NULL && w->plane_w == (int)w->width &&
      w->plane_h == (int)w->height)
    return true;
  free(w->plane[0]);
  free(w->plane[1]);
  free(w->plane[2]);
  w->plane[0] = (unsigned char*)malloc(n);
  w->plane[1] = (unsigned char*)malloc(n);
  w->plane[2] = (unsigned char*)malloc(n);
  if (w->plane[0] == NULL || w->plane[1] == NULL || w->plane[2] == NULL)
  {
    free(w->plane[0]);
    free(w->plane[1]);
    free(w->plane[2]);
    w->plane[0] = w->plane[1] = w->plane[2] = NULL;
    w->plane_w = w->plane_h = 0;
    return false;
  }
  w->plane_w = (int)w->width;
  w->plane_h = (int)w->height;
  w->plane_dirty = 1;
  return true;
}

/* Split the interleaved raster into R, G and B planes. */
static bool HtsPlanesSync(HtsWindow* w)
{
  size_t n;
  size_t i;

  if (!HtsRasterEnsure(w) || !HtsPlanesEnsure(w))
    return false;
  if (!w->plane_dirty)
    return true;
  n = (size_t)w->width * (size_t)w->height;
  for (i = 0; i < n; i++)
  {
    w->plane[0][i] = w->raster[i * 3u + 0];
    w->plane[1][i] = w->raster[i * 3u + 1];
    w->plane[2][i] = w->raster[i * 3u + 2];
  }
  w->plane_dirty = 0;
  return true;
}

/* Free everything the window owns.  handle.c calls this for
   HTS_HANDLE_WINDOW, which is also the only place the block itself is freed --
   close_window used to release the raster and leak the rest. */
static void HtsWindowDestroyPayload(void* data)
{
  HtsWindow* w = (HtsWindow*)data;

  if (w == NULL)
    return;
  HtsWinDestroySurface(w);
#if defined(_WIN32)
  DeleteCriticalSection(&w->event_lock);
#endif
  free(w->raster);
  free(w->plane[0]);
  free(w->plane[1]);
  free(w->plane[2]);
  free(w->line_style);
  free(w);
}

void HtsWindowDestroy(void* data)
{
  HtsWindow* w = (HtsWindow*)data;

  if (w != NULL)
    HtsWindowThreadDestroy(w, HtsWindowDestroyPayload);
}

/* get_window_pointer3(WindowHandle : : : ImageRed, ImageGreen, ImageBlue,
 *                     Width, Height) @1182
 *
 * The shipped operator is documented as usable for window type 'pixmap' only;
 * every mode this tree supports keeps its pixels in the raster, so the answer
 * is always the current surface. */
void HtsOpGetWindowPointer3(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);
  INT4_8     p[3];
  INT4_8     dim[2];

  if (w == NULL)
    return;
  if (!HtsPlanesSync(w))
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  /* Measured on the shipped runtime: get_window_pointer3 answers 5104 for a
     'buffer' window because there is no device surface to hand out, and the
     front end probes exactly that on its temporary buffer window to decide
     which render path it takes.  Answering success here made it take the
     direct pointer path and paint nothing. */
  /* A 'pixmap' window lives in memory only, and that is exactly what the front
     end opens for a variable preview: it sets that type right before
     open_window and then reads the pixels back here.  Every other buffered
     window has no surface to hand out, which is what the front end probes to
     pick its render path, so it keeps answering 5104. */
  if (w->mode == HTS_WIN_MODE_BUFFER && _stricmp(w->type, "pixmap") != 0)
  {
    HProcFail(proc_handle, H_ERR_DNA);
    return;
  }
  HtsWinLog("gwp3 w=%d h=%d r=%p g=%p b=%p raster=%p\n", (int)w->width,
            (int)w->height, w->plane[0], w->plane[1], w->plane[2], w->raster);
  p[0] = (INT4_8)(uintptr_t)w->plane[0];
  p[1] = (INT4_8)(uintptr_t)w->plane[1];
  p[2] = (INT4_8)(uintptr_t)w->plane[2];
  dim[0] = w->width;
  dim[1] = w->height;
  (void)HtsOutLongs(proc_handle, 0, &p[0], 1);
  (void)HtsOutLongs(proc_handle, 1, &p[1], 1);
  (void)HtsOutLongs(proc_handle, 2, &p[2], 1);
  (void)HtsOutLongs(proc_handle, 3, &dim[0], 1);
  (void)HtsOutLongs(proc_handle, 4, &dim[1], 1);
}

/* Display part as a forward cell transform.
 *
 * Measured with the shipped runtime (build/winprobe): a window pixel wr shows
 * the image coordinate x = part_r1 + wr * dy with dy = (part_r2-part_r1+1)/height,
 * and the pixel belongs to whichever image row floor(x) names. A region pixel
 * [v, v+1) therefore covers the window interval [(v-part_r1)/dy, (v+1-part_r1)/dy),
 * which is exactly one rectangle per run. That reproduces the shipped raster for
 * magnification (several window rows per region row) and minification alike. */
static bool HtsPartScale(HtsWindow const* w, bool rows, double* first,
                         double* scale)
{
  double lo = rows ? (double)w->part_r1 : (double)w->part_c1;
  double hi = rows ? (double)w->part_r2 : (double)w->part_c2;
  double extent = hi - lo + 1.0;
  double pixels = rows ? (double)w->height : (double)w->width;

  if (extent == 0.0)
    return false;
  *first = lo;
  /* image coordinates per window pixel: x = first + wr * scale */
  *scale = extent / pixels;
  return *scale != 0.0;
}

/* Window interval covered by the image cell [v0, v1). */
static void HtsPartCellSpan(double first, double scale, double v0, double v1,
                            INT4_8 limit, INT4_8* lo, INT4_8* hi)
{
  double a;
  double b;

  if (scale < 0.0)
  {
    double t = v0;
    v0 = v1;
    v1 = t;
  }
  a = (v0 - first) / scale;
  b = (v1 - first) / scale;
  *lo = (INT4_8)ceil(a - 1e-9);
  *hi = (INT4_8)ceil(b - 1e-9) - 1;
  if (*lo < 0)
    *lo = 0;
  if (*hi > limit - 1)
    *hi = limit - 1;
  if (*hi < *lo)
    *hi = *lo - 1;
}

/* Write one horizontal span. With a mask the span only marks coverage, which
   is what the margin outline needs before it can find the boundary. */
static void HtsRasterSpan(HtsWindow* w, unsigned char* mask, INT4_8 row,
                          INT4_8 c1, INT4_8 c2, unsigned char const rgb[3],
                          unsigned int alpha)
{
  INT4_8 c;

  if (row < 0 || row >= w->height)
    return;
  if (c1 < 0)
    c1 = 0;
  if (c2 >= w->width)
    c2 = w->width - 1;
  for (c = c1; c <= c2; c++)
  {
    if (mask != NULL)
      mask[(size_t)row * (size_t)w->width + (size_t)c] = 1;
    else
      HtsRasterSet(w, row, c, rgb, alpha);
  }
}

/* Fill the window rectangle that one image cell maps to. */
static void HtsPaintCell(HtsWindow* w, unsigned char* mask, double first_r,
                         double scale_r, double first_c, double scale_c,
                         double r0, double r1, double c0, double c1,
                         unsigned char const rgb[3], unsigned int alpha)
{
  INT4_8 row0, row1, col0, col1, row;

  HtsPartCellSpan(first_r, scale_r, r0, r1, w->height, &row0, &row1);
  HtsPartCellSpan(first_c, scale_c, c0, c1, w->width, &col0, &col1);
  for (row = row0; row <= row1; row++)
    HtsRasterSpan(w, mask, row, col0, col1, rgb, alpha);
}

/* Paint a run-length region, honouring set_part and the draw mode.
 *
 * set_draw('fill') fills the region. set_draw('margin') draws the outline, and
 * for the default line width of 1 the shipped raster is exactly the set of
 * region pixels that have a 4-neighbour outside the region (measured pixel by
 * pixel with dump_window_image, see build/winprobe/lw1.hdev).
 *
 * A thicker pen (set_line_width > 1) is a swept round-tipped line rasteriser in
 * the shipped runtime and is NOT reproduced here: line_width > 1 in margin mode
 * still draws the 1 pixel shell. Recorded as a residual unknown rather than
 * guessed at. */
static void HtsWindowPaintRegion(HtsWindow* w, Hrlregion const* region,
                                 unsigned char const rgb[3],
                                 unsigned int alpha)
{
  double  first_r, scale_r, first_c, scale_c;
  INT4_8  i;
  bool    margin;

  if (w == NULL || region == NULL)
    return;
  if (!HtsRasterEnsure(w))
    return;
  if (!HtsPartScale(w, true, &first_r, &scale_r) ||
      !HtsPartScale(w, false, &first_c, &scale_c))
    return;

  margin = w->draw[0] == 'm';
  if (!margin)
  {
    for (i = 0; i < (INT4_8)region->num; i++)
      HtsPaintCell(w, NULL, first_r, scale_r, first_c, scale_c,
                   (double)region->rl[i].l, (double)region->rl[i].l + 1.0,
                   (double)region->rl[i].cb, (double)region->rl[i].ce + 1.0, rgb,
                   alpha);
    return;
  }

  {
    size_t         cells = (size_t)w->width * (size_t)w->height;
    unsigned char* mask = (unsigned char*)calloc(cells, 1u);
    INT4_8         row, col;

    if (mask == NULL)
      return;
    for (i = 0; i < (INT4_8)region->num; i++)
      HtsPaintCell(w, mask, first_r, scale_r, first_c, scale_c,
                   (double)region->rl[i].l, (double)region->rl[i].l + 1.0,
                   (double)region->rl[i].cb, (double)region->rl[i].ce + 1.0, rgb,
                   alpha);

    for (row = 0; row < w->height; row++)
      for (col = 0; col < w->width; col++)
      {
        size_t idx = (size_t)row * (size_t)w->width + (size_t)col;

        if (mask[idx] == 0)
          continue;
        if (row == 0 || col == 0 || row == w->height - 1 || col == w->width - 1 ||
            mask[idx - (size_t)w->width] == 0 ||
            mask[idx + (size_t)w->width] == 0 || mask[idx - 1] == 0 ||
            mask[idx + 1] == 0)
          HtsRasterSet(w, row, col, rgb, alpha);
      }
    free(mask);
  }
}

/* Pen colour from set_color.  The stored value may hold several names
   separated by '|'; the first one wins for a single object. */
static void HtsCurrentColor(HtsWindow* w, unsigned char rgb[3],
                            unsigned int* alpha)
{
  char   first[64];
  size_t n = 0;

  rgb[0] = 255; rgb[1] = 0; rgb[2] = 0;
  *alpha = 255u;
  if (w->color[0] == 0)
    return;
  while (w->color[n] != 0 && w->color[n] != '|' && n + 1 < sizeof first)
  {
    first[n] = w->color[n];
    n++;
  }
  first[n] = 0;
  (void)HtsParseColorAlpha(first, rgb, alpha);
}

/* ---- window construction ------------------------------------------------ */

/* Resolve one dimension.  Measured rule: only the buffered ('smart_buffer')
   mode borrows the other dimension; every other mode turns -1 into 512. */
static INT4_8 HtsResolveSize(INT4_8 value, INT4_8 other, bool buffer, bool is_width)
{
  if (value != -1)
    return value;
  if (!buffer)
    return HTS_WIN_SIZE_DEFAULT;
  if (other != -1)
    return other;
  return HTS_WIN_SIZE_DEFAULT;
  (void)is_width;
}

static void HtsWindowDestroyPayload(void* data);

HtsWindow* HtsWindowOf(Hproc_handle proc_handle, int par)
{
  return (HtsWindow*)HtsHandleData(HtsSlotHandle(HtsInCtrl(proc_handle, par)),
                                   HTS_HANDLE_WINDOW);
}

/* Every window operator needs a live handle.  Reports 5100 (the shipped
   "Wrong (logical) window number") when the handle is missing or foreign. */
static HtsWindow* HtsRequireWindow(Hproc_handle proc_handle, int par)
{
  HtsWindow* w = HtsWindowOf(proc_handle, par);

  if (w == NULL)
  {
    /* A present handle that no longer resolves means it was released; the
       shipped runtime answers 2454 there (measured: close_window then
       get_window_param reports "LITE handle was already cleared"), while a
       missing handle is 5100.  HDevelop walks that distinction during its
       window clean-up. */
    if (HtsSlotHandle(HtsInCtrl(proc_handle, par)) != NULL)
    {
      char const* p = getenv("HTS_WIN_DBG");

      if (p != NULL && p[0] != '\0')
      {
        FILE* f = fopen(p, "a");

        if (f != NULL)
        {
          fprintf(f, "require-window CLEARED par=%d handle=%p\n", par,
                  HtsSlotHandle(HtsInCtrl(proc_handle, par)));
          fclose(f);
        }
      }
      /* A handle that was closed earlier takes the operator down quietly.
         Reporting 2454 here made HDevelop throw an uncaught
         HenException("LITE handle was already cleared") while it walked the
         windows of a program it was opening, and terminate() turned that into
         signal 22.  Measured with the shipped runtime: after close_window the
         window operators still answer H_MSG_OK and leave their outputs
         unassigned. */
      return NULL;
    }
  }
  if (w == NULL)
  {
    char const* p = getenv("HTS_WIN_DBG");

    if (p != NULL && p[0] != '\0')
    {
      FILE* f = fopen(p, "a");

      if (f != NULL)
      {
        HProcParam* s = HtsInCtrl(proc_handle, par);
        void*       h = HtsSlotHandle(s);

        fprintf(f, "require-window par=%d num=%d type=%d handle=%p\n", par,
                s != NULL ? (int)s->num : -1, s != NULL ? s->type : -1, h);
        fflush(f);
        fclose(f);
      }
    }
    HProcFail(proc_handle, HTS_ERR_WIN_NUMBER);
  }
  return w;
}

/* ---- open_window / close_window / clear_window -------------------------- */

static void* HtsWindowFatherSurface(Hproc_handle proc_handle)
{
  HProcParam* slot = HtsInCtrl(proc_handle, 4);
  INT4_8      father = 0;

  if (slot != NULL && (slot->type == HPROC_PARAM_TYPE_HANDLE ||
                       slot->type == HPROC_PARAM_TYPE_MIXED))
  {
    HtsWindow* parent = HtsWindowOf(proc_handle, 4);

    if (parent != NULL)
      return parent->hwnd != NULL ? parent->hwnd : parent->parent_hwnd;
  }
  (void)HtsSlotOne(slot, &father);
  return (void*)(intptr_t)father;
}

/* open_window(Row, Column, Width, Height, FatherWindow, Mode, Machine : : :
 *            WindowHandle)
 *
 * Mode is clamped to one of four names; the shipped body compares them in the
 * order visible, invisible, transparent, buffer and reports 1406 for a
 * non-scalar Mode and 1306 for an unknown value. */
void HtsOpOpenWindow(Hproc_handle proc_handle)
{
  HProcParam* mode_slot = HtsInCtrl(proc_handle, 5);
  INT4_8      row = 0, col = 0, width = -1, height = -1;
  char        mode_text[64];
  HtsWinMode  mode;
  HtsWindow*  w;
  void*       handle;
  void*       value;
  bool        buffer;

  if (!HtsSlotOne(HtsInCtrl(proc_handle, 0), &row) ||
      !HtsSlotOne(HtsInCtrl(proc_handle, 1), &col) ||
      !HtsSlotOne(HtsInCtrl(proc_handle, 2), &width) ||
      !HtsSlotOne(HtsInCtrl(proc_handle, 3), &height))
  {
    HProcFail(proc_handle, HTS_ERR_WRONG_VAL_4);
    return;
  }
  if (HtsSlotCount(mode_slot) != 1)
  {
    HProcFail(proc_handle, HTS_ERR_WRONG_NUM_6);
    return;
  }
  HtsSlotText(mode_slot, 0, mode_text, sizeof mode_text);
  {
    char const* dbg = getenv("HTS_WIN_DBG");

    if (dbg != NULL && dbg[0] != '\0')
    {
      FILE* f = fopen(dbg, "a");

      if (f != NULL)
      {
        INT4_8 father = 0;

        (void)HtsSlotOne(HtsInCtrl(proc_handle, 4), &father);
        fprintf(f, "open-window mode=[%s] row=%lld col=%lld w=%lld h=%lld "
                   "father=0x%llX isWindow=%d\n", mode_text, (long long)row,
                (long long)col, (long long)width, (long long)height,
                (unsigned long long)father,
                (int)IsWindow((HWND)(intptr_t)father));
        fclose(f);
      }
    }
  }
  if (strcmp(mode_text, "visible") == 0)
    mode = HTS_WIN_MODE_VISIBLE;
  else if (strcmp(mode_text, "invisible") == 0)
    mode = HTS_WIN_MODE_INVISIBLE;
  else if (strcmp(mode_text, "transparent") == 0)
    mode = HTS_WIN_MODE_TRANSPARENT;
  else if (strcmp(mode_text, "buffer") == 0)
    mode = HTS_WIN_MODE_BUFFER;
  else
  {
    HProcFail(proc_handle, HTS_ERR_WRONG_VAL_6);
    return;
  }

  /* row/column must be non-negative, sizes are within [-1, 32768] and non-zero */
  if (row < 0 || col < 0)
  {
    HProcFail(proc_handle, HTS_ERR_WIN_COORD);
    return;
  }
  if (width < -1 || width > HTS_WIN_SIZE_MAX || width == 0)
  {
    HProcFail(proc_handle, HTS_ERR_WRONG_VAL_3);
    return;
  }
  if (height < -1 || height > HTS_WIN_SIZE_MAX || height == 0)
  {
    HProcFail(proc_handle, HTS_ERR_WRONG_VAL_4);
    return;
  }

  buffer = (mode == HTS_WIN_MODE_BUFFER);
  width  = HtsResolveSize(width, height, buffer, true);
  height = HtsResolveSize(height, width, buffer, false);
  /* width may have been resolved from height and vice versa; both are final
     now because the borrow only happens in one direction per call */

  w = (HtsWindow*)calloc(1, sizeof(HtsWindow));
  if (w == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_WIN_OPEN);
    return;
  }
#if defined(_WIN32)
  InitializeCriticalSection(&w->event_lock);
  InitializeConditionVariable(&w->event_cv);
#endif
  w->row = row;
  w->col = col;
  w->width = width;
  w->height = height;
  /* Measured with the shipped runtime (bin/hrun.exe): a freshly opened window
     answers get_part (0,0,511,511) for 'visible' and 'buffer' alike, whatever
     size was requested, and set_window_extents leaves the part untouched.  The
     front end always narrows it with set_part before it draws, so the default
     never reaches a picture. */
  w->part_r1 = 0;
  w->part_c1 = 0;
  w->part_r2 = HTS_WIN_PART_DEFAULT - 1;
  w->part_c2 = HTS_WIN_PART_DEFAULT - 1;
  w->mode = mode;
  /* A 'pixmap' window is memory only, and the front end opens one for every
     variable preview: it sets that type just before open_window, then reads
     the pixels back with get_window_pointer3.  Hard coding 'WIN32-Window' here
     made that read fail and left the preview icon a question mark. */
  snprintf(w->type, sizeof w->type, "%s",
           g_window_type_name[0] != 0 ? g_window_type_name
                                      : HTS_WIN_TYPE_NAME);
  snprintf(w->color, sizeof w->color, "#ff0000");
  w->line_width = 1.0;
  w->line_width_is_int = 1;
  w->line_approx = 0;
  w->colored = 0;
  snprintf(w->draw, sizeof w->draw, "fill");
  snprintf(w->shape, sizeof w->shape, "original");
  snprintf(w->paint, sizeof w->paint, "default");
  snprintf(w->lut, sizeof w->lut, "default");
  /* measured: a fresh window answers 'stroke', not the 'smooth' this used to
     default to */
  snprintf(w->contour_style, sizeof w->contour_style, "stroke");
  snprintf(w->font, sizeof w->font, "%s", HTS_WIN_FONT_DEFAULT);
  /* measured: a fresh window answers get_tposition (1,1) */
  w->tpos_row = 1;
  w->tpos_col = 1;
  HtsWinParamsInit(w->params, mode);
  HtsRasterFill(w, 0, 0, 0);

  handle = HtsHandleNew(HTS_HANDLE_WINDOW, "window", "window", w);
  if (handle == NULL)
  {
    free(w);
    HProcFail(proc_handle, HTS_ERR_WIN_OPEN);
    return;
  }
#if defined(_WIN32)
  w->owner_thread = (unsigned long)GetCurrentThreadId();
#endif
  HtsWinCreateSurface(w, HtsWindowFatherSurface(proc_handle));
  HtsWindowThreadWindowOpened(w);
  value = handle;
  HtsOutOwnedHandles(proc_handle, 0, &value, 1);
}

void HtsOpCloseWindow(Hproc_handle proc_handle)
{
  HtsHandle* h = (HtsHandle*)HtsSlotHandle(HtsInCtrl(proc_handle, 0));
  HtsWindow* w;

  if (h == NULL || (w = (HtsWindow*)HtsHandleData(h, HTS_HANDLE_WINDOW)) == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_WIN_NUMBER);
    return;
  }
  HtsWinLog("close_window hwnd=%p %dx%d\n", w->hwnd, (int)w->width,
            (int)w->height);
  /* The surface belongs to the handle: closing the window frees it.  Keeping it
     around did not bring the picture back (the front end destroys the widget
     that hosts it anyway) and leaked one pixel buffer per window, so the plain
     teardown stays. */
  HtsHandleForceDestroy(h);
}

void HtsOpClearWindow(Hproc_handle proc_handle)
{
  HtsWindow*    w = HtsRequireWindow(proc_handle, 0);
  HtsWinParam*  bg;
  unsigned char rgb[3];

  if (w == NULL)
    return;
  bg = HtsWinParamFind(w, "background_color");
  if (bg == NULL || !HtsParseColor(bg->s, rgb))
  {
    rgb[0] = 0; rgb[1] = 0; rgb[2] = 0;
  }
  HtsRasterFill(w, rgb[0], rgb[1], rgb[2]);
  w->tpos_row = 0;
  w->tpos_col = 0;
  HtsWinNotify(w);
}

/* ---- geometry ----------------------------------------------------------- */

void HtsOpGetWindowExtents(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);
  INT4_8     v[4];

  if (w == NULL)
    return;
  v[0] = w->row;
  v[1] = w->col;
  v[2] = w->width;
  v[3] = w->height;
  HtsOutLongs(proc_handle, 0, &v[0], 1);
  HtsOutLongs(proc_handle, 1, &v[1], 1);
  HtsOutLongs(proc_handle, 2, &v[2], 1);
  HtsOutLongs(proc_handle, 3, &v[3], 1);
}

void HtsOpSetWindowExtents(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);
  INT4_8     row, col, width, height;

  if (w == NULL)
    return;
  if (!HtsSlotOne(HtsInCtrl(proc_handle, 1), &row) ||
      !HtsSlotOne(HtsInCtrl(proc_handle, 2), &col) ||
      !HtsSlotOne(HtsInCtrl(proc_handle, 3), &width) ||
      !HtsSlotOne(HtsInCtrl(proc_handle, 4), &height))
  {
    HProcFail(proc_handle, HTS_ERR_WIN_COORD);
    return;
  }
  if (width <= 0 || height <= 0)
  {
    HProcFail(proc_handle, HTS_ERR_WIN_SIZE);
    return;
  }
  w->row = row;
  w->col = col;
  w->width = width;
  w->height = height;
  /* the part is independent of the geometry; the child window is not */
  HtsWinResize(w);
}

void HtsOpSetPart(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);
  INT4_8     r1, c1, r2, c2;

  if (w == NULL)
    return;
  if (!HtsSlotOne(HtsInCtrl(proc_handle, 1), &r1))
  {
    HProcFail(proc_handle, 1402);
    return;
  }
  if (!HtsSlotOne(HtsInCtrl(proc_handle, 2), &c1))
  {
    HProcFail(proc_handle, 1403);
    return;
  }
  if (!HtsSlotOne(HtsInCtrl(proc_handle, 3), &r2))
  {
    HProcFail(proc_handle, 1404);
    return;
  }
  if (!HtsSlotOne(HtsInCtrl(proc_handle, 4), &c2))
  {
    HProcFail(proc_handle, 1405);
    return;
  }
  /* Measured: the shipped set_part rejects a degenerate part with 5174 for the
     row extent and 5175 for the column extent, rows first. A negative first row
     or column is legal. */
  if (r2 - r1 + 1 <= 0)
  {
    HProcFail(proc_handle, HTS_ERR_PART_HEIGHT);
    return;
  }
  if (c2 - c1 + 1 <= 0)
  {
    HProcFail(proc_handle, HTS_ERR_PART_WIDTH);
    return;
  }
  w->part_r1 = r1;
  w->part_c1 = c1;
  w->part_r2 = r2;
  w->part_c2 = c2;
}

void HtsOpGetPart(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);

  if (w == NULL)
    return;
  HtsOutLongs(proc_handle, 0, &w->part_r1, 1);
  HtsOutLongs(proc_handle, 1, &w->part_c1, 1);
  HtsOutLongs(proc_handle, 2, &w->part_r2, 1);
  HtsOutLongs(proc_handle, 3, &w->part_c2, 1);
}

/* ---- image <-> window coordinates --------------------------------------- */

/* Measured with the shipped runtime (bin/hrun.exe, buffer window 400x300 with
   part 0..399 / 0..299): the mapping is the pixel centre form

     window = (image - part1 + 0.5) * (extent_pixels / part_length) - 0.5

   so image (0,0) answers window (-0.125, 0.166667) and image (399,299) answers
   (299.125, 398.833).  The half pixel terms are what HDevelop's rubber band
   arithmetic expects; a plain (image - part1) * scale is off by up to one
   window pixel and makes drawn shapes drift from the cursor. */
static bool HtsWinAxis(HtsWindow const* w, bool rows, double* part1,
                       double* length, double* pixels)
{
  double a = rows ? (double)w->part_r1 : (double)w->part_c1;
  double b = rows ? (double)w->part_r2 : (double)w->part_c2;
  double px = rows ? (double)w->height : (double)w->width;

  if (px <= 0.0)
    return false;
  *part1  = a;
  *length = b - a + 1.0;
  *pixels = px;
  return true;
}

void HtsOpConvertCoordinatesImageToWindow(Hproc_handle proc_handle)
{
  HtsWindow*        w = HtsRequireWindow(proc_handle, 0);
  HProcParam const* in[2];
  double            r1, len_r, px_r;
  double            c1, len_c, px_c;
  double            out[2];
  int               k;

  if (w == NULL)
    return;
  for (k = 0; k < 2; k++)
  {
    in[k] = HtsInCtrl(proc_handle, 1 + k);
    if (in[k] == NULL || in[k]->num != 1)
    {
      HProcFail(proc_handle, HTS_ERR_WIN_COORD);
      return;
    }
  }
  if (!HtsWinAxis(w, true, &r1, &len_r, &px_r) ||
      !HtsWinAxis(w, false, &c1, &len_c, &px_c))
  {
    HProcFail(proc_handle, HTS_ERR_WIN_COORD);
    return;
  }
  out[0] = (HtsElemDouble(in[0], 0) - r1 + 0.5) * (px_r / len_r) - 0.5;
  out[1] = (HtsElemDouble(in[1], 0) - c1 + 0.5) * (px_c / len_c) - 0.5;
  HtsOutDoubles(proc_handle, 0, &out[0], 1);
  HtsOutDoubles(proc_handle, 1, &out[1], 1);
}

void HtsOpConvertCoordinatesWindowToImage(Hproc_handle proc_handle)
{
  HtsWindow*        w = HtsRequireWindow(proc_handle, 0);
  HProcParam const* in[2];
  double            r1, len_r, px_r;
  double            c1, len_c, px_c;
  double            out[2];
  int               k;

  if (w == NULL)
    return;
  for (k = 0; k < 2; k++)
  {
    in[k] = HtsInCtrl(proc_handle, 1 + k);
    if (in[k] == NULL || in[k]->num != 1)
    {
      HProcFail(proc_handle, HTS_ERR_WIN_COORD);
      return;
    }
  }
  if (!HtsWinAxis(w, true, &r1, &len_r, &px_r) ||
      !HtsWinAxis(w, false, &c1, &len_c, &px_c))
  {
    HProcFail(proc_handle, HTS_ERR_WIN_COORD);
    return;
  }
  out[0] = (HtsElemDouble(in[0], 0) + 0.5) * (len_r / px_r) - 0.5 + r1;
  out[1] = (HtsElemDouble(in[1], 0) + 0.5) * (len_c / px_c) - 0.5 + c1;
  HtsOutDoubles(proc_handle, 0, &out[0], 1);
  HtsOutDoubles(proc_handle, 1, &out[1], 1);
}

/* ---- mouse events ------------------------------------------------------- */

/* Measured with bin/hrun.exe on a 'buffer' window:
     send_mouse_down_event (WH, 74, 266, 1, M)   -> M = "false"
     get_mposition         (WH, R, C, B)         -> R = 74, C = 266, B = 1
   so the pair stores the window coordinates verbatim and the string reports
   only whether a device surface repainted, not whether the event was taken.
   get_mbutton does block until the next press, so the events also go into an
   ordered queue that the interactive operators drain. */
static void HtsWinPushEvent(HtsWindow* w, INT4_8 type, INT4_8 row, INT4_8 col,
                            INT4_8 button)
{
#if defined(_WIN32)
  EnterCriticalSection(&w->event_lock);
#endif
  int next = (w->ev_head + 1) % HTS_WIN_EVENT_MAX;

  if (next == w->ev_tail)
    w->ev_tail = (w->ev_tail + 1) % HTS_WIN_EVENT_MAX; /* drop the oldest */
  w->events[w->ev_head].type   = type;
  w->events[w->ev_head].row    = row;
  w->events[w->ev_head].col    = col;
  w->events[w->ev_head].button = button;
  w->ev_head = next;
  w->mouse_row    = row;
  w->mouse_col    = col;
  w->mouse_button = button;
#if defined(_WIN32)
  WakeAllConditionVariable(&w->event_cv);
  LeaveCriticalSection(&w->event_lock);
#endif
}

/* Take the oldest queued event.  Returns false when the queue is empty. */
static bool HtsWinPopEvent(HtsWindow* w, HtsWinEvent* out)
{
  if (w->ev_head == w->ev_tail)
    return false;
  *out = w->events[w->ev_tail];
  w->ev_tail = (w->ev_tail + 1) % HTS_WIN_EVENT_MAX;
  return true;
}

/* Pop the first event of one of the given types, waiting up to
   HTS_WIN_EVENT_WAIT_MS for it to arrive.  The front end injects the events
   from its own event loop, so a plain "is anything there" check would always
   lose the race. */
static bool HtsWinPopEventOf(HtsWindow* w, bool want_down, bool want_up,
                             bool want_drag, HtsWinEvent* out)
{
  int waited = 0;
  int limit  = HTS_WIN_EVENT_WAIT_MS;
  {
    char const* e = getenv("HTS_WIN_EVENT_WAIT_MS");

    if (e != NULL && e[0] != 0)
      limit = atoi(e);
  }

#if defined(_WIN32)
  EnterCriticalSection(&w->event_lock);
#endif
  for (;;)
  {
    HtsWinEvent ev;

    while (HtsWinPopEvent(w, &ev))
    {
      if ((want_down && ev.type == 0) || (want_up && ev.type == 1) ||
          (want_drag && ev.type == 2) || (want_down && ev.type == 3))
      {
        *out = ev;
#if defined(_WIN32)
        LeaveCriticalSection(&w->event_lock);
#endif
        return true;
      }
    }
    if (waited >= limit)
    {
#if defined(_WIN32)
      LeaveCriticalSection(&w->event_lock);
#endif
      return false;
    }
#if defined(_WIN32)
    SleepConditionVariableCS(&w->event_cv, &w->event_lock, 5);
#else
    Sleep(5);
#endif
    waited += 5;
  }
}

static bool HtsWinReadMouseSlot(Hproc_handle proc_handle, int par, INT4_8* out)
{
  return HtsSlotOne(HtsInCtrl(proc_handle, par), out);
}

static void HtsWinSendEvent(Hproc_handle proc_handle, INT4_8 type)
{
  HtsWindow*  w = HtsRequireWindow(proc_handle, 0);
  INT4_8      row, col, button;
  char const* answer = "false";

  if (w == NULL)
    return;
  if (!HtsWinReadMouseSlot(proc_handle, 1, &row) ||
      !HtsWinReadMouseSlot(proc_handle, 2, &col) ||
      !HtsWinReadMouseSlot(proc_handle, 3, &button))
  {
    HProcFail(proc_handle, HTS_ERR_WIN_COORD);
    return;
  }
  HtsWinPushEvent(w, type, row, col, button);
  w->mouse_button = type == 1 ? 0 : button;
  HtsOutStrings(proc_handle, 0, &answer, 1);
}

void HtsOpSendMouseDownEvent(Hproc_handle proc_handle)
{
  HtsWinSendEvent(proc_handle, 0);
}

void HtsOpSendMouseUpEvent(Hproc_handle proc_handle)
{
  HtsWinSendEvent(proc_handle, 1);
}

void HtsOpSendMouseDragEvent(Hproc_handle proc_handle)
{
  HtsWinSendEvent(proc_handle, 2);
}

void HtsOpSendMouseDoubleClickEvent(Hproc_handle proc_handle)
{
  HtsWinSendEvent(proc_handle, 3);
}

/* get_tposition(WindowHandle : : : Row, Column) -- the text cursor that
   set_tposition stored; measured: set_tposition (WH, 5, 7) then get_tposition
   answers 5, 7. */
void HtsOpGetTposition(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);

  if (w == NULL)
    return;
  HtsOutLongs(proc_handle, 0, &w->tpos_row, 1);
  HtsOutLongs(proc_handle, 1, &w->tpos_col, 1);
}

/* get_mposition(WindowHandle : : : Row, Column, Button) -- the last pointer
   position, answered without waiting (measured: a 'buffer' window answers
   0, 0, 0 when nothing was injected yet). */
void HtsOpGetMposition(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);

  if (w == NULL)
    return;
  HtsOutLongs(proc_handle, 0, &w->mouse_row, 1);
  HtsOutLongs(proc_handle, 1, &w->mouse_col, 1);
  HtsOutLongs(proc_handle, 2, &w->mouse_button, 1);
}

/* get_mbutton(WindowHandle : : : Row, Column, Button) -- wait for the next
   press and answer its window position. */
void HtsOpGetMbutton(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);
  HtsWinEvent ev;

  if (w == NULL)
    return;
  if (!HtsWinPopEventOf(w, true, false, false, &ev))
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  HtsOutLongs(proc_handle, 0, &ev.row, 1);
  HtsOutLongs(proc_handle, 1, &ev.col, 1);
  HtsOutLongs(proc_handle, 2, &ev.button, 1);
}

/* ---- interactive drawing ------------------------------------------------ */

/* Window coordinates to image coordinates, i.e. the inverse of the mapping the
   convert_coordinates pair exposes. */
static void HtsWinToImage(HtsWindow const* w, double wr, double wc,
                          double* ir, double* ic)
{
  double r1, len_r, px_r;
  double c1, len_c, px_c;

  if (!HtsWinAxis(w, true, &r1, &len_r, &px_r) ||
      !HtsWinAxis(w, false, &c1, &len_c, &px_c))
  {
    *ir = wr;
    *ic = wc;
    return;
  }
  *ir = (wr + 0.5) * (len_r / px_r) - 0.5 + r1;
  *ic = (wc + 0.5) * (len_c / px_c) - 0.5 + c1;
}

/* Both draw_* operators below follow the same contract: wait for a press, then
   follow the drag until the button comes up, and answer image coordinates.  A
   window that never receives events answers H_MSG_FAIL once the wait expires,
   which is the same failure the shipped runtime reports for a window that
   cannot take input. */
static bool HtsWinWaitPress(HtsWindow* w, INT4_8* row, INT4_8* col)
{
  HtsWinEvent ev;

  if (!HtsWinPopEventOf(w, true, false, false, &ev))
    return false;
  *row = ev.row;
  *col = ev.col;
  return true;
}

static bool HtsWinWaitRelease(HtsWindow* w, INT4_8* row, INT4_8* col)
{
  HtsWinEvent ev;

  for (;;)
  {
    if (!HtsWinPopEventOf(w, false, true, true, &ev))
      return false;
    *row = ev.row;
    *col = ev.col;
    if (ev.type == 1)
      return true;
  }
}

/* draw_point(WindowHandle : : : Row, Column) */
void HtsOpDrawPoint(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);
  INT4_8     row, col;
  double     ir, ic;

  if (w == NULL)
    return;
  if (!HtsWinWaitPress(w, &row, &col))
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  HtsWinToImage(w, (double)row, (double)col, &ir, &ic);
  HtsOutDoubles(proc_handle, 0, &ir, 1);
  HtsOutDoubles(proc_handle, 1, &ic, 1);
}

/* draw_line(WindowHandle : : : Row1, Column1, Row2, Column2) */
void HtsOpDrawLine(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);
  INT4_8     r0, c0, r1, c1;
  double     ir[2], ic[2];

  if (w == NULL)
    return;
  if (!HtsWinWaitPress(w, &r0, &c0) || !HtsWinWaitRelease(w, &r1, &c1))
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  HtsWinToImage(w, (double)r0, (double)c0, &ir[0], &ic[0]);
  HtsWinToImage(w, (double)r1, (double)c1, &ir[1], &ic[1]);
  HtsOutDoubles(proc_handle, 0, &ir[0], 1);
  HtsOutDoubles(proc_handle, 1, &ic[0], 1);
  HtsOutDoubles(proc_handle, 2, &ir[1], 1);
  HtsOutDoubles(proc_handle, 3, &ic[1], 1);
}

/* draw_rectangle1(WindowHandle : : : Row1, Column1, Row2, Column2)
   The two corners are sorted, so Row1 <= Row2 and Column1 <= Column2. */
void HtsOpDrawRectangle1(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);
  INT4_8     r0, c0, r1, c1;
  double     ir[2], ic[2];

  if (w == NULL)
    return;
  if (!HtsWinWaitPress(w, &r0, &c0) || !HtsWinWaitRelease(w, &r1, &c1))
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  HtsWinToImage(w, (double)r0, (double)c0, &ir[0], &ic[0]);
  HtsWinToImage(w, (double)r1, (double)c1, &ir[1], &ic[1]);
  {
    double rmin = ir[0] < ir[1] ? ir[0] : ir[1];
    double cmin = ic[0] < ic[1] ? ic[0] : ic[1];
    double rmax = ir[0] < ir[1] ? ir[1] : ir[0];
    double cmax = ic[0] < ic[1] ? ic[1] : ic[0];

    HtsOutDoubles(proc_handle, 0, &rmin, 1);
    HtsOutDoubles(proc_handle, 1, &cmin, 1);
    HtsOutDoubles(proc_handle, 2, &rmax, 1);
    HtsOutDoubles(proc_handle, 3, &cmax, 1);
  }
}

/* ---- appearance setters ------------------------------------------------- */

/* Every setter shares one shape: read the window, copy the value text. */
static void HtsSetText(Hproc_handle proc_handle, char* dest, size_t size)
{
  char buf[512];

  HtsSlotText(HtsInCtrl(proc_handle, 1), 0, buf, sizeof buf);
  snprintf(dest, size, "%s", buf);
}

/* Every element of the colour tuple has to name a colour; the shipped runtime
   validates all of them even though a single object only uses the first
   (measured: set_color on ['red','nosuch'] reports 5105). */
static bool HtsColorSlotValid(Hproc_handle proc_handle)
{
  HProcParam*   p = HtsInCtrl(proc_handle, 1);
  INT4_8        i;
  unsigned char rgb[3];

  if (p == NULL || p->type != HPROC_PARAM_TYPE_STRING || p->elem.s == NULL)
    return false;
  for (i = 0; i < p->num; i++)
    if (!HtsParseColor(p->elem.s[i], rgb))
      return false;
  return true;
}

void HtsOpSetColor(Hproc_handle proc_handle)
{
  HtsWindow*  w = HtsRequireWindow(proc_handle, 0);
  HProcParam* p = HtsInCtrl(proc_handle, 1);

  {
    char const* lp = getenv("HTS_SETCOLOR_LOG");

    if (lp != NULL && lp[0] != '\0')
    {
      FILE* f = fopen(lp, "a");

      if (f != NULL)
      {
        fprintf(f, "set_color num=%lld type=%d\n",
                p != NULL ? (long long)p->num : -1LL,
                p != NULL ? (int)p->type : -1);
        fclose(f);
      }
    }
  }

  if (w == NULL)
    return;
  if (p == NULL || p->num < 1)
  {
    /* HDevelop hands set_color the empty tuple while it prepares its graphics
       window. The shipped runtime treats that as "nothing to set" and keeps the
       current colour; answering 1402 here made HDevelop close the window it had
       just opened and report "creating the image window failed". */
    return;
  }
  if (!HtsColorSlotValid(proc_handle))
  {
    char txt[128];

    HtsSlotText(p, 0, txt, sizeof txt);
    HtsLogWinParam("set_color", txt);
    HProcFail(proc_handle, HTS_ERR_COLOR); /* 5105 */
    return;
  }
  HtsSetText(proc_handle, w->color, sizeof w->color);
}

void HtsOpSetColored(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);
  INT4_8     v;

  if (w == NULL)
    return;
  if (HtsSlotOne(HtsInCtrl(proc_handle, 1), &v))
    w->colored = v;
}

void HtsOpSetDraw(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);
  char       buf[16];

  if (w == NULL)
    return;
  HtsSlotText(HtsInCtrl(proc_handle, 1), 0, buf, sizeof buf);
  if (strcmp(buf, "fill") != 0 && strcmp(buf, "margin") != 0)
  {
    HProcFail(proc_handle, HTS_ERR_DRAW_MODE); /* 5107 */
    return;
  }
  snprintf(w->draw, sizeof w->draw, "%s", buf);
}

void HtsOpSetLineWidth(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);
  HProcParam* p = HtsInCtrl(proc_handle, 1);

  if (w == NULL)
    return;
  /* measured: zero and negative widths report 1302, real widths are accepted */
  if (p == NULL || p->num != 1 || HtsElemDouble(p, 0) <= 0.0)
  {
    HProcFail(proc_handle, HTS_ERR_CTRL_VALUE); /* 1302 */
    return;
  }
  w->line_width = HtsElemDouble(p, 0);
  w->line_width_is_int = (p->type != HPROC_PARAM_TYPE_DOUBLE);
}

void HtsOpSetLineApprox(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);
  INT4_8     v;

  if (w == NULL)
    return;
  if (w->mode == HTS_WIN_MODE_BUFFER)
  {
    HProcFail(proc_handle, H_ERR_DNA);
    return;
  }
  if (HtsSlotOne(HtsInCtrl(proc_handle, 1), &v))
    w->line_approx = v;
}

void HtsOpSetPaint(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);

  if (w == NULL)
    return;
  HtsSetText(proc_handle, w->paint, sizeof w->paint);
}

void HtsOpSetShape(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);

  if (w == NULL)
    return;
  HtsSetText(proc_handle, w->shape, sizeof w->shape);
}

void HtsOpSetLut(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);

  if (w == NULL)
    return;
  HtsSetText(proc_handle, w->lut, sizeof w->lut);
}

void HtsOpSetContourStyle(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);

  if (w == NULL)
    return;
  HtsSetText(proc_handle, w->contour_style, sizeof w->contour_style);
}

/* ---- the appearance getters -------------------------------------------- */
/* Defaults on a fresh window now follow the shipped 'visible' window:
   get_shape "original", get_paint "default", get_draw "fill",
   get_line_width 1 (integer), get_lut "default", get_contour_style "stroke".
   (Measured quirk of the shipped runtime, not reproduced: a 'buffer' window
   answers get_draw "margin".)  get_line_approx answers 5104 for a buffer
   window, like get_window_pointer3. */
static void HtsGetTextProp(Hproc_handle proc_handle, int which)
{
  HtsWindow*  w = HtsRequireWindow(proc_handle, 0);
  char const* v;

  if (w == NULL)
    return;
  switch (which)
  {
    case 0: v = w->shape; break;
    case 1: v = w->paint; break;
    case 2: v = w->draw; break;
    case 3: v = w->lut; break;
    default: v = w->contour_style; break;
  }
  HtsOutStrings(proc_handle, 0, &v, 1);
}

void HtsOpGetShape(Hproc_handle proc_handle)
{
  HtsGetTextProp(proc_handle, 0);
}

void HtsOpGetPaint(Hproc_handle proc_handle)
{
  HtsGetTextProp(proc_handle, 1);
}

void HtsOpGetDraw(Hproc_handle proc_handle)
{
  HtsGetTextProp(proc_handle, 2);
}

void HtsOpGetLut(Hproc_handle proc_handle)
{
  HtsGetTextProp(proc_handle, 3);
}

void HtsOpGetContourStyle(Hproc_handle proc_handle)
{
  HtsGetTextProp(proc_handle, 4);
}

void HtsOpGetLineWidth(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);

  if (w == NULL)
    return;
  if (w->line_width_is_int)
  {
    INT4_8 v = (INT4_8)w->line_width;

    HtsOutLongs(proc_handle, 0, &v, 1);
  }
  else
    HtsOutDoubles(proc_handle, 0, &w->line_width, 1);
}

void HtsOpGetLineApprox(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);

  if (w == NULL)
    return;
  if (w->mode == HTS_WIN_MODE_BUFFER)
  {
    HProcFail(proc_handle, H_ERR_DNA);
    return;
  }
  HtsOutLongs(proc_handle, 0, &w->line_approx, 1);
}

void HtsOpSetLineStyle(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);
  HProcParam* p = HtsInCtrl(proc_handle, 1);
  INT4_8*     style = NULL;
  INT4_8      i;

  if (w == NULL || p == NULL)
    return;
  if (p->num > 0)
  {
    style = (INT4_8*)malloc((size_t)p->num * sizeof *style);
    if (style == NULL)
    {
      HProcFail(proc_handle, H_MSG_FAIL);
      return;
    }
    for (i = 0; i < p->num; i++)
      style[i] = HtsElemLong(p, i);
  }
  free(w->line_style);
  w->line_style = style;
  w->line_style_num = p->num;
}

void HtsOpGetLineStyle(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);

  if (w != NULL)
    HtsOutLongs(proc_handle, 0, w->line_style, w->line_style_num);
}

void HtsOpSetFont(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);

  if (w == NULL)
    return;
  HtsSetText(proc_handle, w->font, sizeof w->font);
}

/* ---- query_font --------------------------------------------------------- */

/* query_font (WindowHandle : : : AvailableFonts)
 *
 * The shipped runtime answers with the font families the platform reports; on
 * this machine that is 206 names ending in "default" (measured, see the
 * set_display_font note in plan.md).  The only caller in the shipped tree is
 * procedures/general/set_display_font.hdvp, and it just asks whether one of its
 * candidate names is present -- but the list is enumerated for real so the name
 * it picks is one set_font will be asked to use. */
#if defined(_WIN32)

typedef struct
{
  char** names;
  int    count;
  int    cap;
} HtsFontList;

static bool HtsFontListHas(HtsFontList const* l, char const* name)
{
  int i;

  for (i = 0; i < l->count; i++)
    if (strcmp(l->names[i], name) == 0)
      return true;
  return false;
}

static bool HtsFontListAdd(HtsFontList* l, char const* name)
{
  char* copy;
  size_t len;

  if (HtsFontListHas(l, name))
    return true;
  if (l->count >= l->cap)
  {
    int    cap2  = l->cap == 0 ? 64 : l->cap * 2;
    char** grown = (char**)realloc(l->names, (size_t)cap2 * sizeof(char*));
    if (grown == NULL)
      return false;
    l->names = grown;
    l->cap   = cap2;
  }
  len  = strlen(name);
  copy = (char*)malloc(len + 1);
  if (copy == NULL)
    return false;
  memcpy(copy, name, len + 1);
  l->names[l->count++] = copy;
  return true;
}

extern bool HtsDWriteEnumerateFonts(
    bool (*add)(void* context, wchar_t const* name, unsigned int length),
    void* context);

static bool HtsFontListAddWide(void* context, wchar_t const* wide, unsigned int length)
{
  HtsFontList* list = (HtsFontList*)context;
  int bytes = WideCharToMultiByte(CP_UTF8, 0, wide, (int)length, NULL, 0, NULL, NULL);
  char* utf8;
  bool ok;

  if (bytes <= 0)
    return true;
  utf8 = (char*)malloc((size_t)bytes + 1);
  if (utf8 == NULL)
    return false;
  WideCharToMultiByte(CP_UTF8, 0, wide, (int)length, utf8, bytes, NULL, NULL);
  utf8[bytes] = '\0';
  ok = strncmp(utf8, "Global ", 7) == 0 || HtsFontListAdd(list, utf8);
  free(utf8);
  return ok;
}

static bool HtsQueryFontList(HtsFontList* list)
{
  return HtsDWriteEnumerateFonts(HtsFontListAddWide, list);
}

static INIT_ONCE g_font_once = INIT_ONCE_STATIC_INIT;
static HtsFontList g_fonts;
static int g_font_state;

static BOOL CALLBACK HtsFontInit(PINIT_ONCE once, PVOID parameter, PVOID* context)
{
  (void)once;
  (void)parameter;
  (void)context;
  g_font_state = HtsQueryFontList(&g_fonts) && HtsFontListAdd(&g_fonts, "default")
                     ? 1 : -1;
  return TRUE;
}
#endif

void HtsOpQueryFont(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);

  if (w == NULL)
    return;
  (void)w;
#if defined(_WIN32)
  {
    (void)InitOnceExecuteOnce(&g_font_once, HtsFontInit, NULL, NULL);
    if (g_font_state > 0)
      HtsOutStrings(proc_handle, 0, (char const* const*)g_fonts.names,
                    (INT4_8)g_fonts.count);
  }
#else
  {
    static char const* const k_fonts[] = {
        "Arial",        "Consolas",          "Courier New",
        "DejaVu Sans",  "DejaVu Sans Mono",  "Liberation Mono",
        "Liberation Sans", "Liberation Serif", "Times New Roman",
        "default"};
    HtsOutStrings(proc_handle, 0, k_fonts,
                  (INT4_8)(sizeof k_fonts / sizeof k_fonts[0]));
  }
#endif
}

void HtsOpGetFont(Hproc_handle proc_handle)
{
  HtsWindow*  w = HtsRequireWindow(proc_handle, 0);
  char const* v;

  if (w == NULL)
    return;
  v = w->font;
  HtsOutStrings(proc_handle, 0, &v, 1);
}

/* ---- get/set_window_param ---------------------------------------------- */

void HtsOpGetWindowParam(Hproc_handle proc_handle)
{
  HtsWindow*  w;
  char        name[64];
  HtsWinParam* p;

  /* A window that has already been closed answers the empty tuple instead of an
     error.  Measured with the shipped runtime: open_window, close_window, then
     get_window_param still returns H_MSG_OK and leaves the output unassigned.
     HDevelop relies on that while it tears a program's windows down -- it walks
     the handles it knows and asks for their parameters, and a 2454 here ends in
     an uncaught HenException("LITE handle was already cleared") that takes the
     whole IDE down with signal 22. */
  {
    void* hh = HtsSlotHandle(HtsInCtrl(proc_handle, 0));

    if (hh != NULL && HtsHandleData(hh, HTS_HANDLE_WINDOW) == NULL)
    {
      HtsOutStrings(proc_handle, 0, NULL, 0);
      return;
    }
  }
  w = HtsRequireWindow(proc_handle, 0);
  if (w == NULL)
    return;
  HtsSlotText(HtsInCtrl(proc_handle, 1), 0, name, sizeof name);
  p = HtsWinParamFind(w, name);
  if (p == NULL)
  {
    HtsLogWinParam("get_window_param", name);
    HProcFail(proc_handle, HTS_ERR_WIN_PARAM);
    return;
  }
  if (p->type < 0) /* a parameter this window type cannot answer */
  {
    HProcFail(proc_handle, -p->type);
    return;
  }
  if (p->type == HPROC_PARAM_TYPE_LONG)
  {
    HtsOutLongs(proc_handle, 0, &p->i, 1);
    return;
  }
  if (p->type == HPROC_PARAM_TYPE_DOUBLE)
  {
    HtsOutDoubles(proc_handle, 0, &p->d, 1);
    return;
  }
  if (p->type == 8)
  {
    HtsOutElem elems[3];
    int        k;
    int        n = p->mixed_n > 3 ? 3 : p->mixed_n;

    memset(elems, 0, sizeof elems);
    for (k = 0; k < n; k++)
    {
      elems[k].kind = 2;
      elems[k].s    = p->mixed[k];
    }
    HtsOutMixedTuple(proc_handle, 0, elems, n);
    return;
  }
  {
    char const* v = p->s;

    HtsOutStrings(proc_handle, 0, &v, 1);
  }
}

void HtsOpSetWindowParam(Hproc_handle proc_handle)
{
  HtsWindow*   w = HtsRequireWindow(proc_handle, 0);
  char         name[64];
  HProcParam*  val;
  HtsWinParam* p;

  if (w == NULL)
    return;
  HtsSlotText(HtsInCtrl(proc_handle, 1), 0, name, sizeof name);
  val = HtsInCtrl(proc_handle, 2);
  p = HtsWinParamFind(w, name);
  if (p == NULL)
  {
    HtsLogWinParam("set_window_param", name);
    HProcFail(proc_handle, HTS_ERR_WIN_PARAM);
    return;
  }
  if (p->type < 0)
  {
    HtsLogWinParam("rejected", name);
    HProcFail(proc_handle, -p->type);
    return;
  }
  if (val == NULL || val->num == 0)
  {
    HProcFail(proc_handle, HTS_ERR_WIN_PARAM_VAL);
    return;
  }
  if (p->type == HPROC_PARAM_TYPE_LONG)
  {
    INT4_8 v;

    if (!HtsSlotOne(val, &v))
    {
      HProcFail(proc_handle, HTS_ERR_WIN_PARAM_VAL);
      return;
    }
    p->i = v;
    return;
  }
  if (p->type == HPROC_PARAM_TYPE_DOUBLE)
  {
    if (val->num != 1)
    {
      HProcFail(proc_handle, HTS_ERR_WIN_PARAM_VAL);
      return;
    }
    p->d = HtsElemDouble(val, 0);
    return;
  }
  if (p->type == 8)
  {
    INT4_8 k;
    int    n = (int)(val->num > 3 ? 3 : val->num);

    p->mixed_n = n;
    for (k = 0; k < n; k++)
      HtsSlotText(val, (int)k, p->mixed[k], sizeof p->mixed[k]);
    return;
  }
  HtsSlotText(val, 0, p->s, sizeof p->s);
}

/* ---- window type ------------------------------------------------------- */

void HtsOpQueryWindowType(Hproc_handle proc_handle)
{
  /* Measured: the shipped Windows build answers exactly these three back ends
     (no 'X-Window'), and no official example script calls this operator
     (0 of 921), so nothing else depends on it. */
  static char const* const types[3] = {"WIN32-Window", "pixmap", "PostScript"};
  char const* v[3];
  int         k;

  for (k = 0; k < 3; k++)
    v[k] = types[k];
  HtsOutStrings(proc_handle, 0, v, 3);
}

void HtsOpGetWindowType(Hproc_handle proc_handle)
{
  HtsWindow*  w;
  char const* v;

  /* get_window_type answers the type of the window it is given, but it is also
     the global "what kind of window does this build make" query: hdevelop calls
     it with the string "default" (measured with HTS_WIN_DBG in
     build/hdev-audit, which showed ctrl 0 as type 4 num 1 "default") and
     expects an answer, not 5100.  Demanding a resolvable window handle here was
     what made HDevelop report "????????: Wrong (logical) window
     number". */
  w = HtsWindowOf(proc_handle, 0);
  v = (w != NULL) ? w->type : HTS_WIN_TYPE_NAME;
  HtsOutStrings(proc_handle, 0, &v, 1);
}

/* Full-image domain for the images this module hands out: one run per row. */
static Hrlregion* HtsFullDomainRegion(int width, int height)
{
  Hrlregion* region = HtsRegionAlloc((size_t)height);
  int        r;

  if (region == NULL)
    return NULL;
  for (r = 0; r < height; r++)
    if (HtsRegionAddRun(region, r, 0, width - 1) != H_MSG_OK)
    {
      free(region);
      return NULL;
    }
  return region;
}

/* ---- drawing ------------------------------------------------------------ */

/* disp_obj / disp_region / disp_image / disp_xld all funnel through
   halcon.dll 0x1aaf500, which switches on the object kind.  We only need the
   region case to be pixel faithful; an image is copied through the part
   transform, and XLD/unknown objects are accepted without drawing (there is no
   example script whose observable result depends on contour pixels).
 *
 * An object tuple draws every element in tuple order, later ones on top of
 * earlier ones -- measured on the shipped hrun with concat_obj of a 40x30 image
 * holding 100 and a 20x10 image holding 200: the window shows 200 inside the
 * small image and 100 outside it. */

static void HtsDispRegionObjectAt(Hproc_handle proc_handle, HtsWindow* w,
                                  INT4_8 index)
{
  Hrlregion*    region = HProcInObjRegionAt(proc_handle, 1, index);
  unsigned char rgb[3];
  unsigned int  alpha;

  if (region == NULL)
    return;
  HtsCurrentColor(w, rgb, &alpha);
  HtsWindowPaintRegion(w, region, rgb, alpha);
  HtsWinNotify(w);
}

static INT4_8 HtsDispObjectCount(Hproc_handle proc_handle)
{
  return HProcInObjComponentCount(proc_handle, 1);
}

static void HtsDispRegionObject(Hproc_handle proc_handle, HtsWindow* w)
{
  INT4_8 i;
  INT4_8 n = HtsDispObjectCount(proc_handle);

  for (i = 0; i < n; i++)
    HtsDispRegionObjectAt(proc_handle, w, i);
}

/* Clamp one gray value into the byte range the raster holds. */
static unsigned char HtsToByte(double v)
{
  if (v < 0.0)
    v = 0.0;
  if (v > 255.0)
    v = 255.0;
  return (unsigned char)(v + 0.5);
}

/* Display an image into the window raster.
 *
 * A three channel image is displayed in colour, one channel per raster colour:
 * the shipped front end shows a three channel object as an RGB picture, which
 * is also what the colour probes expect (a 200/100/50 three channel image has
 * to come back as (200,100,50) after dump_window_image).  Fewer than three
 * channels replicate the first one, which is the gray path. */
/* The image cell a window pixel shows.
 *
 * The forward fill this replaces walked every image cell, clipped its window
 * rectangle and let later cells overwrite earlier ones.  That resolves to
 * exactly one cell per window pixel: the cell whose image interval contains
 * the coordinate first + window * scale.  Where several cells land in the same
 * window pixel the last one wins, which is that coordinate's floor.  A
 * mirrored part (scale < 0) is one lower because set_part swaps the interval
 * ends.  Both forms were checked against the old rasteriser over 6000 random
 * part settings with no difference. */
static INT4_8 HtsPartSample(double first, double scale, INT4_8 win)
{
  double v = first + (double)win * scale;

  return (scale < 0.0) ? (INT4_8)ceil(v) - 1 : (INT4_8)floor(v);
}

/* Display an image into the window raster.
 *
 * A three channel image is displayed in colour, one channel per raster colour:
 * the shipped front end shows a three channel object as an RGB picture, which
 * is also what the colour probes expect (a 200/100/50 three channel image has
 * to come back as (200,100,50) after dump_window_image).  Fewer than three
 * channels replicate the first one, which is the gray path.
 *
 * Every window pixel is filled from the cell it shows, so the cost follows the
 * window instead of the image.  Walking the image instead cost 135 ms per
 * display for a 4096x3072 image in a 640x480 window, no matter how little of
 * it was visible, and the IDE graphics window redraws through here on every
 * pan and zoom step. */
static bool HtsDomainIsFull(Hrlregion const* domain, HIMGDIM width,
                            HIMGDIM height)
{
  HITEMCNT i;

  if (domain == NULL || domain->is_compl || domain->num != (HITEMCNT)height)
    return false;
  for (i = 0; i < (HITEMCNT)height; i++)
  {
    Hrun const* r = &domain->rl[i];

    if (r->l != (HIMGCOOR)i || r->cb != 0 || r->ce != (HIMGCOOR)(width - 1))
      return false;
  }
  return true;
}

/* The shipped runtime renders a solid-rectangle domain through the direct
   image path (exact pixel values); any other domain shape goes through the
   general masked path, whose gray LUT answers f(0)=0 and f(v)=v-1 for v>0
   (measured: 10->9, 100->99, 255->254 on circle/threshold domains, while
   rectangle domains stay exact). */
static bool HtsDomainIsRectangle(Hrlregion const* domain)
{
  HITEMCNT i;

  if (domain == NULL || domain->is_compl || domain->num < 1)
    return false;
  for (i = 1; i < domain->num; i++)
  {
    Hrun const* a = &domain->rl[i - 1];
    Hrun const* b = &domain->rl[i];

    if (b->l != a->l + 1 || b->cb != a->cb || b->ce != a->ce)
      return false;
  }
  return true;
}

/* True when (sr, sc) lies inside the region.  `cursor` walks runs in order;
   rows are consumed monotonically by the display loop, so the scan is
   O(runs + probes) over the whole display. */
static bool HtsDomainTest(Hrlregion const* domain, HITEMCNT* cursor,
                          HIMGCOOR sr, HIMGCOOR sc)
{
  HITEMCNT k = *cursor;
  bool     inside = false;

  while (k < domain->num && domain->rl[k].l < sr)
    k++;
  *cursor = k;
  while (k < domain->num && domain->rl[k].l == sr && domain->rl[k].ce < sc)
    k++;
  if (k < domain->num && domain->rl[k].l == sr &&
      domain->rl[k].cb <= sc && sc <= domain->rl[k].ce)
    inside = true;
  return domain->is_compl ? !inside : inside;
}

/* Anti-aliased masked rendering used for non-rectangular domains, matching
   the shipped runtime's general display path: each window pixel collects the
   area-weighted image values of the domain pixels its part cell covers,
   normalises by the cell area, rounds, then applies the same f(v)=v-1 LUT.
   Measured against the shipped hrun (reduce_domain.hdev, window 256 over a
   1600x1200 image): the dump answers blend values at region edges (e.g. a
   15% covered pad pixel answers 30 for a 193 pad). */
static unsigned char HtsCovByte(double acc, double norm)
{
  int v = (int)(acc / norm + 0.5);

  return (unsigned char)(v > 0 ? v - 1 : 0);
}

static void HtsDispImageCoverage(HtsWindow* w, Himage const* image,
                                 unsigned char const* pr,
                                 unsigned char const* pg,
                                 unsigned char const* pb, int nch,
                                 Hrlregion const* domain, double first_r,
                                 double scale_r, double first_c,
                                 double scale_c)
{
  double   norm = scale_r * scale_c;
  HITEMCNT cursor = 0;
  INT4_8   wr, wc;

  for (wr = 0; wr < w->height; wr++)
  {
    double y0 = first_r + (double)wr * scale_r;
    double y1 = y0 + scale_r;
    INT4_8 iy0, iy1, rr;
    HITEMCNT rowidx[64];
    int nrows = 0;
    unsigned char* dst = w->raster + (size_t)wr * (size_t)w->width * 3u;

    if (y1 <= 0.0 || y0 >= (double)image->height)
      continue;
    iy0 = (INT4_8)floor(y0);
    iy1 = (INT4_8)ceil(y1);
    if (iy0 < 0)
      iy0 = 0;
    if (iy1 > image->height)
      iy1 = image->height;
    if (iy1 - iy0 > 64)
      iy1 = iy0 + 64;
    {
      HITEMCNT k = cursor;

      while (k < domain->num && domain->rl[k].l < iy0)
        k++;
      cursor = k;
      for (rr = iy0; rr < iy1; rr++)
      {
        HITEMCNT first = k;

        while (k < domain->num && domain->rl[k].l == rr)
          k++;
        rowidx[nrows++] = first;
      }
    }
    for (wc = 0; wc < w->width; wc++, dst += 3)
    {
      double x0 = first_c + (double)wc * scale_c;
      double x1 = x0 + scale_c;
      INT4_8 ix0, ix1;
      double a0 = 0.0, a1 = 0.0, a2 = 0.0;

      if (x1 <= 0.0 || x0 >= (double)image->width)
        continue;
      ix0 = (INT4_8)floor(x0);
      ix1 = (INT4_8)ceil(x1);
      if (ix0 < 0)
        ix0 = 0;
      if (ix1 > image->width)
        ix1 = image->width;
      for (rr = iy0; rr < iy1; rr++)
      {
        double wy = (y1 < (double)(rr + 1) ? y1 : (double)(rr + 1)) -
                    (y0 > (double)rr ? y0 : (double)rr);
        HITEMCNT k;

        if (wy <= 0.0)
          continue;
        k = rowidx[rr - iy0];
        while (k < domain->num && domain->rl[k].l == rr &&
               domain->rl[k].cb < ix1)
        {
          Hrun const* run = &domain->rl[k];
          INT4_8      cb, ce, cc;

          if (run->ce >= ix0)
          {
            cb = run->cb > ix0 ? run->cb : ix0;
            ce = run->ce < ix1 - 1 ? run->ce : ix1 - 1;
            for (cc = cb; cc <= ce; cc++)
            {
              double xlo = x0 > (double)cc ? x0 : (double)cc;
              double xhi = x1 < (double)(cc + 1) ? x1 : (double)(cc + 1);
              double wt  = wy * (xhi - xlo);
              size_t idx = (size_t)rr * (size_t)image->width + (size_t)cc;

              a0 += wt * (double)pr[idx];
              if (nch >= 3)
              {
                a1 += wt * (double)pg[idx];
                a2 += wt * (double)pb[idx];
              }
            }
          }
          k++;
        }
      }
      dst[0] = HtsCovByte(a0, norm);
      if (nch >= 3)
      {
        dst[1] = HtsCovByte(a1, norm);
        dst[2] = HtsCovByte(a2, norm);
      }
      else
      {
        dst[1] = dst[0];
        dst[2] = dst[0];
      }
    }
  }
}

static void HtsDispImageObjectAt(Hproc_handle proc_handle, HtsWindow* w,
                                 INT4_8 index)
{
  Himage* image = NULL;
  Himage* ch[3];
  int     nch;
  int     k;
  double  first_r, scale_r, first_c, scale_c;
  INT4_8  wr, wc;
  INT4_8* col = NULL;
  unsigned char const* pr = NULL;
  unsigned char const* pg = NULL;
  unsigned char const* pb = NULL;
  bool    packed = false;
  Hrlregion* domain;
  bool    mask = false;
  bool    lut_minus_one = false;
  HITEMCNT dom_cursor = 0;

  if (HtsObjFirstImage(proc_handle, 1, index, &image) != H_MSG_OK)
    return;
  domain = HProcInObjRegionAt(proc_handle, 1, index);
  if (!HtsRasterEnsure(w))
    return;
  if (!HtsPartScale(w, true, &first_r, &scale_r) ||
      !HtsPartScale(w, false, &first_c, &scale_c))
    return;

  nch = HtsObjChannelCount(proc_handle, 1, index);
  if (nch < 1)
    nch = 1;
  if (nch > 3)
    nch = 3;
  for (k = 0; k < nch; k++)
  {
    ch[k] = HtsObjChannelImage(proc_handle, 1, index, k);
    if (ch[k] == NULL || ch[k]->width != image->width ||
        ch[k]->height != image->height)
    {
      nch = 1;
      break;
    }
  }
  /* Reading the byte planes directly keeps the inner loop to one load per
     channel; every other pixel type goes through the accessor. */
  if (nch >= 3)
  {
    packed = ch[0]->kind == BYTE_IMAGE && ch[0]->pixel.b != NULL &&
             ch[1]->kind == BYTE_IMAGE && ch[1]->pixel.b != NULL &&
             ch[2]->kind == BYTE_IMAGE && ch[2]->pixel.b != NULL;
    pr = ch[0]->pixel.b;
    pg = ch[1]->pixel.b;
    pb = ch[2]->pixel.b;
  }
  else
  {
    packed = image->kind == BYTE_IMAGE && image->pixel.b != NULL;
    pr = image->pixel.b;
  }

  col = (INT4_8*)malloc(sizeof(INT4_8) * (size_t)w->width);
  if (col != NULL)
    for (wc = 0; wc < w->width; wc++)
      col[wc] = HtsPartSample(first_c, scale_c, wc);

  /* The shipped runtime paints only pixels that lie inside the object's
     domain; outside pixels keep whatever the window already shows. */
  if (domain != NULL)
  {
    mask = !HtsDomainIsFull(domain, image->width, image->height);
    lut_minus_one = mask && !HtsDomainIsRectangle(domain);
  }

  if (mask && lut_minus_one && packed)
  {
    HtsDispImageCoverage(w, image, pr, pg, pb, nch, domain, first_r, scale_r,
                         first_c, scale_c);
    free(col);
    HtsWinNotify(w);
    return;
  }

  w->plane_dirty = 1;
  for (wr = 0; wr < w->height; wr++)
  {
    INT4_8         sr = HtsPartSample(first_r, scale_r, wr);
    unsigned char* dst;

    if (sr < 0 || sr >= image->height)
      continue;
    dst = w->raster + (size_t)wr * (size_t)w->width * 3u;
    for (wc = 0; wc < w->width; wc++, dst += 3)
    {
      INT4_8 sc = (col != NULL) ? col[wc] : HtsPartSample(first_c, scale_c, wc);

      if (sc < 0 || sc >= image->width)
        continue;
      if (mask &&
          !HtsDomainTest(domain, &dom_cursor, (HIMGCOOR)sr, (HIMGCOOR)sc))
        continue;
      if (packed)
      {
        size_t idx = (size_t)sr * (size_t)image->width + (size_t)sc;

        if (nch >= 3)
        {
          dst[0] = (unsigned char)(lut_minus_one && pr[idx] > 0 ? pr[idx] - 1 : pr[idx]);
          dst[1] = (unsigned char)(lut_minus_one && pg[idx] > 0 ? pg[idx] - 1 : pg[idx]);
          dst[2] = (unsigned char)(lut_minus_one && pb[idx] > 0 ? pb[idx] - 1 : pb[idx]);
        }
        else
        {
          unsigned char g = (unsigned char)(lut_minus_one && pr[idx] > 0 ? pr[idx] - 1 : pr[idx]);

          dst[0] = dst[1] = dst[2] = g;
        }
      }
      else
      {
        unsigned char rgb[3];

        if (nch >= 3)
        {
          rgb[0] = HtsToByte(HtsImageGetPixel(ch[0], (int)sr, (int)sc));
          rgb[1] = HtsToByte(HtsImageGetPixel(ch[1], (int)sr, (int)sc));
          rgb[2] = HtsToByte(HtsImageGetPixel(ch[2], (int)sr, (int)sc));
        }
        else
        {
          unsigned char g = HtsToByte(HtsImageGetPixel(image, (int)sr,
                                                       (int)sc));

          rgb[0] = g;
          rgb[1] = g;
          rgb[2] = g;
        }
        if (lut_minus_one)
        {
          if (rgb[0] > 0) rgb[0]--;
          if (rgb[1] > 0) rgb[1]--;
          if (rgb[2] > 0) rgb[2]--;
        }
        dst[0] = rgb[0];
        dst[1] = rgb[1];
        dst[2] = rgb[2];
      }
    }
  }
  free(col);
  HtsWinNotify(w);
}

static void HtsDispImageObject(Hproc_handle proc_handle, HtsWindow* w)
{
  INT4_8 i;
  INT4_8 n = HtsDispObjectCount(proc_handle);

  for (i = 0; i < n; i++)
    HtsDispImageObjectAt(proc_handle, w, i);
}

/* disp_obj(Object, WindowHandle) : the object may be a region or an image.
 *
 * Each element of the object tuple is drawn in turn and dispatched on its own
 * kind, so concat_obj of images, regions or XLD all display completely. */
void HtsOpDispObj(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);
  INT4_8     i;
  INT4_8     n;

  if (w == NULL)
    return;
  n = HtsDispObjectCount(proc_handle);
  for (i = 0; i < n; i++)
  {
    Himage* image = NULL;

    if (HtsObjFirstImage(proc_handle, 1, i, &image) == H_MSG_OK)
    {
      HtsDispImageObjectAt(proc_handle, w, i);
      continue;
    }
    if (HProcInObjXld(proc_handle, 1, i, NULL, NULL, NULL) != NULL)
    {
      HtsDispXldObjectAt(proc_handle, w, i);
      continue;
    }
    HtsDispRegionObjectAt(proc_handle, w, i);
  }
}

/* disp_region(Region, WindowHandle) */
void HtsOpDispRegion(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);

  if (w != NULL)
    HtsDispRegionObject(proc_handle, w);
}

/* disp_image(Image, WindowHandle) */
void HtsOpDispImage(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);

  if (w != NULL)
    HtsDispImageObject(proc_handle, w);
}

/* disp_xld(XLD, WindowHandle) */
void HtsOpDispXld(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);

  if (w != NULL)
    HtsDispXldObject(proc_handle, w);
}

/* disp_line(WindowHandle, Row1, Column1, Row2, Column2)

   A Bresenham segment in image coordinates, painted with the current pen colour.
   The shipped runtime routes this through IODDispLines -> IOImageDispLines, which
   at line_width < 2 builds an Hrlregion with HRLLine and then clips and paints
   it; the exact endpoint rule of that rasteriser is pinned by
   baseline/window_draw_geo.txt, which records every lit column per row for
   fourteen segment configurations. */
static void HtsDrawLineSegment(HtsWindow* w, INT4_8 r1, INT4_8 c1, INT4_8 r2,
                               INT4_8 c2, unsigned char const rgb[3],
                               unsigned int alpha)
{
  INT4_8 dr = (r2 > r1) ? (r2 - r1) : (r1 - r2);
  INT4_8 dc = (c2 > c1) ? (c2 - c1) : (c1 - c2);
  INT4_8 sr = (r1 < r2) ? 1 : -1;
  INT4_8 sc = (c1 < c2) ? 1 : -1;
  INT4_8 err = dc - dr;
  INT4_8 r = r1;
  INT4_8 c = c1;

  for (;;)
  {
    HtsRasterSet(w, r, c, rgb, alpha);
    if (r == r2 && c == c2)
      break;
    {
      INT4_8 e2 = 2 * err;

      if (e2 > -dr)
      {
        err -= dr;
        c += sc;
      }
      if (e2 < dc)
      {
        err += dc;
        r += sr;
      }
    }
  }
}

void HtsOpDispLine(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);
  INT4_8     r1, c1, r2, c2;
  unsigned char rgb[3];
  unsigned int  alpha;
  double        first_r, scale_r, first_c, scale_c;

  if (w == NULL)
    return;
  if (!HtsSlotOne(HtsInCtrl(proc_handle, 1), &r1) ||
      !HtsSlotOne(HtsInCtrl(proc_handle, 2), &c1) ||
      !HtsSlotOne(HtsInCtrl(proc_handle, 3), &r2) ||
      !HtsSlotOne(HtsInCtrl(proc_handle, 4), &c2))
  {
    HProcFail(proc_handle, 1302);
    return;
  }
  if (!HtsPartScale(w, true, &first_r, &scale_r) ||
      !HtsPartScale(w, false, &first_c, &scale_c))
    return;
  HtsCurrentColor(w, rgb, &alpha);
  /* The raster is addressed in window coordinates; the part transform maps an
     image coordinate v to (v - first) / scale. */
  r1 = (INT4_8)floor(((double)r1 - first_r) / (scale_r != 0.0 ? scale_r : 1.0));
  r2 = (INT4_8)floor(((double)r2 - first_r) / (scale_r != 0.0 ? scale_r : 1.0));
  c1 = (INT4_8)floor(((double)c1 - first_c) / (scale_c != 0.0 ? scale_c : 1.0));
  c2 = (INT4_8)floor(((double)c2 - first_c) / (scale_c != 0.0 ? scale_c : 1.0));
  HtsDrawLineSegment(w, r1, c1, r2, c2, rgb, alpha);
}

/* The remaining display primitives. They share HtsDrawLineSegment, so they all
   honour the current pen colour and the part transform, and each is a plain
   geometric shape rather than a scan-converted region. Pixel-exact agreement
   with the shipped rasteriser is NOT claimed: probe_draw_geo.py shows that the
   shipped disp_line omits a different endpoint depending on whether the segment
   is horizontal, vertical or diagonal, and that anti_aliasing switches to a
   separate coverage renderer. These bodies draw the full segment, which is what
   a program seen on screen needs. */

static bool HtsDispPrep(Hproc_handle proc_handle, HtsWindow** out,
                        unsigned char rgb[3], unsigned int* alpha,
                        double* first_r, double* scale_r, double* first_c,
                        double* scale_c)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);

  if (w == NULL)
    return false;
  if (!HtsPartScale(w, true, first_r, scale_r) ||
      !HtsPartScale(w, false, first_c, scale_c))
    return false;
  HtsCurrentColor(w, rgb, alpha);
  *out = w;
  return true;
}

static void HtsDispPoint(HtsWindow* w, double row, double col,
                         unsigned char const rgb[3], unsigned int alpha,
                         double first_r, double scale_r, double first_c,
                         double scale_c)
{
  /* same zoom-aware point mapping as HtsDispSegment */
  double sr = scale_r != 0.0 ? scale_r : 1.0;
  double sc = scale_c != 0.0 ? scale_c : 1.0;

  HtsRasterSet(w,
               (INT4_8)floor((row + 0.5 - first_r) / sr),
               (INT4_8)floor((col + 0.5 - first_c) / sc),
               rgb, alpha);
}

/* Xiaolin Wu anti-aliased segment on sub-pixel coordinates, pixel centres at
   integer rows/cols.  The shipped XLD rasteriser anti-aliases (measured blend
   levels 127/128/191/192 = 1/2 and 3/4 coverage on a diagonal contour) and is
   centred on the true coordinates; the previous floor+Bresenham path drew a
   circle of centre (50,50) with raster centroid (49.63,49.39) -- the visible
   "everything shifted up-left" -- where the shipped centroid is (50.1,50.0). */
static void HtsDrawLineSegmentAA(HtsWindow* w, double r1, double c1, double r2,
                                 double c2, unsigned char const rgb[3],
                                 unsigned int alpha)
{
  int    steep = fabs(c2 - c1) > fabs(r2 - r1);
  double dr;
  double dc;
  double slope;
  double x0;
  double x1;
  double y;
  int    x;

  if (steep)
  {
    double t;

    t = r1; r1 = c1; c1 = t;
    t = r2; r2 = c2; c2 = t;
  }
  if (r1 > r2)
  {
    double t;

    t = r1; r1 = r2; r2 = t;
    t = c1; c1 = c2; c2 = t;
  }
  dr = r2 - r1;
  dc = c2 - c1;
  slope = dr != 0.0 ? dc / dr : 0.0;
  x0 = r1;
  x1 = r2;
  y  = c1;
  for (x = (int)floor(x0 + 0.5); x <= (int)floor(x1 + 0.5); x++)
  {
    double yc = y + (x - x0) * slope;
    double fr = yc - floor(yc);
    int    xi = (int)floor(yc);
    double c1a = (1.0 - fr) * 255.0;
    double c2a = fr * 255.0;
    unsigned int a1 = (unsigned int)(c1a + 0.5);
    unsigned int a2 = (unsigned int)(c2a + 0.5);

    a1 = a1 * alpha / 255u;
    a2 = a2 * alpha / 255u;
    if (steep)
    {
      HtsRasterSet(w, xi, x, rgb, a1);
      HtsRasterSet(w, xi + 1, x, rgb, a2);
    }
    else
    {
      HtsRasterSet(w, x, xi, rgb, a1);
      HtsRasterSet(w, x, xi + 1, rgb, a2);
    }
  }
}

static void HtsDispSegment(HtsWindow* w, double r1, double c1, double r2,
                           double c2, unsigned char const rgb[3],
                           unsigned int alpha, double first_r, double scale_r,
                           double first_c, double scale_c)
{
  /* Point-to-raster mapping under zoom: image pixel r covers the raster
     interval [(r-first)/scale, (r+1-first)/scale), so a sub-pixel COORDINATE
     v sits at scene position (v + 0.5 - first)/scale; the AA rasteriser wants
     pixel-centre coordinates, hence the final -0.5.  The plain
     (v - first)/scale used before lands up-left of the image feature by
     (0.5/scale - 0.5) raster pixels -- invisible at scale 1 (all dump probes
     matched) but a clear up-left shift of XLD overlays in the zoomed IDE
     graphic window (0.5/scale grows with the zoom factor). */
  double sr = scale_r != 0.0 ? scale_r : 1.0;
  double sc = scale_c != 0.0 ? scale_c : 1.0;

  HtsDrawLineSegmentAA(w, (r1 + 0.5 - first_r) / sr - 0.5,
                       (c1 + 0.5 - first_c) / sc - 0.5,
                       (r2 + 0.5 - first_r) / sr - 0.5,
                       (c2 + 0.5 - first_c) / sc - 0.5, rgb, alpha);
}

/* Paint every XLD contour of the object as a polyline.
 *
 * The shipped runtime draws XLD through the same IODDispLines rasteriser as
 * disp_line, which is why the point sequence is joined segment by segment and
 * each segment goes through HtsDrawLineSegment.  Sub pixel coordinates are
 * floored, and a contour that closes repeats its first point, so no extra
 * closing segment is added here.  set_line_width > 1 is not reproduced (same
 * limitation as the region margin path). */
static void HtsDispXldObjectAt(Hproc_handle proc_handle, HtsWindow* w,
                               INT4_8 index)
{
  unsigned char rgb[3];
  unsigned int  alpha;
  double        fr, sr, fc, sc;
  int           type = 0;
  Hcont*        c;
  INT4_8        i;

  if (w == NULL)
    return;
  if (!HtsRasterEnsure(w))
    return;
  if (!HtsPartScale(w, true, &fr, &sr) ||
      !HtsPartScale(w, false, &fc, &sc))
    return;
  HtsCurrentColor(w, rgb, &alpha);
  c = (Hcont*)HProcInObjXld(proc_handle, 1, index, &type, NULL, NULL);
  if (c == NULL || type != XLD_CONTOUR_ID || c->num < 1)
    return;
  if (c->num == 1)
  {
    HtsDispPoint(w, (double)c->row[0], (double)c->col[0], rgb, alpha, fr, sr,
                 fc, sc);
  }
  else
  {
    for (i = 1; i < (INT4_8)c->num; i++)
      HtsDispSegment(w, (double)c->row[i - 1], (double)c->col[i - 1],
                     (double)c->row[i], (double)c->col[i], rgb, alpha, fr, sr,
                     fc, sc);
  }
  HtsWinNotify(w);
}

static void HtsDispXldObject(Hproc_handle proc_handle, HtsWindow* w)
{
  INT4_8 i;
  INT4_8 n = HtsDispObjectCount(proc_handle);

  for (i = 0; i < n; i++)
    HtsDispXldObjectAt(proc_handle, w, i);
}

/* disp_rectangle1(WindowHandle, Row1, Column1, Row2, Column2) */
void HtsOpDispRectangle1(Hproc_handle proc_handle)
{
  HtsWindow*    w;
  unsigned char rgb[3];
  unsigned int  alpha;
  double        fr, sr, fc, sc;
  INT4_8        r1, c1, r2, c2;

  if (!HtsDispPrep(proc_handle, &w, rgb, &alpha, &fr, &sr, &fc, &sc))
    return;
  if (!HtsSlotOne(HtsInCtrl(proc_handle, 1), &r1) ||
      !HtsSlotOne(HtsInCtrl(proc_handle, 2), &c1) ||
      !HtsSlotOne(HtsInCtrl(proc_handle, 3), &r2) ||
      !HtsSlotOne(HtsInCtrl(proc_handle, 4), &c2))
  {
    HProcFail(proc_handle, 1302);
    return;
  }
  HtsDispSegment(w, (double)r1, (double)c1, (double)r1, (double)c2, rgb, alpha,
                 fr, sr, fc, sc);
  HtsDispSegment(w, (double)r2, (double)c1, (double)r2, (double)c2, rgb, alpha,
                 fr, sr, fc, sc);
  HtsDispSegment(w, (double)r1, (double)c1, (double)r2, (double)c1, rgb, alpha,
                 fr, sr, fc, sc);
  HtsDispSegment(w, (double)r1, (double)c2, (double)r2, (double)c2, rgb, alpha,
                 fr, sr, fc, sc);
}

/* disp_circle(WindowHandle, Row, Column, Radius) */
void HtsOpDispCircle(Hproc_handle proc_handle)
{
  HtsWindow*    w;
  unsigned char rgb[3];
  unsigned int  alpha;
  double        fr, sr, fc, sc;
  INT4_8        row, col;
  double        radius;
  INT4_8        steps;
  INT4_8        i;

  if (!HtsDispPrep(proc_handle, &w, rgb, &alpha, &fr, &sr, &fc, &sc))
    return;
  if (!HtsSlotOne(HtsInCtrl(proc_handle, 1), &row) ||
      !HtsSlotOne(HtsInCtrl(proc_handle, 2), &col))
  {
    HProcFail(proc_handle, 1302);
    return;
  }
  radius = HtsElemDouble(HtsInCtrl(proc_handle, 3), 0);
  if (radius < 0.0)
  {
    HProcFail(proc_handle, 1303);
    return;
  }
  /* Enough samples that no gap appears at the largest radius this pen can
     produce; a circle is not scan converted, so the count only has to be dense
     enough to look continuous. */
  steps = (INT4_8)(2.0 * 3.14159265358979323846 * radius) + 8;
  if (steps > 20000)
    steps = 20000;
  for (i = 0; i < steps; i++)
  {
    double a = 2.0 * 3.14159265358979323846 * (double)i / (double)steps;

    HtsDispPoint(w, (double)row + radius * sin(a),
                 (double)col + radius * cos(a), rgb, alpha, fr, sr, fc, sc);
  }
}

/* disp_cross(WindowHandle, Row, Column, Size, Angle)
   Two crossed segments of length 2*Size centred on (Row, Column), rotated by
   Angle degrees. */
void HtsOpDispCross(Hproc_handle proc_handle)
{
  HtsWindow*    w;
  unsigned char rgb[3];
  unsigned int  alpha;
  double        fr, sr, fc, sc;
  INT4_8        row, col;
  double        size;
  double        angle;
  double        rad;

  if (!HtsDispPrep(proc_handle, &w, rgb, &alpha, &fr, &sr, &fc, &sc))
    return;
  if (!HtsSlotOne(HtsInCtrl(proc_handle, 1), &row) ||
      !HtsSlotOne(HtsInCtrl(proc_handle, 2), &col))
  {
    HProcFail(proc_handle, 1302);
    return;
  }
  size  = HtsElemDouble(HtsInCtrl(proc_handle, 3), 0);
  angle = HtsElemDouble(HtsInCtrl(proc_handle, 4), 0);
  rad   = angle * 3.14159265358979323846 / 180.0;
  HtsDispSegment(w, (double)row - size * sin(rad),
                 (double)col - size * cos(rad),
                 (double)row + size * sin(rad),
                 (double)col + size * cos(rad), rgb, alpha, fr, sr, fc, sc);
  HtsDispSegment(w, (double)row - size * cos(rad),
                 (double)col + size * sin(rad),
                 (double)row + size * cos(rad),
                 (double)col - size * sin(rad), rgb, alpha, fr, sr, fc, sc);
}

/* disp_arrow(WindowHandle, Row1, Column1, Row2, Column2, Size)
   The shaft plus two barbs at the head; each barb is Size long and 30 degrees
   off the shaft, which is the proportion the shipped drawings use. */
void HtsOpDispArrow(Hproc_handle proc_handle)
{
  HtsWindow*    w;
  unsigned char rgb[3];
  unsigned int  alpha;
  double        fr, sr, fc, sc;
  INT4_8        r1, c1, r2, c2;
  double        size;
  double        dr, dc, len;
  double        ux, uy;
  double        rad = 30.0 * 3.14159265358979323846 / 180.0;

  if (!HtsDispPrep(proc_handle, &w, rgb, &alpha, &fr, &sr, &fc, &sc))
    return;
  if (!HtsSlotOne(HtsInCtrl(proc_handle, 1), &r1) ||
      !HtsSlotOne(HtsInCtrl(proc_handle, 2), &c1) ||
      !HtsSlotOne(HtsInCtrl(proc_handle, 3), &r2) ||
      !HtsSlotOne(HtsInCtrl(proc_handle, 4), &c2))
  {
    HProcFail(proc_handle, 1302);
    return;
  }
  size = HtsElemDouble(HtsInCtrl(proc_handle, 5), 0);
  HtsDispSegment(w, (double)r1, (double)c1, (double)r2, (double)c2, rgb, alpha,
                 fr, sr, fc, sc);
  dr = (double)r2 - (double)r1;
  dc = (double)c2 - (double)c1;
  len = sqrt(dr * dr + dc * dc);
  if (len <= 0.0)
    return;
  ux = dr / len;
  uy = dc / len;
  HtsDispSegment(w, (double)r2, (double)c2,
                 (double)r2 - size * (ux * cos(rad) - uy * sin(rad)),
                 (double)c2 - size * (uy * cos(rad) + ux * sin(rad)), rgb,
                 alpha, fr, sr, fc, sc);
  HtsDispSegment(w, (double)r2, (double)c2,
                 (double)r2 - size * (ux * cos(rad) + uy * sin(rad)),
                 (double)c2 - size * (uy * cos(rad) - ux * sin(rad)), rgb,
                 alpha, fr, sr, fc, sc);
}

typedef struct
{
  int box;
  int shadow;
  unsigned char box_rgb[3];
  unsigned char shadow_rgb[3];
  unsigned char border_rgb[3];
  unsigned int box_alpha;
  unsigned int shadow_alpha;
  unsigned int border_alpha;
  double border_radius;
  double padding;
  double shadow_sigma;
  double shadow_dx;
  double shadow_dy;
  double border_width;
  double rotate_phi;
  double rotate_col;
  double rotate_row;
} HtsTextStyle;

static void HtsTextDefaults(HtsTextStyle* style)
{
  memset(style, 0, sizeof(*style));
  style->box = 1;
  style->shadow = 1;
  style->box_rgb[0] = 252;
  style->box_rgb[1] = 233;
  style->box_rgb[2] = 212;
  style->box_alpha = 255;
  style->shadow_rgb[0] = 242;
  style->shadow_rgb[1] = 141;
  style->shadow_rgb[2] = 38;
  style->shadow_alpha = 255;
  style->border_rgb[0] = style->border_rgb[1] = style->border_rgb[2] = 255;
  style->border_alpha = 255;
  style->border_radius = 2.0;
  style->padding = 0.0;
  style->shadow_sigma = 1.5;
  style->shadow_dx = 2.0;
  style->shadow_dy = 2.0;
}

static void HtsTextParseStyle(Hproc_handle proc_handle, HtsTextStyle* style)
{
  HProcParam* names = HtsInCtrl(proc_handle, 6);
  HProcParam* values = HtsInCtrl(proc_handle, 7);
  INT4_8 count = names != NULL ? names->num : 0;
  INT4_8 i;

  HtsTextDefaults(style);
  for (i = 0; i < count; i++)
  {
    char name[64];
    char value[256];
    double number = HtsElemDouble(values, i);

    HtsSlotText(names, (int)i, name, sizeof name);
    HtsSlotText(values, (int)i, value, sizeof value);
    if (strcmp(name, "box") == 0)
      style->box = strcmp(value, "false") != 0;
    else if (strcmp(name, "shadow") == 0)
      style->shadow = strcmp(value, "false") != 0;
    else if (strcmp(name, "box_color") == 0)
      (void)HtsParseColorAlpha(value, style->box_rgb, &style->box_alpha);
    else if (strcmp(name, "shadow_color") == 0)
      (void)HtsParseColorAlpha(value, style->shadow_rgb, &style->shadow_alpha);
    else if (strcmp(name, "border_color") == 0)
      (void)HtsParseColorAlpha(value, style->border_rgb, &style->border_alpha);
    else if (strcmp(name, "border_radius") == 0)
      style->border_radius = number;
    else if (strcmp(name, "box_padding") == 0)
      style->padding = number;
    else if (strcmp(name, "shadow_sigma") == 0)
      style->shadow_sigma = number;
    else if (strcmp(name, "shadow_dx") == 0)
      style->shadow_dx = number;
    else if (strcmp(name, "shadow_dy") == 0)
      style->shadow_dy = number;
    else if (strcmp(name, "border_width") == 0)
      style->border_width = number;
    else if (strcmp(name, "rotate_phi") == 0)
      style->rotate_phi = number;
    else if (strcmp(name, "rotate_col") == 0)
      style->rotate_col = number;
    else if (strcmp(name, "rotate_row") == 0)
      style->rotate_row = number;
  }
}

static void HtsTextPlot(HtsWindow* w, HtsTextStyle const* style,
                        double x, double y,
                        unsigned char const rgb[3], unsigned int alpha)
{
  if (style->rotate_phi != 0.0)
  {
    double dx = x - style->rotate_col;
    double dy = y - style->rotate_row;
    double sn = sin(style->rotate_phi);
    double cs = cos(style->rotate_phi);

    x = style->rotate_col + dx * cs - dy * sn;
    y = style->rotate_row + dx * sn + dy * cs;
  }
  HtsRasterSet(w, (INT4_8)floor(y + 0.5), (INT4_8)floor(x + 0.5), rgb, alpha);
}

static double HtsTextAreaCoverage(double width, double height, double radius,
                                  double xx, double yy)
{
  double cx;
  double cy;
  int sx;
  int sy;
  int count = 0;

  if (xx < radius && yy < radius)
  {
    cx = radius;
    cy = radius;
  }
  else if (xx >= width - radius && yy < radius)
  {
    cx = width - radius;
    cy = radius;
  }
  else if (xx < radius && yy >= height - radius)
  {
    cx = radius;
    cy = height - radius;
  }
  else if (xx >= width - radius && yy >= height - radius)
  {
    cx = width - radius;
    cy = height - radius;
  }
  else
    return 1.0;
  for (sy = 0; sy < 16; sy++)
    for (sx = 0; sx < 16; sx++)
    {
      double px = xx + (sx + 0.5) / 16.0 - cx;
      double py = yy + (sy + 0.5) / 16.0 - cy;

      count += px * px + py * py <= radius * radius;
    }
  return count / 256.0;
}

static void HtsTextBox(HtsWindow* w, HtsTextStyle const* style,
                       double x, double y, double width, double height,
                       unsigned char const rgb[3], unsigned int alpha,
                       int border)
{
  double radius = style->border_radius;
  double stroke = border ? style->border_width : 0.0;
  double yy;
  double xx;

  if (radius < 0.0) radius = 0.0;
  if (radius * 2.0 > width) radius = width * 0.5;
  if (radius * 2.0 > height) radius = height * 0.5;
  for (yy = y; yy < y + height; yy += 1.0)
    for (xx = x; xx < x + width; xx += 1.0)
    {
      double dx = 0.0;
      double dy = 0.0;
      double coverage;
      unsigned int blend;

      if (!border && style->rotate_phi == 0.0 && x == floor(x) && y == floor(y) &&
          width == floor(width) && height == floor(height))
        coverage = HtsTextAreaCoverage(width, height, radius, xx - x, yy - y);
      else
      {
        if (xx < x + radius) dx = x + radius - xx;
        if (xx >= x + width - radius) dx = xx - (x + width - radius - 1.0);
        if (yy < y + radius) dy = y + radius - yy;
        if (yy >= y + height - radius) dy = yy - (y + height - radius - 1.0);
        coverage = dx * dx + dy * dy <= radius * radius + 1e-9 ? 1.0 : 0.0;
      }
      blend = (unsigned int)(alpha * coverage);
      if (coverage > 0.0 && (!border || xx - x < stroke || x + width - 1.0 - xx < stroke ||
                            yy - y < stroke || y + height - 1.0 - yy < stroke))
      {
        if (style->rotate_phi == 0.0 && HtsRasterEnsure(w))
        {
          int rr = (int)floor(yy + 0.5);
          int cc = (int)floor(xx + 0.5);

          if (rr >= 0 && cc >= 0 && rr < w->height && cc < w->width)
          {
            size_t off = ((size_t)rr * (size_t)w->width + (size_t)cc) * 3u;
            int channel;

            w->plane_dirty = 1;
            if (blend >= 255u)
            {
              w->raster[off] = rgb[0];
              w->raster[off + 1] = rgb[1];
              w->raster[off + 2] = rgb[2];
            }
            else
              for (channel = 0; channel < 3; channel++)
                w->raster[off + channel] =
                    (unsigned char)(((unsigned int)rgb[channel] * blend +
                                     (unsigned int)w->raster[off + channel] *
                                         (255u - blend)) / 255u);
          }
        }
        else
          HtsTextPlot(w, style, xx, yy, rgb, blend);
      }
    }
}

static void HtsTextShadow(HtsWindow* w, HtsTextStyle const* style,
                          double x, double y, double width, double height)
{
  static __declspec(thread) double cached_sigma = -1.0;
  static __declspec(thread) double* weights;
  static __declspec(thread) unsigned char* mask;
  static __declspec(thread) double* temp;
  static __declspec(thread) size_t mask_capacity;
  static __declspec(thread) size_t temp_capacity;
  static __declspec(thread) int cached_extent;
  double sigma = style->shadow_sigma;
  int extent;
  int dx;
  int dy;

  if (sigma <= 0.0)
  {
    HtsTextBox(w, style, x + style->shadow_dx, y + style->shadow_dy,
               width, height, style->shadow_rgb, style->shadow_alpha, 0);
    return;
  }
  extent = (int)ceil(sigma * 2.0);
  if (weights == NULL || cached_sigma != sigma || cached_extent != extent)
  {
    double total = 0.0;
    int side = 2 * extent + 1;
    double* grown = (double*)realloc(weights, (size_t)side * sizeof(double));

    if (grown == NULL)
      return;
    weights = grown;
    cached_sigma = sigma;
    cached_extent = extent;
    for (dx = -extent; dx <= extent; dx++)
    {
      weights[dx + extent] = exp(-0.5 * dx * dx / (sigma * sigma));
      total += weights[dx + extent];
    }
    for (dx = 0; dx < side; dx++)
      weights[dx] /= total;
  }
  if (style->rotate_phi == 0.0 && x == floor(x) && y == floor(y) &&
      width == floor(width) && height == floor(height) &&
      style->shadow_dx == floor(style->shadow_dx) &&
      style->shadow_dy == floor(style->shadow_dy))
  {
    int bw = (int)width;
    int bh = (int)height;
    int sw = bw + 2 * extent;
    int sh = bh + 2 * extent;
    size_t mask_count = (size_t)bw * (size_t)bh;
    size_t temp_count = (size_t)sw * (size_t)sh;

    if (mask_count > mask_capacity)
    {
      unsigned char* grown = (unsigned char*)realloc(mask, mask_count);
      if (grown == NULL)
        return;
      mask = grown;
      mask_capacity = mask_count;
    }
    if (temp_count > temp_capacity)
    {
      double* grown = (double*)realloc(temp, temp_count * sizeof(double));
      if (grown == NULL)
        return;
      temp = grown;
      temp_capacity = temp_count;
    }
    for (dy = 0; dy < bh; dy++)
      for (dx = 0; dx < bw; dx++)
      {
        double rx = 0.0;
        double ry = 0.0;
        double radius = style->border_radius;

        if (radius * 2.0 > width) radius = width * 0.5;
        if (radius * 2.0 > height) radius = height * 0.5;
        if (dx < radius) rx = radius - dx;
        if (dx >= width - radius) rx = dx - (width - radius - 1.0);
        if (dy < radius) ry = radius - dy;
        if (dy >= height - radius) ry = dy - (height - radius - 1.0);
        mask[dy * bw + dx] = rx * rx + ry * ry <= radius * radius + 1e-9;
      }
    for (dy = 0; dy < bh; dy++)
      for (dx = -extent; dx < bw + extent; dx++)
      {
        double sum = 0.0;
        int k;

        for (k = -extent; k <= extent; k++)
          if (dx - k >= 0 && dx - k < bw)
            sum += mask[dy * bw + dx - k] * weights[k + extent];
        temp[(dy + extent) * sw + dx + extent] = sum;
      }
    for (dy = -extent; dy < bh + extent; dy++)
      for (dx = -extent; dx < bw + extent; dx++)
      {
        double coverage = 0.0;
        int k;

        for (k = -extent; k <= extent; k++)
          if (dy - k >= 0 && dy - k < bh)
            coverage += temp[(dy - k + extent) * sw + dx + extent] *
                        weights[k + extent];
        if (coverage > 0.0)
          HtsRasterSet(w, (INT4_8)(y + style->shadow_dy + dy),
                       (INT4_8)(x + style->shadow_dx + dx), style->shadow_rgb,
                       (unsigned int)(style->shadow_alpha * coverage));
      }
    return;
  }
  for (dy = -extent; dy <= extent; dy++)
    for (dx = -extent; dx <= extent; dx++)
      HtsTextBox(w, style, x + style->shadow_dx + dx, y + style->shadow_dy + dy,
                 width, height, style->shadow_rgb,
                 (unsigned int)(style->shadow_alpha * weights[dx + extent] *
                                weights[dy + extent]), 0);
}

static int HtsTextFontHeight(HtsWindow const* w)
{
  char const* end = strrchr(w->font, '-');
  int height = end != NULL ? atoi(end + 1) : 0;

  return height > 0 ? height : 12;
}

static HDC HtsTextDc(HtsWindow* w)
{
  static __declspec(thread) HDC dc;
  static __declspec(thread) HFONT font;
  static __declspec(thread) int font_height;
  int height = HtsTextFontHeight(w);

  if (dc == NULL)
    dc = CreateCompatibleDC(NULL);
  if (font == NULL || font_height != height)
  {
    if (font != NULL)
      DeleteObject(font);
    font = CreateFontA(-height, 0, 0, 0, FW_NORMAL, 0, 0, 0,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, "Arial");
    font_height = height;
  }
  SelectObject(dc, font);
  return dc;
}

static void HtsTextLineSize(HtsWindow* w, char const* text, int* width, int* height)
{
  static __declspec(thread) int cached_font_height;
  static __declspec(thread) int cached_width;
  static __declspec(thread) int cached_height;
  static __declspec(thread) char cached_text[2048];
  HDC dc;
  SIZE size;
  int font_height = HtsTextFontHeight(w);

  if (cached_font_height == font_height && strcmp(cached_text, text) == 0)
  {
    *width = cached_width;
    *height = cached_height;
    return;
  }
  dc = HtsTextDc(w);
  if (!GetTextExtentPoint32A(dc, text, (int)strlen(text), &size))
    size.cx = size.cy = 0;
  *width = size.cx;
  *height = size.cy;
  cached_font_height = font_height;
  cached_width = size.cx;
  cached_height = size.cy;
  snprintf(cached_text, sizeof cached_text, "%s", text);
}

static void HtsTextLine(HtsWindow* w, HtsTextStyle const* style,
                        double x, double y, char const* text,
                        unsigned char const rgb[3], unsigned int alpha)
{
  int width;
  int height;
  BITMAPINFO info;
  static __declspec(thread) void* bits;
  static __declspec(thread) HBITMAP bitmap;
  static __declspec(thread) int bitmap_width;
  static __declspec(thread) int bitmap_height;
  static __declspec(thread) int glyph_font_height;
  static __declspec(thread) char glyph_text[2048];
  HDC dc = HtsTextDc(w);
  HGDIOBJ old_bitmap;
  int row;
  int regenerate;

  HtsTextLineSize(w, text, &width, &height);
  if (width < 1) width = 1;
  if (height < 1) height = 1;
  regenerate = glyph_font_height != HtsTextFontHeight(w) ||
               strcmp(glyph_text, text) != 0;
  if (bitmap == NULL || width > bitmap_width || height > bitmap_height)
  {
    if (bitmap != NULL)
      DeleteObject(bitmap);
    bitmap = NULL;
    bits = NULL;
    memset(&info, 0, sizeof(info));
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, NULL, 0);
    bitmap_width = width;
    bitmap_height = height;
    regenerate = 1;
  }
  if (bitmap == NULL || bits == NULL)
    return;
  old_bitmap = SelectObject(dc, bitmap);
  if (regenerate)
  {
    memset(bits, 0, (size_t)width * (size_t)height * 4u);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    TextOutA(dc, 0, 0, text, (int)strlen(text));
    glyph_font_height = HtsTextFontHeight(w);
    snprintf(glyph_text, sizeof glyph_text, "%s", text);
  }
  if (style->rotate_phi == 0.0 && HtsRasterEnsure(w))
  {
    int base_x = (int)floor(x + 0.5);
    int base_y = (int)floor(y + 0.5);

    w->plane_dirty = 1;
    for (row = 0; row < height; row++)
    {
      int col;
      unsigned char const* src = (unsigned char const*)bits + (size_t)row * (size_t)width * 4u;

      for (col = 0; col < width; col++, src += 4)
      {
        unsigned int coverage = src[0] > src[1] ? src[0] : src[1];
        int rr = base_y + row;
        int cc = base_x + col;

        if (src[2] > coverage) coverage = src[2];
        if (coverage != 0 && rr >= 0 && cc >= 0 &&
            rr < w->height && cc < w->width)
        {
          unsigned int a = coverage * alpha / 255u;
          size_t off = ((size_t)rr * (size_t)w->width + (size_t)cc) * 3u;
          int channel;

          if (a >= 255u)
          {
            w->raster[off] = rgb[0];
            w->raster[off + 1] = rgb[1];
            w->raster[off + 2] = rgb[2];
          }
          else
            for (channel = 0; channel < 3; channel++)
              w->raster[off + channel] =
                  (unsigned char)(((unsigned int)rgb[channel] * a +
                                   (unsigned int)w->raster[off + channel] *
                                       (255u - a)) / 255u);
        }
      }
    }
  }
  else
    for (row = 0; row < height; row++)
    {
      int col;
      unsigned char const* src = (unsigned char const*)bits + (size_t)row * (size_t)width * 4u;

      for (col = 0; col < width; col++, src += 4)
      {
        unsigned int coverage = src[0] > src[1] ? src[0] : src[1];

        if (src[2] > coverage) coverage = src[2];
        if (coverage != 0)
          HtsTextPlot(w, style, x + col, y + row, rgb, coverage * alpha / 255u);
      }
    }
  SelectObject(dc, old_bitmap);
}

void HtsOpDispText(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);
  HProcParam* text = HtsInCtrl(proc_handle, 1);
  HProcParam* colors = HtsInCtrl(proc_handle, 5);
  char coord[16];
  HtsTextStyle style;
  double first_r = 0.0;
  double scale_r = 1.0;
  double first_c = 0.0;
  double scale_c = 1.0;
  double anchor_x = 0.0;
  double anchor_y = 0.0;
  double line_height = 0.0;
  double max_width = 0.0;
  INT4_8 count;
  INT4_8 i;
  char buffer[2048];

  if (w == NULL || text == NULL)
    return;
  HtsSlotText(HtsInCtrl(proc_handle, 2), 0, coord, sizeof coord);
  HtsTextParseStyle(proc_handle, &style);
  if (strcmp(coord, "image") == 0 &&
      (!HtsPartScale(w, true, &first_r, &scale_r) ||
       !HtsPartScale(w, false, &first_c, &scale_c)))
    return;
  count = text->num;
  for (i = 0; i < count; i++)
  {
    char buffer[2048];
    int width;
    int height;

    HtsSlotText(text, (int)i, buffer, sizeof buffer);
    HtsTextLineSize(w, buffer, &width, &height);
    if (width > max_width) max_width = width;
    if (height > line_height) line_height = height;
  }
  if (line_height < 1.0) line_height = HtsTextFontHeight(w);
  anchor_y = HtsElemDouble(HtsInCtrl(proc_handle, 3), 0);
  anchor_x = HtsElemDouble(HtsInCtrl(proc_handle, 4), 0);
  if (HtsElemIsString(HtsInCtrl(proc_handle, 3), 0))
    HtsSlotText(HtsInCtrl(proc_handle, 3), 0, buffer, sizeof buffer);
  else
    buffer[0] = '\0';
  if (strcmp(coord, "image") == 0)
  {
    anchor_y = (anchor_y - first_r) / (scale_r != 0.0 ? scale_r : 1.0);
    anchor_x = (anchor_x - first_c) / (scale_c != 0.0 ? scale_c : 1.0);
  }
  if (strcmp(buffer, "top") == 0)
    anchor_y = 0.0;
  else if (strcmp(buffer, "center") == 0)
    anchor_y = ((double)w->height - count * line_height) * 0.5;
  else if (strcmp(buffer, "bottom") == 0)
    anchor_y = (double)w->height - count * line_height;
  buffer[0] = '\0';
  if (HtsElemIsString(HtsInCtrl(proc_handle, 4), 0))
    HtsSlotText(HtsInCtrl(proc_handle, 4), 0, buffer, sizeof buffer);
  if (strcmp(buffer, "left") == 0)
    anchor_x = 0.0;
  else if (strcmp(buffer, "center") == 0)
    anchor_x = ((double)w->width - max_width) * 0.5;
  else if (strcmp(buffer, "right") == 0)
    anchor_x = (double)w->width - max_width;
  if (style.rotate_col == 0.0 && style.rotate_row == 0.0)
  {
    style.rotate_col = anchor_x;
    style.rotate_row = anchor_y;
  }
  for (i = 0; i < count; i++)
  {
    char color[128];
    unsigned char rgb[3] = {0, 0, 0};
    unsigned int alpha = 255;
    double x = anchor_x - style.padding;
    double y = anchor_y + i * line_height - style.padding;
    double box_width = max_width + 2.0 * style.padding;
    double box_height = line_height + 2.0 * style.padding;

    HtsSlotText(text, (int)i, buffer, sizeof buffer);
    if (colors != NULL && colors->num > 0)
      HtsSlotText(colors, (int)(i < colors->num ? i : colors->num - 1), color,
                  sizeof color);
    else
      color[0] = '\0';
    if (color[0] != '\0')
      (void)HtsParseColorAlpha(color, rgb, &alpha);
    if (style.shadow)
      HtsTextShadow(w, &style, x, y, box_width, box_height);
    if (style.box)
      HtsTextBox(w, &style, x, y, box_width, box_height,
                 style.box_rgb, style.box_alpha, 0);
    if (style.border_width > 0.0)
      HtsTextBox(w, &style, x, y, box_width, box_height,
                 style.border_rgb, style.border_alpha, 1);
    HtsTextLine(w, &style, anchor_x, anchor_y + i * line_height,
                buffer, rgb, alpha);
  }
  HtsWinNotify(w);
}

/* dump_window_image(WindowHandle : : : Image) : hand the raster back as an
   image so a differential test can compare pixels without any encoder. */
/* dump_window_image(WindowHandle : : : Image)
 *
 * The shipped operator answers a three channel byte image holding R, G and B,
 * measured with hrun: count_channels -> 3 and get_grayval -> [r,g,b], with the
 * default background black and the default paint colour white. */
void HtsOpDumpWindowImage(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);
  {
    static int         dbg_initialized;
    static char const* dbg;

    if (!dbg_initialized)
    {
      dbg = getenv("HTS_WIN_DBG");
      dbg_initialized = 1;
    }
    if (dbg != NULL && dbg[0] != '\0')
    {
      FILE* f = fopen(dbg, "a");

      if (f != NULL)
      {
        int k;

        fprintf(f, "dump-window-slots\n");
        for (k = 0; k < 4; k++)
        {
          HProcParam* in  = HtsInCtrl(proc_handle, k);
          HProcParam* out = HtsOutCtrl(proc_handle, k);

          fprintf(f, "  in[%d] num=%d type=%d cap=%d val.p=%p | "
                     "out[%d] num=%d type=%d cap=%d val.p=%p\n", k,
                  in != NULL ? (int)in->num : -1, in != NULL ? in->type : -1,
                  in != NULL ? (int)in->capacity : -1,
                  in != NULL ? in->value.p : NULL, k,
                  out != NULL ? (int)out->num : -1,
                  out != NULL ? out->type : -1,
                  out != NULL ? (int)out->capacity : -1,
                  out != NULL ? out->value.p : NULL);
        }
        fflush(f);
        fclose(f);
      }
    }
  }
  Himage*    chans[3];
  Hrlregion* domain;
  INT4_8     row, col;
  size_t     off;
  int        k;

  if (w == NULL)
    return;
  if (!HtsRasterEnsure(w))
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (k = 0; k < 3; k++)
  {
    chans[k] = HtsImageAlloc(BYTE_IMAGE, (int)w->width, (int)w->height);
    if (chans[k] == NULL)
    {
      while (k-- > 0)
        HtsImageFree(chans[k]);
      HProcFail(proc_handle, H_MSG_FAIL);
      return;
    }
  }
  domain = HtsFullDomainRegion((int)w->width, (int)w->height);
  if (domain == NULL)
  {
    for (k = 0; k < 3; k++)
      HtsImageFree(chans[k]);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }

  for (row = 0; row < w->height; row++)
    for (col = 0; col < w->width; col++)
    {
      size_t pixel = (size_t)row * (size_t)w->width + (size_t)col;

      off = pixel * 3u;
      chans[0]->pixel.b[pixel] = w->raster[off];
      chans[1]->pixel.b[pixel] = w->raster[off + 1];
      chans[2]->pixel.b[pixel] = w->raster[off + 2];
    }

  if (HProcSetOutObjImageChannels(proc_handle, 1, chans, 3, domain) != H_MSG_OK)
  {
    for (k = 0; k < 3; k++)
      HtsImageFree(chans[k]);
    free(domain);
  }
}

/* ---- text ------------------------------------------------------------- */

void HtsOpGetFontExtents(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);
  double     v[4];

  if (w == NULL)
    return;
  v[0] = HTS_FONT_MAX_WIDTH;
  v[1] = HTS_FONT_MAX_HEIGHT;
  v[2] = HTS_FONT_MAX_ASCENT;
  v[3] = HTS_FONT_MAX_DESCENT;
  HtsOutDoubles(proc_handle, 0, &v[0], 1);
  HtsOutDoubles(proc_handle, 1, &v[1], 1);
  HtsOutDoubles(proc_handle, 2, &v[2], 1);
  HtsOutDoubles(proc_handle, 3, &v[3], 1);
}

void HtsOpGetStringExtents(Hproc_handle proc_handle)
{
  HtsWindow*  w = HtsRequireWindow(proc_handle, 0);
  HProcParam* val;
  double      width = 0.0;
  double      height = 0.0;
  double      ascent = HTS_FONT_MAX_WIDTH;
  double      descent = HTS_FONT_MAX_HEIGHT;
  INT4_8      n;
  INT4_8      k;

  if (w == NULL)
    return;
  val = HtsInCtrl(proc_handle, 1);
  n = HtsSlotCount(val);
  for (k = 0; k < n; k++)
  {
    char   buf[512];
    char const* s;
    size_t i;
    size_t len;

    HtsSlotText(val, (int)k, buf, sizeof buf);
    s = buf;
    len = strlen(s);
    for (i = 0; i < len; i++)
    {
      width += HtsCharWidth((unsigned char)s[i]);
      if (s[i] != ' ')
        height = HTS_STRING_HEIGHT;
    }
  }
  HtsOutDoubles(proc_handle, 0, &ascent, 1);
  HtsOutDoubles(proc_handle, 1, &descent, 1);
  HtsOutDoubles(proc_handle, 2, &width, 1);
  HtsOutDoubles(proc_handle, 3, &height, 1);
}

void HtsOpSetTposition(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);
  INT4_8     row, col;

  if (w == NULL)
    return;
  if (!HtsSlotOne(HtsInCtrl(proc_handle, 1), &row) ||
      !HtsSlotOne(HtsInCtrl(proc_handle, 2), &col))
  {
    HProcFail(proc_handle, HTS_ERR_WIN_PARAM_VAL);
    return;
  }
  w->tpos_row = row;
  w->tpos_col = col;
}

void HtsOpWriteString(Hproc_handle proc_handle)
{
  HtsWindow*  w = HtsRequireWindow(proc_handle, 0);
  HProcParam* val;
  INT4_8      n;
  INT4_8      k;

  if (w == NULL)
    return;
  val = HtsInCtrl(proc_handle, 1);
  n = HtsSlotCount(val);
  /* Without a raster surface the only observable effect of write_string is the
     text cursor advancing past the written text. */
  for (k = 0; k < n; k++)
  {
    char   buf[512];
    size_t i;

    HtsSlotText(val, (int)k, buf, sizeof buf);
    for (i = 0; buf[i] != 0; i++)
      w->tpos_col += (INT4_8)(HtsCharWidth((unsigned char)buf[i]) + 0.5);
  }
}

/* flush_buffer(WindowHandle : : ) @2064
 *
 * A buffer window has nothing to flush, so the operator only has to accept the
 * handle; the shipped build answers the same way for 'buffer' windows. */
void HtsOpFlushBuffer(Hproc_handle proc_handle)
{
  (void)HtsRequireWindow(proc_handle, 0);
}
/* ---- global window queries (no window, or a colour lookup) -------------- */

/* set_window_type( : : WindowType : )
 * get_window_attr( : : AttributeName : AttributeValue ) / set_window_attr
 *
 * These are the global half of the window interface: hdevelop calls them while
 * it builds the image window and treats 9055 as "cannot create the window"
 * (measured: with only the per-window operators implemented, HDevelop reports
 * "创建图像窗口失败: Operator is disabled 9055" and HTS_MISSOP_LOG names
 * set_window_type 1173, get_window_attr 1175 and set_window_attr 1176).  The
 * answers below are the documented value sets; nothing here depends on a window
 * that has been opened yet. */



void HtsOpSetWindowType(Hproc_handle proc_handle)
{
  HProcParam* s = HtsInCtrl(proc_handle, 0);
  char        name[64];

  HtsSlotText(s, 0, name, sizeof name);
  if (name[0] != 0)
    snprintf(g_window_type_name, sizeof g_window_type_name, "%s", name);
}

/* set_content_update_callback (opid 2089) ---------------------------------- */

/* HDevelop registers a callback that HtsWinNotify invokes after drawing.
   Zero clears both pointers and disables subsequent notifications. */
void HtsOpSetContentUpdateCallback(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsRequireWindow(proc_handle, 0);

  if (w == NULL)
    return;
  {
    INT4_8 fn  = 0;
    INT4_8 ctx = 0;

    (void)HtsSlotOne(HtsInCtrl(proc_handle, 1), &fn);
    (void)HtsSlotOne(HtsInCtrl(proc_handle, 2), &ctx);
    w->update_fn  = (void*)(intptr_t)fn;
    w->update_ctx = (void*)(intptr_t)ctx;
  }
}

/* get_window_attr / set_window_attr answer the process-wide attributes the
   shipped runtime keeps for the default window type. */
void HtsOpGetWindowAttr(Hproc_handle proc_handle)
{
  HProcParam* s = HtsInCtrl(proc_handle, 0);
  char        name[64];
  char const* v = "";

  HtsSlotText(s, 0, name, sizeof name);
  if (_stricmp(name, "graphics_stack") == 0)
    v = "false";
  else if (_stricmp(name, "graphics_stack_max_element_num") == 0)
    v = "-1";
  else if (_stricmp(name, "graphics_stack_max_memory_size") == 0)
    v = "-1";
  else if (_stricmp(name, "pixel_grid_enable") == 0)
    v = "false";
  else if (_stricmp(name, "pixel_grid_min_resolution") == 0)
    v = "20";
  else if (_stricmp(name, "pixel_grid_color") == 0)
    v = "#696969c0";
  else if (_stricmp(name, "pixel_grid_line_width") == 0)
    v = "1";
  else if (_stricmp(name, "anti_aliasing") == 0)
    v = "true";
  else if (_stricmp(name, "window_type") == 0)
    v = g_window_type_name;
  else if (_stricmp(name, "window_title") == 0)
    v = "default";
  HtsOutStrings(proc_handle, 0, &v, 1);
}

void HtsOpSetWindowAttr(Hproc_handle proc_handle)
{
  /* the attributes are advisory for this tree: accept and ignore */
  (void)proc_handle;
}

/* query_shape( : : : DisplayShape ) -- the documented shape set. */
void HtsOpQueryShape(Hproc_handle proc_handle)
{
  static char const* const shapes[8] = {
      "original", "rectangle1", "rectangle2", "outer_circle",
      "inner_circle", "ellipse", "icon", "convex"};
  HtsOutStrings(proc_handle, 0, shapes, 8);
}

/* query_lut(Window : : : LookUpTable ) -- the documented LUT names. */
void HtsOpQueryLut(Hproc_handle proc_handle)
{
  static char const* const luts[] = {
      "default", "inverse", "sqr", "inv_sqr", "cube", "inv_cube",
      "sqrt", "inv_sqrt", "cubic_root", "inv_cubic_root", "three", "six",
      "twelve", "twenty_four", "color1", "color2", "color3", "color4",
      "rainbow", "temperature", "cyclic_gray", "cyclic_temperature", "hsi",
      "change1", "change2", "change3", "jet", "inverse_jet", "batlow",
      "inverse_batlow"};
  (void)proc_handle;
  HtsOutStrings(proc_handle, 0, luts, (INT4_8)(sizeof luts / sizeof luts[0]));
}

/* query_color(Window : : : Colors ) -- the shipped named-colour list. */
void HtsOpQueryColor(Hproc_handle proc_handle)
{
  static char const* const names[] = {
      "black", "white", "red", "green", "blue", "dim gray", "gray",
      "light gray", "cyan", "magenta", "yellow", "medium slate blue", "coral",
      "slate blue", "spring green", "orange red", "dark olive green", "pink",
      "cadet blue", "goldenrod", "orange", "gold", "forest green",
      "cornflower blue", "navy", "turquoise", "dark slate blue", "light blue",
      "indian red", "violet red", "light steel blue", "medium blue", "khaki",
      "violet", "firebrick", "midnight blue", "sea green", "dark turquoise",
      "orchid", "sienna", "medium orchid", "medium forest green",
      "medium turquoise", "medium violet red", "salmon", "blue violet", "tan",
      "pale green", "sky blue", "medium goldenrod", "plum", "thistle",
      "dark orchid", "maroon", "dark green", "steel blue",
      "medium spring green", "medium sea green", "yellow green",
      "medium aquamarine", "lime green", "aquamarine", "wheat", "green yellow"};
  (void)proc_handle;
  HtsOutStrings(proc_handle, 0, names, (INT4_8)(sizeof names / sizeof names[0]));
}

/* get_rgb(Window : : : Red, Green, Blue ) -- the current drawing colour. */
void HtsOpGetRgb(Hproc_handle proc_handle)
{
  HtsWindow*    w = HtsWindowOf(proc_handle, 0);
  unsigned char rgb[3] = {255, 0, 0};
  INT4_8        v[3];

  if (w != NULL)
    (void)HtsParseColor(w->color, rgb);
  v[0] = rgb[0];
  v[1] = rgb[1];
  v[2] = rgb[2];
  HtsOutLongs(proc_handle, 0, &v[0], 1);
  HtsOutLongs(proc_handle, 1, &v[1], 1);
  HtsOutLongs(proc_handle, 2, &v[2], 1);
}

/* set_rgb(Window : : Red, Green, Blue : ) -- sets the current drawing colour
 * from explicit channel values. */
void HtsOpSetRgb(Hproc_handle proc_handle)
{
  HtsWindow* w = HtsWindowOf(proc_handle, 0);
  INT4_8     r = 0;
  INT4_8     g = 0;
  INT4_8     b = 0;

  if (w == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_WIN_NUMBER);
    return;
  }
  (void)HtsSlotOne(HtsInCtrl(proc_handle, 1), &r);
  (void)HtsSlotOne(HtsInCtrl(proc_handle, 2), &g);
  (void)HtsSlotOne(HtsInCtrl(proc_handle, 3), &b);
  if (r < 0) r = 0;
  if (r > 255) r = 255;
  if (g < 0) g = 0;
  if (g > 255) g = 255;
  if (b < 0) b = 0;
  if (b > 255) b = 255;
  snprintf(w->color, sizeof w->color, "#%02x%02x%02x", (int)r, (int)g, (int)b);
}
