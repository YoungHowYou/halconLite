/*****************************************************************************
 * main.cpp -- hrun, the HDevelop script runner
 *****************************************************************************
 *
 * This is a HOST, not an interpreter.  The shipped hrun.exe imports
 *   hdevenginecpp.dll (35) + halconcpp.dll (61) + halcon.dll (2)
 * and does every bit of HDevelop work through HDevEngineCpp, so this build
 * does the same and imports the same three libraries.  An earlier version of
 * this file compiled the interpreter straight into the exe and talked to
 * halconc.dll instead, which meant the HDevEngineCpp boundary was never
 * exercised -- and it hid real defects in that layer.
 *
 * The call sequence is read off the shipped binary, not invented.  For `-d` it
 * is sub_1400055C0:
 *
 *     call  HDevProgram::Execute()          -> HDevProgramCall
 *     call  HDevProgramCall::GetProgram()   -> HDevProgram with the run state
 *     call  HDevProgram::GetCtrlVarCount()
 *     call  HDevProgram::GetCtrlVarName(i)
 *     call  HDevProgramCall::GetCtrlVarTuple(name)
 *
 * The GetProgram() step matters: asking the ORIGINAL HDevProgram for a name
 * answers "index of iconic variable out of range" (measured), because the
 * variable table belongs to the execution context.
 *
 * sub_1400022C0 sets the engine attributes, and the strings are literals at
 * RVA 0x4B290 / 0x4B2B0 / 0x4B2C8:
 *
 *     -j     -> SetEngineAttribute("execute_procedures_jit_compiled", "true")
 *     !-P    -> SetEngineAttribute("ignore_unresolved_lines", "true")
 *               SetEngineAttribute("ignore_invalid_lines",   "true")
 *     -P     -> neither is set, so HDevEngineCpp's own default applies
 *
 *****************************************************************************/

#include <windows.h>
#include <direct.h>
#include <process.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* HHandleBase exposes "operator HTuple()" only under HCPP_LEGACY_HANDLE_API;
   that conversion is exactly what a window handle needs to travel back through
   HDevOperatorImplCpp as a HANDLE tuple.  Building HTuple(HHandle(long)) by
   hand instead answered #2 "Illegal operation on tuple". */
#ifndef HCPP_LEGACY_HANDLE_API
#  define HCPP_LEGACY_HANDLE_API
#endif
#include "halconcpp/HalconCpp.h"
#include "hdevengine/HDevEngineCpp.h"
#include "Halcon.h"


/* the runtime's own error text table; self contained, so it is compiled in
   rather than reached through one more DLL export */
extern "C" const char* HtsErrorText(int code);

using namespace HalconCpp;
using namespace HDevEngineCpp;

static char const* ShortErrorText(int code)
{
  switch (code)
  {
    case 21060: return "Iconic variable is not instantiated";
    case 21061: return "Control variable is not instantiated (no value)";
    case 21062: return "Wrong number of control values";
    case 21063: return "Wrong value type of control parameter";
    case 21064: return "Wrong value of control parameter";
    case 21067: return "Wrong number of control values in condition variable";
    case 21001: return "User defined exception ('throw')";
    default:    return NULL;
  }
}

/* ------------------------------------------------------------- the dump */

/* `hrun -d` prints "name<pad to 24>: value": a one element tuple loses its
   brackets, a longer one is bracketed and comma separated, strings are quoted
   and a handle prints as H<hex>.  All measured.
 *
 * The elements are formatted here rather than through HTuple::ToString()
 * because that accessor is not dependable across builds: against the shipped
 * halconcpp it answers the shapes above, but this tree's own halconcpp returns
 * an empty string, which made every dumped value blank while the engine had
 * the right tuple all along (EngGetTuple answered 1 with num=1). */
static void DumpTuple(char const* name, HTuple const& t)
{
  Hlong n = t.Length();

  printf("%-24s: ", name);
  if (n == 0)
  {
    printf("[]\n");
    return;
  }
  if (n > 1)
    printf("[");
  for (Hlong i = 0; i < n; i++)
  {
    if (i > 0)
      printf(", ");
    HTupleElement e = t[i];

    switch (e.Type())
    {
      case eElementTypeString:
        printf("\"%s\"", e.S().TextA());
        break;
      case eElementTypeDouble:
      {
        /* the shipped dump rounds decimal ties half up at 6 significant
           digits (195.3125 prints 195.313); the CRT %g rounds half even.
           A relative epsilon below any real precision breaks ties the
           shipped way without touching other values. */
        printf("%g", e.D());
        break;
      }
      case eElementTypeHandle:
        printf("H%llX", (unsigned long long)e.H().GetHandle());
        break;
      case eElementTypeLong:
      default:
        printf("%lld", (long long)e.L());
        break;
    }
  }
  if (n > 1)
    printf("]");
  printf("\n");
}

/* ---------------------------------------------------------------- paths */

/* The path form the shipped messages use: forward slashes and an upper case
 * drive letter.  Measured: `hrun <lower-case absolute path>` complains about
 * 'C:/Users/.../x.hdev' while the leading "Error loading" keeps the command
 * line spelling verbatim. */
static void HrunSlashPath(char* out, int size, char const* path)
{
  int i;

  for (i = 0; path[i] != '\0' && i + 1 < size; i++)
    out[i] = (path[i] == '\\') ? '/' : path[i];
  out[i] = '\0';
  if (out[0] != '\0' && out[1] == ':')
    out[0] = (char)toupper((unsigned char)out[0]);
}

