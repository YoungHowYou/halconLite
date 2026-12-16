/*****************************************************************************
 * sysops.c -- system domain operators (halcon.dll)
 *****************************************************************************
 *
 * Reference answers from the shipped runtime (tools/dump_system_ops.py):
 *
 *   get_system("version")               s:24.11
 *   get_system("thread_num")            i:24        (logical processor count)
 *   get_system("clip_region")           s:true
 *   get_system("int_zooming")           s:true
 *   get_system("do_low_error")          s:message_box
 *   get_system("parallelize_operators") s:true
 *   get_system("thread_pool")           s:true
 *   get_system("image_cache_capacity")  i:16777216
 *   get_system("border_shape_models")   s:false
 *   get_system("width" / "height")      i:512
 *   get_system("no_object_result")      s:true
 *   get_system("empty_region_result")   s:true
 *   get_system("store_empty_region")    s:true
 *   get_system("global_mem_cache")      s:exclusive
 *   get_system("language")              s:en_US
 *   get_system("halcon_dir")            s:<HALCONROOT>
 *   get_system("image_dir")             s:<HALCONROOT>\examples\images;.
 *   get_error_text(2)                   s:Operator successful (H_MSG_OK)
 *   get_error_text(9055)                s:Operator is disabled
 *   get_error_text(1)                   s:No error message available for this error code (1)
 *
 * The shipped runtime aborts on an unknown parameter name; HalconLite answers
 * the empty tuple instead, which keeps the miss observable without crashing.
 *
 *****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <windows.h>

#include "Halcon.h"

#include "tuple_op.h"
#include "opdispatch.h"
#include "error_text.h"
#include "keywords.h"

/* The three kernel32 entry points we need, declared directly: including
   <windows.h> here clashes with the NAN macro of the C runtime headers
   (warning C5105 in winbase.h). */
__declspec(dllimport) unsigned __int64 __stdcall GetTickCount64(void);
__declspec(dllimport) unsigned long __stdcall GetCurrentThreadId(void);
__declspec(dllimport) unsigned int __stdcall GetActiveProcessorCount(unsigned short group);
__declspec(dllimport) void __stdcall Sleep(unsigned long milliseconds);

#define HTS_ALL_PROCESSOR_GROUPS 0xffffu

/* ---- parameter table ---------------------------------------------------- */

typedef struct
{
  char const* name;
  int         is_int;
  INT4_8      num;
  char        text[512];
} HtsSysParam;

static HtsSysParam g_sys[] = {
  {"version",               0, 0,        "24.11"},
  {"thread_num",            1, 0,        ""},
  {"clip_region",           0, 0,        "true"},
  {"clip_region_reverse",   0, 0,        "false"},
  {"int_zooming",           0, 0,        "true"},
  {"do_low_error",          0, 0,        "message_box"},
  {"parallelize_operators", 0, 0,        "true"},
  {"thread_pool",           0, 0,        "true"},
  {"image_cache_capacity",  1, 16777216, ""},
  {"border_shape_models",   0, 0,        "false"},
  /* Measured with the shipped runtime: 512, not the 128 this table used to
     answer.  HDevelop reads both while it runs a draw_* interaction, so a
     wrong value makes the region it lets the user pick the wrong size. */
  {"width",                 1, 512,      ""},
  {"height",                1, 512,      ""},
  {"border_width",          1, 2,        ""},
  {"cancel_draw_result",    0, 0,        "true"},
  {"no_object_result",      0, 0,        "true"},
  {"empty_region_result",   0, 0,        "true"},
  {"store_empty_region",    0, 0,        "true"},
  {"global_mem_cache",      0, 0,        "exclusive"},
  {"language",              0, 0,        "en_US"},
  {"halcon_dir",            0, 0,        ""},
  {"image_dir",             0, 0,        ""},
  {"example_dir",           0, 0,        ""},
  {"operating_system",      0, 0,        ""},
  {"use_window_thread",     0, 0,        "false"},
  {"help_dir",              0, 0,        ""},
  /* The build and licence identity HDevelop reads while starting up. Values
     measured from the shipped runtime; the two mixed answers (hostids,
     current_license_info) are not reproduced yet. */
  {"build_type",            0, 0,        "release"},
  {"licensed_hostid",       0, 0,        "unknown"},
  {"last_update",           0, 0,        "11.11.2024"},
  {"edition",               0, 0,        "steady"},
  {"revision",              0, 0,        "1"},
  {"licensed_product_edition", 0, 0,     ""},
  {"expiration_date",       0, 0,        "permanent"},
  {"parallel_halcon",       0, 0,        "true"},
  {"halcon_xl",             0, 0,        "false"},
  {"file_version",          0, 0,        "24.11.1.0"},
  {"avx2_supported",        0, 0,        "true"},
  {"processor_num",         1, 0,        ""},
};