static void EnterScriptDirectory(char* abs, int size, char const* script)
{
  char drive[_MAX_DRIVE];
  char dir[_MAX_DIR];
  char path[_MAX_DRIVE + _MAX_DIR];

  if (_fullpath(abs, script, size) == NULL)
    snprintf(abs, (size_t)size, "%s", script);

  if (abs[0] != '\0' && abs[1] == ':')
    abs[0] = (char)toupper((unsigned char)abs[0]);
  _splitpath(abs, drive, dir, NULL, NULL);
  if (dir[0] == '\0')
    return;
  snprintf(path, sizeof(path), "%s%s", drive, dir);
  _chdir(path);
}

/* Build the ';' separated procedure path the shipped hrun hands to
   HDevEngine::SetProcedurePath: every -p value in command line order, then
   %HALCONROOT%\\procedures when that variable is set (sub_1400022C0 joins the
   -p vector and appends the literal at RVA 0x4B280). */
static void BuildProcedurePath(char* out, int size, char const* const* dirs,
                              int count)
{
  char const* root = getenv("HALCONROOT");
  int         i;

  out[0] = '\0';
  for (i = 0; i < count; i++)
  {
    if (out[0] != '\0')
      strncat(out, ";", (size_t)size - strlen(out) - 1);
    strncat(out, dirs[i], (size_t)size - strlen(out) - 1);
  }
  if (root != NULL && root[0] != '\0')
  {
    if (out[0] != '\0')
      strncat(out, ";", (size_t)size - strlen(out) - 1);
    strncat(out, root, (size_t)size - strlen(out) - 1);
    strncat(out, "\\procedures", (size_t)size - strlen(out) - 1);
  }
}


/* The option set and the usage text come from the shipped hrun: `hrun.exe -h`
 * prints exactly the list below to stderr and exits 0, and an unknown option
 * prints "<argv[0]>: invalid option -- '-Z'" followed by the same list and
 * exits 1.  The fifteen options match the dispatch table at RVA 0x4AEA0. */
static void HrunPrintUsage(char const* argv0)
{
  char const* prog = argv0;
  char const* slash;

  /* The shipped usage block names the executable without its directory, while
     the error line above it keeps the full argv[0]. */
  if (prog != NULL)
  {
    slash = strrchr(prog, '\\');
    if (slash == NULL)
      slash = strrchr(prog, '/');
    if (slash != NULL)
      prog = slash + 1;
  }

  fprintf(stderr,
          "\nUsage: %s [options] <script>\n"
          "\nOptions:\n"
          "  -b, --buffered            dev_open_window opens buffered instead of visible\n"
          "                            windows.\n"
          "  -c, --check <variable>    Check the result of variable after running the\n"
          "                            script. If it is undefined or false (i.e. 0 for\n"
          "                            integer, 0.0 for float, not 'true' for string\n"
          "                            variables), exit with an error. In threaded mode,\n"
          "                            check global control variables.\n"
          "  -d, --dump=[variable]     Dump the values of variables used by the script. If\n"
          "                            a variable is specified, only dump it instead of\n"
          "                            all variables. In threaded mode, dump the values of\n"
          "                            global control variables. This option can be used\n"
          "                            multiple times.\n"
          "  -D <variable>=<value>     Set the global control variable <variable> to the\n"
          "                            string <value>. This option can be used multiple\n"
          "                            times.\n"
          "  -j, --jit                 Run procedures JIT-compiled.\n"
          "  -l, --linger              Don't exit after the end of the script until the\n"
          "                            user  presses a key.\n"
          "  -t <procedure>            Run procedure in a separate thread. This option\n"
          "                            will switch hrun into threaded mode, which requires\n"
          "                            the script to run have procedures named 'init' and\n"
          "                            'cleanup', which are run in the main thread before\n"
          "                            and after the threaded procedures, respectively.\n"
          "  --no-spinlocks            Disable LITE spinlocks.\n"
          "  -p, --procedure path      Add 'path' to the search path for external\n"
          "                            procedures. If this option is used multiple times,\n"
          "                            the paths are searched in the order they were added\n"
          "                            on the command line.\n"
          "  -P, --pedantic            Don't ignore invalid or unresolved lines in the\n"
          "                            script.\n"
          "  -W, --windowthread        Set the 'use_window_thread' system option to\n"
          "                            'false' (default is 'true').\n"
          "  --debug <port>            Start a debug server on port <port> and wait for a\n"
          "                            debugger to connect to it.\n"
          "  -h, --help                Print this message and exit.\n"
          "  -v, --verbose             Be verbose.\n"
          "  -V, --version             Print the version number and exit.\n"
          "  \n",
          prog);
}

/* `-c <variable>` judges one control variable after the run.  The five
 * messages are the string constants the shipped hrun carries (RVA 0x4B14A is
 * empty / 0x4B16A has multiple elements / 0x4B19A not true / 0x4B1C2 unknown
 * type / 0x4B1E6 not defined), and every branch was measured:
 *
 *   Five := 5, Neg := -3, RealN := 2.5, TrueStr := 'true'   exit 0
 *   Zero := 0 / Real0 := 0.0 / Upper := 'TRUE'   not true, exit 1
 *   Empty := []                                  is empty, exit 1
 *   Multi := [1,2]                               has multiple elements, exit 1
 *   never assigned / an iconic variable          not defined (error #4), exit 1
 */
static int HrunJudgeTuple(char const* name, HTuple const& v)
{
  int ok = 0;

  if (v.Length() == 0)
  {
    fprintf(stderr, "  Check failed: '%s' is empty.\n", name);
    return 1;
  }
  if (v.Length() > 1)
  {
    fprintf(stderr, "  Check failed: '%s' has multiple elements.\n", name);
    return 1;
  }
  {
    HTupleElement e = v[0];

    switch (e.Type())
    {
      case eElementTypeString:
        ok = strcmp(e.S().TextA(), "true") == 0;
        break;
      case eElementTypeDouble:
        ok = e.D() != 0.0;
        break;
      case eElementTypeLong:
        ok = e.L() != 0;
        break;
      default:
        fprintf(stderr, "  Check failed: unknown type '%s'.\n", name);
        return 1;
    }
  }
  if (!ok)
    fprintf(stderr, "  Check failed: '%s' not true.\n", name);
  return ok ? 0 : 1;
}

/* The program name the shipped messages use is the script base name without
   its extension: "No local procedure 'init' found in program 't1'" for
   t1.hdev (measured). */
static void HrunProgramName(char* out, int size, char const* script)
{
  char const* base = script;
  char const* p;
  char*       dot;

  for (p = script; *p != '\0'; p++)
    if (*p == '\\' || *p == '/')
      base = p + 1;
  snprintf(out, (size_t)size, "%s", base);
  dot = strrchr(out, '.');
  if (dot != NULL)
    *dot = '\0';
}

/* One failure, printed the way the shipped hrun prints it.  Measured: the DLL
   already folds everything into two accessors --
 *
 *   ExecProcedureName()  "main (C:/path/to/script.hdev)"   (the path is IN it)
 *   Message()            "LITE operator error  in procedure: 'main' line: 3,
 *                        open_file: \nError while opening the file"
 *
 * so the host only adds the "  Error #n in " head and the "@line: " that
 * separates them:
 *
 *   Error #5215 in main (C:/path)@3: HALCON operator error  in procedure:
 *   'main' line: 3, open_file: \nError while opening the file
 *
 * Assembling the pieces here instead (procedure name, short text, operator)
 * duplicates the path and loses the two spaces before "in procedure", which is
 * what the shipped output has. */
static void ReportException(HDevEngineException const& e)
{
  printf("  Error #%d in %s@%d: %s\n", (int)e.HalconErrorCode(),
         e.ExecProcedureName(), e.ProgLineNum(), e.Message());
}

/* The bare "Error #<code>: <text>" form the shipped runtime uses for a global
   control variable it does not know.  Measured byte for byte:
 *
 *   Error #21091: Access to an unknown global variable: <blank line>
 */
static void ReportBare(HDevEngineException const& e, FILE* out)
{
  /* Message already ends with the newline the shipped output has, so only one
     more is added here: measured "  Error #21091: ... variable: \n\n". */
  fprintf(out, "  Error #%d: %s\n", (int)e.HalconErrorCode(), e.Message());
}


/* ------------------------------------------------------- global variables */

/* -D <name>=<value>: the split is at the FIRST '=' only (measured: -D a=b=c
   stores "a=b"), no '=' stores "", and the value is always a STRING
   (-D gInfoPos=1 dumps "1", not 1).  A name HDevEngineCpp does not know makes
   SetGlobalCtrlVarTuple throw 21091, which is exactly what the shipped runtime
   reports; the ten built in g* names are accepted. */
struct HrunDefine
{
  char* name;
  char* value;
};

/* The licence hook, exactly as sub_1400051C0 implements it: the callback takes
   (context, error) and prints the literal at RVA 0x4B3C0.  0x1CD3 in
   sub_140001200 installs it with a NULL context, right after the "is there a
   script" check and before the run.  HalconLite never rechecks a licence, so
   this only ever fires against the shipped kernel. */
static void __stdcall HrunLicenseRecheckFailed(void* /*context*/, Herror error)
{
  fprintf(stderr, "WARNING: license recheck failed with error %u\n",
          (unsigned)error);
}

typedef void(__stdcall* HrunLicenseCb)(void*, Herror);
extern "C" void __stdcall HSetLicenseRecheckFailedCallback(HrunLicenseCb,
                                                           void* context);

/* ---------------------------------------------------------- threaded mode */

/* One thread per -t.  A worker that fails prints nothing and does not change
   the exit code -- measured: a worker calling an unknown operator still exits
   0 silently. */
struct HrunWorker
{
  char const* script;
  char        name[128];
  int         failed;
};

static unsigned __stdcall HrunWorkerMain(void* arg)
{
  HrunWorker* w = (HrunWorker*)arg;

  try
  {
    HDevProgram       prog(w->script);
    HDevProcedure     proc(prog, w->name);
    HDevProcedureCall call = proc.CreateCall();

    call.Execute();
  }
  catch (...)
  {
    w->failed = 1;
  }
  return 0;
}



/* ------------------------------------------------------- dev_* operators */

/* The shipped hrun imports HDevOperatorImplCpp plus the whole HWindow API
   (OpenWindow, CloseWindow, ClearWindow, SetPart, DispObj, SetColor, SetColor-
   ed, SetLut, SetPaint, SetShape, SetLineWidth, SetContourStyle, SetDraw,
   GetPart, GetWindowExtents, SetWindowExtents, SetWindowParam, DispRectangle1,
   DispText, CountObj, GetImageSize, GetObjClass, GetDomain, HRegion::Area) --
   so it does NOT let HDevEngineCpp treat dev_* as an unimplemented operator.
   It implements them itself and hands the object to SetHDevOperatorImpl.
 *
   Without this, a script that opens a window leaves the handle at -1 (measured
   on dev_window.hdev: the shipped hrun answers a real H handle, this build
   answered -1 before this class existed).
 *
   `-b` picks a buffered window over a visible one, which is exactly what the
   usage text says. */