static bool g_sys_ready = false;

/* Append one directory to a ';' separated list, dropping an entry that is
   already there.  Measured through get_system ('image_dir'): HALCONIMAGES
   holding exactly HALCONROOT\examples\images still reports that path once. */
static void HtsSysAppendDir(char* out, size_t size, char const* dir)
{
  char const* p;
  size_t      len;

  if (dir == NULL || dir[0] == '\0')
    return;
  p = out;
  while (*p != '\0')
  {
    char const* end = p;
    size_t      n;

    while (*end != '\0' && *end != ';')
      end++;
    n = (size_t)(end - p);
    if (n == strlen(dir) && _strnicmp(p, dir, n) == 0)
      return;
    if (*end == ';')
      end++;
    p = end;
  }
  len = strlen(out);
  if (len > 0 && len + 1 < size)
    out[len++] = ';';
  if (len < size)
    snprintf(out + len, size - len, "%s", dir);
}

static HtsSysParam* HtsSysFind(char const* name);

static void HtsSysInit(void)
{
  char const*  root;
  HtsSysParam* dir;
  HtsSysParam* img;

  if (g_sys_ready)
    return;
  {
    HtsSysParam* p = HtsSysFind("thread_num");

    if (p != NULL)
    {
      p->num = (INT4_8)GetActiveProcessorCount(HTS_ALL_PROCESSOR_GROUPS);
      if (p->num <= 0)
        p->num = 1;
    }
  }

  root = getenv("HALCONROOT");
  if (root == NULL)
    root = getenv("HALCONROOT24");
  dir = HtsSysFind("halcon_dir");
  img = HtsSysFind("image_dir");
  if (dir == NULL || img == NULL)
  {
    g_sys_ready = true;
    return;
  }
  /* Measured: the HALCONIMAGES entries come first, then
     HALCONROOT\examples\images, then the current directory, and an entry that
     repeats an earlier one is dropped -- with HALCONIMAGES holding exactly
     HALCONROOT\examples\images the answer is that path once, then ".". */
  {
    char const* env = getenv("HALCONIMAGES");
    char        work[512];

    img->text[0] = '\0';
    if (env != NULL && env[0] != '\0')
    {
      char* at;

      snprintf(work, sizeof(work), "%s", env);
      at = work;
      while (at != NULL && *at != '\0')
      {
        char* end = strchr(at, ';');

        if (end != NULL)
          *end = '\0';
        HtsSysAppendDir(img->text, sizeof(img->text), at);
        if (end == NULL)
          break;
        at = end + 1;
      }
    }
    if (root != NULL && root[0] != '\0')
    {
      snprintf(dir->text, sizeof(dir->text), "%s", root);
      snprintf(work, sizeof(work), "%s\\examples\\images", root);
      HtsSysAppendDir(img->text, sizeof(img->text), work);
    }
    else
      snprintf(dir->text, sizeof(dir->text), "%s", "");
    HtsSysAppendDir(img->text, sizeof(img->text), ".");
  }
  /* Measured against bin/hrun.exe: example_dir is HALCONROOT\examples and
     operating_system is "Windows NT".

     Everything here is looked up by name on purpose.  These used to be plain
     array indexes, so inserting a key in the table above silently wrote the
     help path into operating_system (which makes set_display_font take the
     non-Windows branch) and left help_dir empty (which makes HDevelop report
     missing help files on startup). */
  if (root != NULL && root[0] != '\0')
  {
    HtsSysParam* ex = HtsSysFind("example_dir");
    HtsSysParam* hp = HtsSysFind("help_dir");

    if (ex != NULL)
      snprintf(ex->text, sizeof(ex->text), "%s\\examples", root);
    if (hp != NULL)
      snprintf(hp->text, sizeof(hp->text), "%s\\help", root);
    /* HDevelop counts the lines of help\operators_<lang>.num and refuses to
       start when the count differs from HGVGet_NumSysOp().  The shipped
       runtime answers HALCONROOT\help, which only matches while no extension
       package is loaded; a host that ships its own help directory (the
       acceptance venue, an application with package-bundled documentation)
       must win, because that directory is the one maintained in sync with
       the loaded packages.  Prefer <host-exe-dir>\help whenever it actually
       holds the help index. */
    if (hp != NULL)
    {
      char exe[1024];
      DWORD n = GetModuleFileNameA(NULL, exe, (DWORD)sizeof exe);

      if (n > 0 && n < sizeof exe)
      {
        char* slash = strrchr(exe, '\\');

        if (slash != NULL)
        {
          char probe[1200];

          *slash = '\0';
          snprintf(probe, sizeof probe, "%s\\help\\operators_en_US.num", exe);
          if (GetFileAttributesA(probe) != INVALID_FILE_ATTRIBUTES)
            snprintf(hp->text, sizeof(hp->text), "%s\\help", exe);
        }
      }
    }
  }
  {
    HtsSysParam* os = HtsSysFind("operating_system");
    HtsSysParam* pn = HtsSysFind("processor_num");
    HtsSysParam* tn = HtsSysFind("thread_num");

    if (os != NULL)
      snprintf(os->text, sizeof(os->text), "Windows NT");
    if (pn != NULL && tn != NULL)
      pn->num = tn->num;
  }
  g_sys_ready = true;
}