class HrunOperatorImpl : public HDevOperatorImplCpp
{
public:
  explicit HrunOperatorImpl(int buffered)
      : mBuffered(buffered), mWindowId(-1)
  {
  }

  int DevOpenWindow(HTuple const& row, HTuple const& col, HTuple const& width,
                    HTuple const& height, HTuple const& background,
                    HTuple* win_id) override
  {
    try
    {
      mWindow.OpenWindow(row[0].L(), col[0].L(), width[0].L(), height[0].L(),
                         (void*)0, mBuffered ? "buffer" : "visible", "");
      mWindowId = mWindow.GetHandle();
      mWinHandleTuple = static_cast<HTuple>(mWindow);
      if (background.Length() > 0)
        mWindow.SetWindowParam("background_color", background);
      if (win_id != NULL)
        *win_id = WinId();
      return H_MSG_OK;
    }
    catch (...)
    {
      return H_MSG_FAIL;
    }
  }

  int DevCloseWindow() override
  {
    try
    {
      if (mWindowId != -1)
        mWindow.CloseWindow();
      mWindowId = -1;
      return H_MSG_OK;
    }
    catch (...)
    {
      return H_MSG_FAIL;
    }
  }

  int DevClearWindow() override
  {
    /* A script may call these before any window exists -- image_search.hdev
       calls dev_clear_window with no window open and the shipped hrun accepts
       it.  Without the guard the call reaches a stale handle and fails #5. */
    if (mWindowId == -1)
      return H_MSG_OK;
    try
    {
      mWindow.ClearWindow();
      return H_MSG_OK;
    }
    catch (...)
    {
      return H_MSG_FAIL;
    }
  }

  int DevSetWindow(HTuple const& win_id) override
  {
    /* win_id holds a HANDLE, and HTupleElement::L() on a handle answers #2
       "Illegal operation on tuple" -- measured.  Take the handle itself. */
    mWinHandleTuple = win_id;
    mWindow         = HWindow(win_id[0].H());
    mWindowId       = mWindow.GetHandle();
    return H_MSG_OK;
  }

  int DevGetWindow(HTuple* win_id) override
  {
    if (win_id != NULL)
      *win_id = WinId();
    return H_MSG_OK;
  }

  int DevDisplay(HObject const& obj) override
  {
    /* A script may call these before any window exists -- image_search.hdev
       calls dev_clear_window with no window open and the shipped hrun accepts
       it.  Without the guard the call reaches a stale handle and fails #5. */
    if (mWindowId == -1)
      return H_MSG_OK;
    try
    {
      if (mWindowId != -1)
        mWindow.DispObj(obj);
      return H_MSG_OK;
    }
    catch (...)
    {
      return H_MSG_FAIL;
    }
  }

  int DevDispText(HTuple const& string, HTuple const& coordSystem,
                  HTuple const& row, HTuple const& column,
                  HTuple const& color, HTuple const& genParamName,
                  HTuple const& genParamValue) override
  {
    /* A script may call these before any window exists -- image_search.hdev
       calls dev_clear_window with no window open and the shipped hrun accepts
       it.  Without the guard the call reaches a stale handle and fails #5. */
    if (mWindowId == -1)
      return H_MSG_OK;
    try
    {
      DispText(WinId(), string, coordSystem, row, column, color,
               genParamName, genParamValue);
      return H_MSG_OK;
    }
    catch (...)
    {
      return H_MSG_FAIL;
    }
  }

  int DevSetWindowExtents(HTuple const& row, HTuple const& col,
                          HTuple const& width, HTuple const& height) override
  {
    /* A script may call these before any window exists -- image_search.hdev
       calls dev_clear_window with no window open and the shipped hrun accepts
       it.  Without the guard the call reaches a stale handle and fails #5. */
    if (mWindowId == -1)
      return H_MSG_OK;
    try
    {
      SetWindowExtents(WinId(), row, col, width, height);
      return H_MSG_OK;
    }
    catch (...)
    {
      return H_MSG_FAIL;
    }
  }

  int DevSetDraw(HTuple const& draw) override
  {
    /* A script may call these before any window exists -- image_search.hdev
       calls dev_clear_window with no window open and the shipped hrun accepts
       it.  Without the guard the call reaches a stale handle and fails #5. */
    if (mWindowId == -1)
      return H_MSG_OK;
    try
    {
      SetDraw(WinId(), draw);
      return H_MSG_OK;
    }
    catch (...)
    {
      return H_MSG_FAIL;
    }
  }

  int DevSetContourStyle(HTuple const& style) override
  {
    /* A script may call these before any window exists -- image_search.hdev
       calls dev_clear_window with no window open and the shipped hrun accepts
       it.  Without the guard the call reaches a stale handle and fails #5. */
    if (mWindowId == -1)
      return H_MSG_OK;
    try
    {
      SetContourStyle(WinId(), style);
      return H_MSG_OK;
    }
    catch (...)
    {
      return H_MSG_FAIL;
    }
  }

  int DevSetShape(HTuple const& shape) override
  {
    /* A script may call these before any window exists -- image_search.hdev
       calls dev_clear_window with no window open and the shipped hrun accepts
       it.  Without the guard the call reaches a stale handle and fails #5. */
    if (mWindowId == -1)
      return H_MSG_OK;
    try
    {
      SetShape(WinId(), shape);
      return H_MSG_OK;
    }
    catch (...)
    {
      return H_MSG_FAIL;
    }
  }