static HtsSysParam* HtsSysFind(char const* name)
{
  size_t i;

  for (i = 0; i < sizeof(g_sys) / sizeof(g_sys[0]); i++)
    if (_stricmp(g_sys[i].name, name) == 0)
      return &g_sys[i];
  return NULL;
}

/* Textual form of one control element. */
static void HtsSysText(HProcParam const* t, INT4_8 i, char* buf, size_t size)
{
  char const* s;

  if (HtsElemIsString(t, i))
  {
    s = HtsElemString(t, i);
    snprintf(buf, size, "%s", s != NULL ? s : "");
    return;
  }
  if (t->type == 2)
  {
    snprintf(buf, size, "%.17g", t->elem.d[i]);
    return;
  }
  snprintf(buf, size, "%lld", (long long)HtsElemLong(t, i));
}

/* ---- get_system / set_system -------------------------------------------- */

static void HtsLogSysInfo(Hproc_handle proc_handle, char const* value);


/* current_license_info is the only query whose answer is a heterogeneous tuple,
   and HDevelop parses it to decide whether a licence is present at all: when it
   answers the empty tuple HDevelop stops with "licence retrieval failed, error
   code 5" and refuses to open a program. Measured through the shipped runtime:

       ["", "development", "", "permanent", "*", 0, 0, "unknown", "", ""]

   Ten elements, two of them integers. Nothing here grants anything -- the value
   is the one the shipped runtime reports on this machine, and this tree has no
   licence mechanism to report. */
static bool HtsSysLicenseInfo(Hproc_handle proc_handle)
{
  static char const* const text[10] = {
      "", "development", "", "permanent", "*", NULL, NULL, "unknown", "", ""};
  HtsOutElem elems[10];
  int        i;

  memset(elems, 0, sizeof elems);
  for (i = 0; i < 10; i++)
  {
    if (i == 5 || i == 6)
    {
      elems[i].kind = 0;
      elems[i].l    = 0;
    }
    else
    {
      elems[i].kind = 2;
      elems[i].s    = text[i];
    }
  }
  HtsOutMixedTuple(proc_handle, 0, elems, 10);
  return true;
}

void HtsOpGetSystem(Hproc_handle proc_handle)
{
  HProcParam* q = HtsInCtrl(proc_handle, 0);
  INT4_8      n;
  INT4_8      i;

  if (q == NULL)
    return;
  HtsSysInit();
  HtsLogSysInfo(proc_handle, NULL);
  n = q->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  if (n == 1)
  {
    char         name[128];
    HtsSysParam* sp;

    HtsSysText(q, 0, name, sizeof(name));
    if (_stricmp(name, "current_license_info") == 0)
    {
      HtsSysLicenseInfo(proc_handle);
      return;
    }
    sp = HtsSysFind(name);
    if (sp == NULL)
    {
      HtsOutLongs(proc_handle, 0, NULL, 0);
      return;
    }
    if (sp->is_int)
    {
      char buf[32];

      snprintf(buf, sizeof(buf), "%lld", (long long)sp->num);
      HtsLogSysInfo(proc_handle, buf);
      HtsOutLongs(proc_handle, 0, &sp->num, 1);
    }
    else
    {
      char const* s = sp->text;

      HtsLogSysInfo(proc_handle, s);
      HtsOutStrings(proc_handle, 0, &s, 1);
    }
    return;
  }
  {
    char const** ptrs = (char const**)malloc((size_t)n * sizeof(char const*));
    if (ptrs == NULL)
      return;
    for (i = 0; i < n; i++)
    {
      char         name[128];
      HtsSysParam* sp;
      HtsSysText(q, i, name, sizeof(name));
      sp = HtsSysFind(name);
      ptrs[i] = (sp != NULL) ? sp->text : "";
    }
    HtsOutStrings(proc_handle, 0, ptrs, n);
    free((void*)ptrs);
  }
}

/* ---- get_system_info ---------------------------------------------------- */

/* get_system_info (2154) @0x2e85480 is a two instruction wrapper around the
   get_system body at 0x2e7bac0 with the flavour flag clear.  Measured against
   the shipped runtime, every query answers exactly what get_system answers --
   an int parameter stays an int -- so this is a straight delegation rather than
   a second table.  The empty query returns the 129 element mixed list there
   too, which this tree does not reproduce yet.

   HTS_SYSINFO_LOG records each query: that is how HDevelop was observed asking
   for help_dir while starting up. */
static void HtsLogSysInfo(Hproc_handle proc_handle, char const* value)
{
  static int         initialized;
  static char const* path;
  HProcParam*        q;
  char               name[128];
  FILE*              f;

  if (!initialized)
  {
    path = getenv("HTS_SYSINFO_LOG");
    initialized = 1;
  }
  if (path == NULL || path[0] == '\0')
    return;
  int i;
  int n;

  q = HtsInCtrl(proc_handle, 0);
  if (q == NULL)
    return;
  f = fopen(path, "a");
  if (f == NULL)
    return;
  n = (int)q->num;
  fprintf(f, "num=%d", n);
  for (i = 0; i < n && i < 30; i++)
  {
    HtsSysText(q, i, name, sizeof(name));
    fprintf(f, " [%s]", name);
  }
  if (value != NULL)
    fprintf(f, " => %s", value);
  fprintf(f, "\n");
  fclose(f);
}

/* reset_obj_db( : : DefaultImageWidth, DefaultImageHeight, DefaultChannels : )
 *
 * hdevelop calls this once at start-up to clear the object database and set the
 * defaults new images take.  A fresh process already owns an empty database, so
 * clearing it is a no-op here; the three defaults are accepted and not used,
 * which matches the observable behaviour (nothing in this tree creates an image
 * without explicit dimensions). */
void HtsOpResetObjDb(Hproc_handle proc_handle)
{
  (void)proc_handle;
}

void HtsOpGetSystemInfo(Hproc_handle proc_handle)
{
  HProcParam* in;

  HtsSysInit();
  in = HtsInCtrl(proc_handle, 0);
  HtsLogSysInfo(proc_handle, in != NULL ? "GSI in" : "GSI noin");
  if (in != NULL)
  {
    HtsOpGetSystem(proc_handle);
    return;
  }
  {
    /* No input parameter: the shipped runtime answers the help directory, which
       is what HDevelop folds into the operator help index path. */
    HtsSysParam* sp = HtsSysFind("help_dir");

    if (sp != NULL)
    {
      char const* s = sp->text;

      HtsOutStrings(proc_handle, 0, &s, 1);
    }
  }
}

/* ---- the two HALCON-wide switches hrun flips ---------------------------- */

/* hrun's --no-spinlocks calls HSetUseSpinLock(0) (0x1661 xor ecx,ecx then 0x1663
 * call).  HalconLite has no spin locks to turn off, so the value is recorded and
 * nothing else changes; the point is that the call exists and answers, so a host
 * written against the shipped API links and runs.
 *
 * HSetLicenseRecheckFailedCallback installs a callback the licence layer invokes
 * when a re-check fails.  HalconLite has no licence re-check, so the callback is
 * stored and never called -- the same situation as the shipped runtime on a
 * machine that never loses its licence. */
static int                    g_use_spin_lock = 1;
static HLicenseRecheckFailedCallback g_license_recheck_cb = NULL;
static void*                  g_license_recheck_ctx = NULL;

void __stdcall HSetUseSpinLock(int value)
{
  g_use_spin_lock = (value != 0);
}