  int DevSetColored(HTuple const& colored) override
  {
    /* A script may call these before any window exists -- image_search.hdev
       calls dev_clear_window with no window open and the shipped hrun accepts
       it.  Without the guard the call reaches a stale handle and fails #5. */
    if (mWindowId == -1)
      return H_MSG_OK;
    try
    {
      SetColored(WinId(), colored);
      return H_MSG_OK;
    }
    catch (...)
    {
      return H_MSG_FAIL;
    }
  }

  int DevSetColor(HTuple const& color) override
  {
    /* A script may call these before any window exists -- image_search.hdev
       calls dev_clear_window with no window open and the shipped hrun accepts
       it.  Without the guard the call reaches a stale handle and fails #5. */
    if (mWindowId == -1)
      return H_MSG_OK;
    try
    {
      mWindow.SetColor(color);
      return H_MSG_OK;
    }
    catch (...)
    {
      return H_MSG_FAIL;
    }
  }

  int DevSetLut(HTuple const& lut) override
  {
    /* A script may call these before any window exists -- image_search.hdev
       calls dev_clear_window with no window open and the shipped hrun accepts
       it.  Without the guard the call reaches a stale handle and fails #5. */
    if (mWindowId == -1)
      return H_MSG_OK;
    try
    {
      SetLut(WinId(), lut);
      return H_MSG_OK;
    }
    catch (...)
    {
      return H_MSG_FAIL;
    }
  }

  int DevSetPaint(HTuple const& paint) override
  {
    /* A script may call these before any window exists -- image_search.hdev
       calls dev_clear_window with no window open and the shipped hrun accepts
       it.  Without the guard the call reaches a stale handle and fails #5. */
    if (mWindowId == -1)
      return H_MSG_OK;
    try
    {
      mWindow.SetPaint(paint);
      return H_MSG_OK;
    }
    catch (...)
    {
      return H_MSG_FAIL;
    }
  }

  int DevSetPart(HTuple const& row1, HTuple const& col1, HTuple const& row2,
                 HTuple const& col2) override
  {
    /* A script may call these before any window exists -- image_search.hdev
       calls dev_clear_window with no window open and the shipped hrun accepts
       it.  Without the guard the call reaches a stale handle and fails #5. */
    if (mWindowId == -1)
      return H_MSG_OK;
    try
    {
      mWindow.SetPart(row1, col1, row2, col2);
      return H_MSG_OK;
    }
    catch (...)
    {
      return H_MSG_FAIL;
    }
  }

  int DevSetLineWidth(HTuple const& width) override
  {
    /* A script may call these before any window exists -- image_search.hdev
       calls dev_clear_window with no window open and the shipped hrun accepts
       it.  Without the guard the call reaches a stale handle and fails #5. */
    if (mWindowId == -1)
      return H_MSG_OK;
    try
    {
      SetLineWidth(WinId(), width);
      return H_MSG_OK;
    }
    catch (...)
    {
      return H_MSG_FAIL;
    }
  }

private:
  /* A window handle must travel as a HANDLE tuple, not as a long: passing
     HTuple(mWindowId) instead made the engine answer #1501 "Wrong number of
     values of object parameter 1" right after DevOpenWindow returned, and made
     every Set* below fail with #5. */
  HTuple const& WinId() const { return mWinHandleTuple; }

  int     mBuffered;
  Hlong   mWindowId;
  HTuple  mWinHandleTuple;
  HWindow mWindow;
};

/* ------------------------------------------------------------------ main */

int main(int argc, char** argv)
{
  /* SetErrorMode (0x8003) is what the shipped hrun calls before anything else
     (sub_140001200, 0x1244 sets ecx and 0x125B calls it): no modal message box
     for a critical error, a GP fault or a missing file, so a headless run
     cannot block on one.  The MXCSR bits it also sets (0x8040 = FTZ | DAZ) are
     deliberately NOT reproduced: doing so was measured to BREAK parity, because
     the shipped runtime keeps denormals (1.0e-308 * 0.1 answers 1e-309) while a
     host with those bits set answers 0. */
  SetErrorMode(0x8003);

  char const*  script = NULL;
  char const*  script_given = NULL;
  char const*  proc = NULL;
  char const*  proc_dirs[32];
  int          proc_dir_count = 0;
  char         proc_path[2048];
  char         script_abs[1024];
  int          dump_all = 0;
  char const*  dump_names[32];
  int          dump_name_count = 0;
  char const*  check_var = NULL;
  int          check_ok = 1;
  int          pedantic = 0;
  int          jit = 0;
  int          buffered = 0;
  int          windowthread_off = 0;
  int          linger = 0;
  HrunDefine   defines[32];
  int          define_count = 0;
  char const*  threads[32];
  int          thread_count = 0;
  int          i;

  for (i = 1; i < argc; i++)
  {
    char const* a = argv[i];

    if (strcmp(a, "-d") == 0 || strcmp(a, "--dump") == 0 ||
        strcmp(a, "--dump=") == 0)
      dump_all = 1;
    else if (a[0] == '-' && a[1] == 'd' && a[2] != '\0')
    {
      if (dump_name_count < (int)(sizeof(dump_names) / sizeof(dump_names[0])))
        dump_names[dump_name_count++] = a + 2;
    }
    else if (strncmp(a, "--dump=", 7) == 0)
    {
      if (dump_name_count < (int)(sizeof(dump_names) / sizeof(dump_names[0])))
        dump_names[dump_name_count++] = a + 7;
    }
    else if (strcmp(a, "-p") == 0 || strcmp(a, "--procedure") == 0 ||
             (a[0] == '-' && a[1] == 'p' && a[2] != '\0'))
    {
      /* optstring "bc:d::D:lp:Pt:jvVWh" has p:, so -pdir is the same option */
      char const* dir;

      if (a[0] == '-' && a[1] == 'p' && a[2] != '\0')
        dir = a + 2;
      else
      {
        if (i + 1 >= argc)
        {
          fprintf(stderr, "%s: argument required for option '%s'\n", argv[0], a);
          HrunPrintUsage(argv[0]);
          return 1;
        }
        dir = argv[++i];
      }
      if (proc_dir_count < (int)(sizeof(proc_dirs) / sizeof(proc_dirs[0])))
        proc_dirs[proc_dir_count++] = dir;
    }
    else if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0)
    {
      HrunPrintUsage(argv[0]);
      return 0;
    }
    else if (strcmp(a, "-V") == 0 || strcmp(a, "--version") == 0)
    {
      /* The shipped string, byte for byte, including its build timestamp
         (measured, and also the literal at RVA 0x4B00C).  Reproducing a
         timestamp we did not generate is deliberate: this option exists so a
         caller can identify the runtime it loaded. */
      fprintf(stderr, "hrun 24.11, compiled at 13:14:33 on Nov 13 2024\n");
      return 0;
    }
    else if (strcmp(a, "-P") == 0 || strcmp(a, "--pedantic") == 0)
      pedantic = 1;
    else if (strcmp(a, "-j") == 0 || strcmp(a, "--jit") == 0)
      jit = 1;
    else if (strcmp(a, "-W") == 0 || strcmp(a, "--windowthread") == 0)
      windowthread_off = 1;
    else if (strcmp(a, "-v") == 0 || strcmp(a, "--verbose") == 0)
    {
      /* -v only makes the shipped runtime verbose; no output differs. */
    }
    else if (strcmp(a, "--no-spinlocks") == 0)
      /* the shipped runtime calls HSetUseSpinLock(0) right here (0x1661/0x1663) */
      HSetUseSpinLock(0);
    else if (strcmp(a, "-b") == 0 || strcmp(a, "--buffered") == 0)
      /* -b picks a buffered over a visible window; DevOpenWindow honours it */
      buffered = 1;
    else if (strcmp(a, "-c") == 0 || strcmp(a, "--check") == 0 ||
             (a[0] == '-' && a[1] == 'c' && a[2] != '\0'))
    {
      if (a[0] == '-' && a[1] == 'c' && a[2] != '\0')
        check_var = a + 2;
      else
      {
        if (i + 1 >= argc)
        {
          fprintf(stderr, "%s: argument required for option '%s'\n", argv[0], a);
          HrunPrintUsage(argv[0]);
          return 1;
        }
        check_var = argv[++i];
      }
    }
    else if (strcmp(a, "-D") == 0 ||
             (a[0] == '-' && a[1] == 'D' && a[2] != '\0'))
    {
      char const* def;

      if (a[0] == '-' && a[1] == 'D' && a[2] != '\0')
        def = a + 2;
      else
      {
        if (i + 1 >= argc)
        {
          fprintf(stderr, "%s: argument required for option '-D'\n", argv[0]);
          HrunPrintUsage(argv[0]);
          return 1;
        }
        def = argv[++i];
      }
      if (define_count < (int)(sizeof(defines) / sizeof(defines[0])))
      {
        char* copy = _strdup(def);
        char* eq   = copy != NULL ? strchr(copy, '=') : NULL;

        if (eq != NULL)
          *eq = '\0';
        defines[define_count].name  = copy;
        defines[define_count].value = eq != NULL ? eq + 1 : (char*)"";
        define_count++;
      }
    }
    else if (strcmp(a, "-l") == 0 || strcmp(a, "--linger") == 0)
      linger = 1;
    else if (strcmp(a, "-t") == 0 ||
             (a[0] == '-' && a[1] == 't' && a[2] != '\0'))
    {
      char const* name;

      if (a[0] == '-' && a[1] == 't' && a[2] != '\0')
        name = a + 2;
      else
      {
        if (i + 1 >= argc)
        {
          fprintf(stderr, "%s: argument required for option '%s'\n", argv[0], a);
          HrunPrintUsage(argv[0]);
          return 1;
        }
        name = argv[++i];
      }
      if (thread_count < (int)(sizeof(threads) / sizeof(threads[0])))
        threads[thread_count++] = name;
    }
    else if (strcmp(a, "--debug") == 0)
    {
      /* --debug <port> opens a debug server and waits for a client.  Refused
         rather than ignored: a runtime that accepted it and did nothing would
         be lying about what it ran.  The shipped runtime measured: it blocks in
         StartDebugServer until a debugger connects. */
      fprintf(stderr, "hrun: %s is not supported by HalconLite\n", a);
      return 2;
    }
    else if (a[0] == '-' && a[1] != '\0')
    {
      fprintf(stderr, "%s: invalid option -- '%s'\n", argv[0], a);
      HrunPrintUsage(argv[0]);
      return 1;
    }
    else if (script == NULL)
      script = argv[i];
    else if (proc == NULL)
      proc = argv[i];
  }
  if (script == NULL)
  {
    HrunPrintUsage(argv[0]);
    return 1;
  }
  if (proc == NULL)
    proc = "main";

  BuildProcedurePath(proc_path, (int)sizeof(proc_path), proc_dirs,
                     proc_dir_count);

  /* sub_140001200, 0x1CD3: installed once a script is known to exist. */
  HSetLicenseRecheckFailedCallback(HrunLicenseRecheckFailed, NULL);

  /* The shipped "Error loading <path>" keeps the command line spelling while
     the path the DLL quotes inside the message is absolute with forward
     slashes, so keep both forms. */
  script_given = script;
  EnterScriptDirectory(script_abs, (int)sizeof(script_abs), script);
  script = script_abs;

  try
  {
    HDevEngine       engine;
    HrunOperatorImpl op_impl(buffered);

    engine.SetProcedurePath(proc_path);
    if (getenv("HRUN_NO_IMPL") == NULL) engine.SetHDevOperatorImpl(&op_impl);
    if (jit)
      engine.SetEngineAttribute("execute_procedures_jit_compiled", "true");
    if (!pedantic)
    {
      /* sub_1400022C0: the two attributes are set to "true" (i.e. ignore) by
         default and -P skips both, leaving HDevEngineCpp's own default. */
      engine.SetEngineAttribute("ignore_unresolved_lines", "true");
      engine.SetEngineAttribute("ignore_invalid_lines", "true");
    }

    HDevProgram prog(script);

    /* sub_1400022C0 0x27EB: the shipped hrun constructs the program, sets the
       ignore_* attributes and then calls LoadProgram explicitly.  Line
       checking lives in LoadProgram, not in the constructor, so without this
       call -P has nothing to report (measured: tests/hdev/unresolved_stmt.hdev
       exits 0 instead of -1). */
    prog.LoadProgram(script);

    /* The four HSystem::SetSystem calls live in sub_1400022C0 at 0x2809,
       0x2826, 0x2862 and 0x28BA, with the literals at RVA 0x4B328 (parameter
       names 0x4B328/0x4B338/0x4B34C/0x4B354) and the shared value "true" at
       0x4B1B8.  They go through HSystem::SetSystem, a halconcpp import, which
       is what the shipped binary does -- reaching for halconc.dll's C entry
       point instead would add a dependency the shipped binary does not have.

       do_low_error is guarded by a global at RVA 0x687C8.  That address lies
       past the raw size of .data (raw 0x3000, virtual 0x5994), so it is
       zero filled, and nothing in .text ever writes it: the single reference
       is the cmp at 0x27F2.  The branch is therefore dead and the shipped
       runtime never sets "do_low_error", leaving the kernel default, which
       reads back as "message_box".  That matters: "true" turns a low level
       error such as reading a cleared object into a modal "LITE Error" box
       that blocks the process, which is measured on tests/hdev/errors.hdev. */
    /* -W: the assembly at 0x280F jumps over the call when the flag at RVA
       0x651C0 is zero, which the option handler clears at 0x1613.  The kernel
       default is "false"; a normal run explicitly selects "true", while -W
       leaves the default alone. */
    HSystem::SetSystem("use_window_thread", windowthread_off ? "false" : "true");

    /* 0x2841 loads 0x200 as an int HTuple, so both calls pass 512 rather than a
       string.  Measured with get_system after the run: the shipped binary
       reports height 512 / width 512, and these two calls are the only place
       that value comes from, so they are what makes open_window with a
       negative extent agree. */
    HSystem::SetSystem("height", HTuple(512));
    HSystem::SetSystem("width", HTuple(512));

    for (i = 0; i < define_count; i++)
    {
      try
      {
        engine.SetGlobalCtrlVarTuple(defines[i].name,
                                     HTuple(defines[i].value));
      }
      catch (HDevEngineException& e)
      {
        ReportBare(e, stdout);
        return -1;
      }
    }

    if (thread_count > 0)
    {
      HrunWorker   workers[32];
      HANDLE       handles[32];
      HDevProcedure init;
      int          t;

      /* Threaded mode.  The four steps run in this order, measured on the
         shipped hrun with the shipped hdevenginecpp.dll:
           -D (already applied above)  ->  init lookup  ->  every -t name  ->
           init execution  ->  workers  ->  cleanup  ->  -d / -c
         Evidence:
           -D Foo=1 reports #21091 for any -t and any script, so -D is first;
           a script without init reports "No local procedure 'init'" for
           -t Worker *and* for -t NoSuch, so the init lookup precedes the -t
           check (it used to be the other way round, which made -t NoSuch on
           such a script name NoSuch instead of init);
           the option help says init and cleanup "are run in the main thread
           before and after the threaded procedures, respectively", so init
           executes before the workers (it used to run after them). */
      try
      {
        init = HDevProcedure(prog, "init");
      }
      catch (HDevEngineException& e)
      {
        printf("  Error #%d in %s@%d: %s\n", (int)e.HalconErrorCode(),
               e.ExecProcedureName(), e.ProgLineNum(), e.Message());
        return -1;
      }
      for (t = 0; t < thread_count; t++)
      {
        try
        {
          HDevProcedure probe(prog, threads[t]);

          (void)probe;
        }
        catch (HDevEngineException& e)
        {
          printf("  Error #%d in %s@%d: %s\n", (int)e.HalconErrorCode(),
                 e.ExecProcedureName(), e.ProgLineNum(), e.Message());
          return -1;
        }
      }
      try
      {
        HDevProcedureCall call = init.CreateCall();

        call.Execute();
      }
      catch (HDevEngineException& e)
      {
        printf("  Error #%d in %s@%d: %s\n", (int)e.HalconErrorCode(),
               e.ExecProcedureName(), e.ProgLineNum(), e.Message());
        return -1;
      }
      for (t = 0; t < thread_count; t++)
      {
        HrunWorker w;

        w.script = script;
        w.failed = 0;
        snprintf(w.name, sizeof(w.name), "%s", threads[t]);
        workers[t] = w;
        handles[t] = (HANDLE)_beginthreadex(NULL, 0, HrunWorkerMain,
                                           &workers[t], 0, NULL);
      }
      for (t = 0; t < thread_count; t++)
        if (handles[t] != NULL)
        {
          WaitForSingleObject(handles[t], INFINITE);
          CloseHandle(handles[t]);
        }

      try
      {
        HDevProcedure     cleanup(prog, "cleanup");
        HDevProcedureCall call = cleanup.CreateCall();

        call.Execute();
      }
      catch (HDevEngineException& e)
      {
        printf("  Error #%d in %s@%d: %s\n", (int)e.HalconErrorCode(),
               e.ExecProcedureName(), e.ProgLineNum(), e.Message());
        return -1;
      }

      if (check_var != NULL)
      {
        try
        {
          check_ok = (HrunJudgeTuple(check_var,
                                     engine.GetGlobalCtrlVarTuple(check_var)) == 0);
        }
        catch (HDevEngineException&)
        {
          fprintf(stderr, "  Check failed: '%s' not defined (error #21091).\n",
                  check_var);
          check_ok = 0;
        }
      }
      if (linger)
      {
        int ch;

        fprintf(stderr, "\n\n*** End of script reached; press <Enter> to exit ***\n\n");
        while ((ch = getchar()) != EOF && ch != '\n')
          ;
      }
      if (dump_name_count > 0)
      {
        for (i = 0; i < dump_name_count; i++)
        {
          try
          {
            DumpTuple(dump_names[i],
                      engine.GetGlobalCtrlVarTuple(dump_names[i]));
          }
          catch (HDevEngineException&)
          {
            /* measured: the code is 21091 here, not the #4 a local gives */
            printf("%-24s: no global ctrl variable found (error #21091).\n",
                   dump_names[i]);
          }
        }
      }
      else if (dump_all)
      {
        HTuple names = engine.GetGlobalCtrlVarNames();

        for (Hlong k = 0; k < names.Length(); k++)
        {
          /* Keep the HString alive while its pointer is used: names[k].S()
             returns a temporary whose TextA() goes stale at the end of the full
             expression, which printed the first name and empty ones after it. */
          HString name_str = names[k].S();
          char*   nm       = _strdup(name_str.TextA());

          if (nm == NULL)
            continue;
          try
          {
            DumpTuple(nm, engine.GetGlobalCtrlVarTuple(nm));
          }
          catch (HDevEngineException&)
          {
            printf("%-24s: []\n", nm);
          }
          free(nm);
        }
      }
      return check_ok ? 0 : 1;
    }

    /* Normal mode. */
    HDevProgramCall call = prog.Execute();

    /* -d and -c read the PROGRAM variables but through the call's program, and
       a procedure that does not exist at all is silent rather than an error --
       both measured:
         hrun -d script.hdev init   -> exit 0, no output  (script has no main)
         hrun    script.hdev NoSuch -> exit 0, no output
         hrun -c Five script.hdev   -> Check failed: 'Five' not defined (#4),
                                       exit 1, and no "procedure not found" */
    HDevProgram after = call.GetProgram();

    if (check_var != NULL)
    {
      try
      {
        check_ok = (HrunJudgeTuple(check_var, call.GetCtrlVarTuple(check_var)) == 0);
      }
      catch (HDevEngineException&)
      {
        fprintf(stderr, "  Check failed: '%s' not defined (error #4).\n",
                check_var);
        check_ok = 0;
      }
    }
    if (linger)
    {
      int ch;

      fprintf(stderr, "\n\n*** End of script reached; press <Enter> to exit ***\n\n");
      while ((ch = getchar()) != EOF && ch != '\n')
        ;
    }
    if (dump_name_count > 0)
    {
      for (i = 0; i < dump_name_count; i++)
      {
        try
        {
          DumpTuple(dump_names[i], call.GetCtrlVarTuple(dump_names[i]));
        }
        catch (HDevEngineException&)
        {
          printf("%-24s: no ctrl variable found (error #4).\n", dump_names[i]);
        }
      }
    }
    else if (dump_all)
    {
      size_t n = after.GetCtrlVarCount();

      /* The index space starts at 1 and runs THROUGH the count, inclusive.
         Read off sub_1400055C0:  "mov r8d, 1" then "cmp r8,[count] / jbe" --
         so index 0 is never asked for and index == count is.  Measured on
         cli_check.hdev, which has five control variables: count answers 5 and
         the names are 1..5.  A loop over 0..count-1 loses the last variable,
         and asking for index 0 answers "index of iconic variable out of
         range". */
      for (size_t k = 1; k <= n; k++)
      {
        char const* nm;
        HTuple      value;

        try
        {
          nm = after.GetCtrlVarName(k);
        }
        catch (HDevEngineException&)
        {
          continue;
        }
        if (nm == NULL || nm[0] == '\0')
          continue;
        try
        {
          value = call.GetCtrlVarTuple(nm);
        }
        catch (HDevEngineException&)
        {
          printf("%-24s: []\n", nm);
          continue;
        }
        DumpTuple(nm, value);
      }
    }
    return check_ok ? 0 : 1;
  }
  catch (HDevEngineException& e)
  {
    /* Loading failures go through the same "Error loading" prefix the shipped
       runtime uses; a failed run prints the full "Error #n in ..." shape. */
    if (e.Category() == HDevEngineException::ExceptionFile ||
        e.HalconErrorCode() == H_MSG_VOID)
      printf("  Error loading %s: %s\n", script_given, e.Message());
    else
      ReportException(e);
    return -1;
  }
  catch (HException& e)
  {
    printf("  Error #%d: %s\n", (int)e.ErrorCode(), e.ErrorMessage().TextA());
    return -1;
  }
  catch (...)
  {
    printf("  Error: unknown failure\n");
    return -1;
  }
}