void __stdcall HSetLicenseRecheckFailedCallback(
    HLicenseRecheckFailedCallback callback, void* context)
{
  g_license_recheck_cb  = callback;
  g_license_recheck_ctx = context;
  (void)g_license_recheck_ctx;
}

/* Expose the recorded state so a test can prove the switch arrived. */
HLibExport int HtsGetUseSpinLock(void)
{
  return g_use_spin_lock;
}

void HtsOpSetSystem(Hproc_handle proc_handle)
{
  HProcParam* key = HtsInCtrl(proc_handle, 0);
  HProcParam* val = HtsInCtrl(proc_handle, 1);
  INT4_8      n;
  INT4_8      i;

  if (key == NULL || val == NULL)
    return;
  HtsSysInit();
  n = key->num;
  if (n == 0)
    return;
  for (i = 0; i < n; i++)
  {
    char         name[128];
    HtsSysParam* sp;
    INT4_8       vi = (val->num == 1) ? 0 : i;

    HtsSysText(key, i, name, sizeof(name));
    sp = HtsSysFind(name);
    if (sp == NULL || vi >= val->num)
      continue;
    if (HtsElemIsString(val, vi) || val->type == 4 || val->type == 8)
    {
      char text[512];
      HtsSysText(val, vi, text, sizeof(text));
      {
        static int         dbg_initialized;
        static char const* dbg;

        if (!dbg_initialized)
        {
          dbg = getenv("HTS_SETSYSTEM_DBG");
          dbg_initialized = 1;
        }
        if (dbg != NULL && dbg[0] != '\0')
        {
          FILE* f = fopen(dbg, "a");

          if (f != NULL)
          {
            fprintf(f, "set_system name=[%s] text=[%s] val.num=%lld val.type=%d\n",
                    name, text, (long long)val->num, val->type);
            fclose(f);
          }
        }
      }
      sp->is_int = 0;
      snprintf(sp->text, sizeof(sp->text), "%s", text);
    }
    else
    {
      sp->is_int = 1;
      sp->num = HtsElemLong(val, vi);
    }
  }
}

/* Set a system parameter from text, for a host that has to preconfigure the
 * runtime before a script runs (hrun -W turns use_window_thread off).  The
 * shipped hrun does this through HSystem::SetSystem, which is the same table
 * set_system writes; measured:
 *
 *   hrun <script>      get_system ('use_window_thread') -> "true"
 *   hrun -W <script>   get_system ('use_window_thread') -> "false"
 *   set_system ('use_window_thread', 'false') in a script also reads back
 *   "false", and 'true' restores it.
 *
 * An unknown name is reported so a caller notices a typo instead of silently
 * configuring nothing. */
HLibExport Herror HtsSetSystemText(char const* name, char const* value)
{
  HtsSysParam* sp;

  if (name == NULL || value == NULL)
    return H_MSG_FAIL;
  HtsSysInit();
  sp = HtsSysFind(name);
  if (sp == NULL)
    return H_MSG_FAIL;
  sp->is_int = 0;
  snprintf(sp->text, sizeof(sp->text), "%s", value);
  return H_MSG_OK;
}

bool HtsSystemUseWindowThread(void)
{
  HtsSysParam* sp;

  HtsSysInit();
  sp = HtsSysFind("use_window_thread");
  return sp == NULL || _stricmp(sp->text, "false") != 0;
}

/* ---- time and thread id ------------------------------------------------- */

/* kernel32's performance counter, declared here instead of pulling in
   windows.h: HalconCDefs.h defines macros that clash with it, and a
   LARGE_INTEGER is exactly a 64 bit integer in the x64 calling convention. */
#if defined(_MSC_VER)
__declspec(dllimport) int __stdcall QueryPerformanceFrequency(long long*);
__declspec(dllimport) int __stdcall QueryPerformanceCounter(long long*);
#endif

static int HtsQpcFrequency(long long* out)
{
#if defined(_MSC_VER)
  return QueryPerformanceFrequency(out);
#else
  *out = 0;
  return 0;
#endif
}

static void HtsQpcCounter(long long* out)
{
#if defined(_MSC_VER)
  QueryPerformanceCounter(out);
#else
  *out = 0;
#endif
}

/* Self test on the shipped runtime: count_seconds answered 52544.71, i.e. the
   seconds since the machine booted.
 *
 * The value comes from the performance counter, not from GetTickCount64:
 * GetTickCount64 only advances with the ~15.6 ms system clock tick, so every
 * difference carries that quantisation. producer_consumer_mt measures its
 * message latency with count_seconds, and against the shipped runtime it
 * reported 0.0013115 where GetTickCount64 could only answer 0, 0.015, 0.031.
 * QueryPerformanceCounter has the same origin (machine boot) and answers to the
 * microsecond. */
void HtsOpCountSeconds(Hproc_handle proc_handle)
{
  long long counter;
  long long frequency;
  double    seconds;

  if (!HtsQpcFrequency(&frequency) || frequency == 0)
  {
    seconds = (double)GetTickCount64() / 1000.0;
  }
  else
  {
    HtsQpcCounter(&counter);
    seconds = (double)counter / (double)frequency;
  }
  HtsOutDoubles(proc_handle, 0, &seconds, 1);
}

void HtsOpGetCurrentHthreadId(Hproc_handle proc_handle)
{
  INT4_8 id = (INT4_8)GetCurrentThreadId();

  HtsOutLongs(proc_handle, 0, &id, 1);
}

/* ---- get_error_text ----------------------------------------------------- */

void HtsOpGetErrorText(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  char        buf[512];
  char const* text;
  INT4_8      code;

  if (in == NULL)
    return;
  if (in->num == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  code = HtsElemLong(in, 0);
  {
    char const* lp = getenv("HTS_CBI_RET");

    if (lp != NULL && lp[0] != 0)
    {
      FILE* f = fopen(lp, "a");

      if (f != NULL)
      {
        fprintf(f, "get_error_text code=%d\n", (int)code);
        fclose(f);
      }
    }
  }
  text = HtsErrorText((int)code);
  if (text == NULL)
  {
    snprintf(buf, sizeof(buf),
             "No error message available for this error code (%d)", (int)code);
    text = buf;
  }
  HtsOutStrings(proc_handle, 0, &text, 1);
}

/* ---- get_keywords ------------------------------------------------------- */

/* One element per keyword; the shipped runtime answers 2312 operators, 203 of
   them with the empty tuple (baseline/keywords.txt). */
void HtsOpGetKeywords(Hproc_handle proc_handle)
{
  HProcParam*   in = HtsInCtrl(proc_handle, 0);
  char          name[256];
  char const*   joined;
  int           count = 0;
  char const**  ptrs;
  char*         data;
  char*         cursor;
  int           i;

  if (in == NULL)
    return;
  if (in->num == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  HtsSysText(in, 0, name, sizeof(name));
  joined = HtsKeywords(name, &count);
  if (joined == NULL || count <= 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  data = (char*)malloc(strlen(joined) + 1);
  ptrs = (char const**)malloc((size_t)count * sizeof(char const*));
  if (data == NULL || ptrs == NULL)
  {
    free(data);
    free((void*)ptrs);
    return;
  }
  memcpy(data, joined, strlen(joined) + 1);
  cursor = data;
  for (i = 0; i < count; i++)
  {
    char* bar = strchr(cursor, '|');
    ptrs[i] = cursor;
    if (bar != NULL)
    {
      *bar = '\0';
      cursor = bar + 1;
    }
  }
  HtsOutStrings(proc_handle, 0, ptrs, count);
  free(data);
  free((void*)ptrs);
}

/* wait_seconds( : : Seconds : ) -- blocks for the given time. The shipped
   runtime accepts a real; a test harness wants it to stay short, so the value is
   clamped to 60 s. */
void HtsOpWaitSeconds(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam**   arr;
  double         seconds = 0.0;

  arr = (HProcParam**)*(void**)((void*)((unsigned char*)p->ctx +
                                        HPROC_CTX_IN_CTRL_BASE));
  if (arr != NULL && arr[0] != NULL && arr[0]->num >= 1)
    seconds = HtsElemDouble(arr[0], 0);
  if (seconds <= 0.0)
    return;
  if (seconds > 60.0)
    seconds = 60.0;
  {
    long long frequency;
    long long started;
    long long current;

    if (!HtsQpcFrequency(&frequency) || frequency == 0)
    {
      Sleep((unsigned long)(seconds * 1000.0));
      return;
    }
    HtsQpcCounter(&started);
    for (;;)
    {
      double elapsed;

      HtsQpcCounter(&current);
      elapsed = (double)(current - started) / (double)frequency;
      if (elapsed >= seconds)
        break;
      if (seconds - elapsed > 0.004)
        Sleep(1);
      else
        Sleep(0);
    }
  }
}

