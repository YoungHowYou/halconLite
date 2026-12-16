extern void HtsExportHit(char const* name);

/*****************************************************************************
 * dispatch.c -- operator call entry and exit of the C interface (halconc.dll)
 *****************************************************************************
 *
 * Recovered from the shipped halconc.dll:
 *
 *   HcPreCall  @0x180001100
 *     err = HCreateHProc(proc_index, ph);          // import IAT rva 0x134520
 *     if (err == H_MSG_OK) { p = *ph; *(char*)(p->[+0x28] + 4) = 1; }
 *     else { HErrorMessage(); IOPrintFErrorMessageStartupShutdown(); exit(1); }
 *
 *   HcPostCall @0x1800011c0
 *     if (ph == NULL) return err;
 *     quiet = ph->[+0x48] ? (ph->[+0x48]->[+0x30] & 0x20) : 0;
 *     HPHGet_LogicalName(ph);                      // import IAT rva 0x1344f8
 *     del = HDeleteHProc(ph, false, err);          // import IAT rva 0x134500
 *     if ((unsigned)(err + del) <= 4) return H_MSG_OK;
 *     if (!quiet) return (del == H_MSG_OK) ? err : del;
 *     ... quiet path: CLIIsLicenseError() -> return err, otherwise
 *         HErrorMessage() + IOPrintFErrorMessageStartupShutdown() + exit(1) ...
 *
 * HalconLite never terminates the host process, so the diagnostic branches are
 * reduced to returning the error code. The status blocks referenced through
 * proc+0x28 and proc+0x48 belong to the dispatch core and are still NULL, so
 * the guards below skip them until that layer exists.
 *
 *****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <windows.h>
#include <psapi.h>

#include "HalconC.h"

#include "hproc_internal.h"

/* Lives in halcon.dll (hlib/host/hli.c); used only by the HTS_POST_LOG trace. */
extern char const* HLILogicalName(int32_t opid);


/* ---- crash-site reporter ------------------------------------------------ */
/* Set HTS_VEH_LOG to a file path and every access violation that is not one of
   Intel's routine OpenGL first-chance faults is recorded with its call stack,
   resolved to module+offset.  It runs inside the process, costs nothing until
   something faults, and keeps EXCEPTION_CONTINUE_SEARCH so the host still sees
   exactly the exception it would have seen. */
typedef struct { unsigned long long base, size; char name[32]; } HtsVehMod;
static HtsVehMod g_veh_mods[256];
static int       g_veh_nmods = 0;
static long      g_veh_budget = 200;
static int       g_veh_last_op = -1;   /* operator whose call is running */
static void HtsVehThrowName(unsigned long long ti, char* out, int cap);
static INIT_ONCE g_veh_once = INIT_ONCE_STATIC_INIT;

static void HtsVehWrite(char const* text, int len)
{
  char const* lp = getenv("HTS_VEH_LOG");
  HANDLE      f;
  DWORD       wrote;

  if (lp == NULL || lp[0] == 0)
    return;
  f = CreateFileA(lp, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS,
                  FILE_ATTRIBUTE_NORMAL, NULL);
  if (f == INVALID_HANDLE_VALUE)
    return;
  WriteFile(f, text, (DWORD)len, &wrote, NULL);
  CloseHandle(f);
}

static void HtsVehWhere(unsigned long long a, char* out, int cap)
{
  int i;
  for (i = 0; i < g_veh_nmods; i++)
    if (a >= g_veh_mods[i].base && a < g_veh_mods[i].base + g_veh_mods[i].size)
    {
      _snprintf_s(out, (size_t)cap, _TRUNCATE, "%s+0x%llX", g_veh_mods[i].name,
                  a - g_veh_mods[i].base);
      return;
    }
  _snprintf_s(out, (size_t)cap, _TRUNCATE, "0x%llX", a);
}

static LONG CALLBACK HtsVeh(EXCEPTION_POINTERS* ep)
{
  char  line[1200];
  int   n = 0, i;
  unsigned long long* sp;
  EXCEPTION_RECORD*   r = ep->ExceptionRecord;

  {   /* The codes worth reporting are the ones a CRT turns into abort(), plus
         the access violation.  Breakpoints and single steps are noise. */
    char const* kind = NULL;
    switch (r->ExceptionCode)
    {
    case 0xC0000005: kind = "ACCESS_VIOLATION";      break;
    case 0xC000001D: kind = "ILLEGAL_INSTRUCTION";   break;
    case 0xC0000025: kind = "NONCONTINUABLE";        break;
    case 0xC0000094: kind = "INT_DIVIDE_BY_ZERO";    break;
    case 0xC00000FD: kind = "STACK_OVERFLOW";        break;
    case 0xC0000374: kind = "HEAP_CORRUPTION";       break;
    case 0xC0000409: kind = "FAST_FAIL";             break;
    case 0xC0000417: kind = "INVALID_CRT_PARAM";     break;
    case 0xE06D7363: kind = "CPP_EXCEPTION";         break;
    default: break;
    }
    if (kind == NULL || g_veh_budget <= 0)
      return EXCEPTION_CONTINUE_SEARCH;
    --g_veh_budget;
    {
      char tmp[128];
      HtsVehWhere((unsigned long long)r->ExceptionAddress, tmp, 128);
      n += _snprintf_s(line + n, sizeof line - n, _TRUNCATE,
                       "%s 0x%08lX flags=0x%lX opid=%d at %s",
                       kind, r->ExceptionCode, r->ExceptionFlags,
                       g_veh_last_op, tmp);
      if (r->ExceptionCode == 0xC0000005)
        n += _snprintf_s(line + n, sizeof line - n, _TRUNCATE, " target=0x%llX write=%llu",
                         (unsigned long long)r->ExceptionInformation[1],
                         (unsigned long long)r->ExceptionInformation[0]);
      if (r->ExceptionCode == 0xE06D7363 && r->NumberParameters >= 3)
      {
        /* The thrown object starts with { throw_info, dtor } and the payload
           follows; for anything derived from std::exception the what() text is
           an inline buffer, so a printable scan of the first 0x100 bytes usually
           names the exception. */
        unsigned long long obj = (unsigned long long)r->ExceptionInformation[1];
        unsigned char buf[0x100];
        SIZE_T got = 0;
        int off;
        n += _snprintf_s(line + n, sizeof line - n, _TRUNCATE,
                         " obj=0x%llX ti=0x%llX",
                         obj, (unsigned long long)r->ExceptionInformation[2]);
        if ((void*)obj != NULL &&
            ReadProcessMemory(GetCurrentProcess(), (LPCVOID)obj, buf, sizeof buf, &got) && got)
        {
          int started = 0;
          n += _snprintf_s(line + n, sizeof line - n, _TRUNCATE, " text=\"");
          for (off = 0; off < (int)got && n < (int)sizeof line - 8; off++)
          {
            unsigned char cch = buf[off];
            if (cch >= 0x20 && cch < 0x7F)
            {
              line[n++] = (char)cch;
              started = 1;
            }
            else if (started)
            {
              line[n++] = ' ';
              started = 0;
            }
          }
          n += _snprintf_s(line + n, sizeof line - n, _TRUNCATE, "\"");
        }
        if ((void*)obj != NULL && n < (int)sizeof line - 200)
        {
          char tn[160];
          HtsVehThrowName((unsigned long long)r->ExceptionInformation[2], tn, (int)sizeof tn);
          if (tn[0] != 0)
            n += _snprintf_s(line + n, sizeof line - n, _TRUNCATE, " type=%s", tn);
        }
      }
      n += _snprintf_s(line + n, sizeof line - n, _TRUNCATE, "\n");
    }
  }
  {
    void* frames[28];
    USHORT got = RtlCaptureStackBackTrace(0, 28, frames, NULL);
    USHORT k;
    for (k = 0; k < got && n < (int)sizeof line - 160; k++)
    {
      n += _snprintf_s(line + n, sizeof line - n, _TRUNCATE, "  #%u ", k);
      HtsVehWhere((unsigned long long)frames[k], line + n, (int)(sizeof line - n));
      n += (int)strlen(line + n);
      n += _snprintf_s(line + n, sizeof line - n, _TRUNCATE, "\n");
    }
    (void)sp;
  }
  HtsVehWrite(line, n);
  return EXCEPTION_CONTINUE_SEARCH;
}


/* ---- abort-site reporter ------------------------------------------------ */
/* abort() reaches the process through raise(SIGABRT), so the handler HDevelop
   installs is where the stack still shows the frame that decided to abort.
   With HTS_VEH_LOG set this installs a pass-through handler that records the
   stack and then calls the original one, so behaviour does not change. */
static void (*g_sigabrt_prev)(int) = SIG_DFL;

static void HtsSigAbort(int sig)
{
  char  line[1200];
  int   n = 0;
  void* frames[28];
  USHORT got, k;

  n += _snprintf_s(line + n, sizeof line - n, _TRUNCATE,
                   "SIGABRT opid=%d\n", g_veh_last_op);
  got = RtlCaptureStackBackTrace(0, 28, frames, NULL);
  for (k = 0; k < got && n < (int)sizeof line - 160; k++)
  {
    n += _snprintf_s(line + n, sizeof line - n, _TRUNCATE, "  #%u ", k);
    HtsVehWhere((unsigned long long)frames[k], line + n, (int)(sizeof line - n));
    n += (int)strlen(line + n);
    n += _snprintf_s(line + n, sizeof line - n, _TRUNCATE, "\n");
  }
  HtsVehWrite(line, n);
  if (g_sigabrt_prev != SIG_DFL && g_sigabrt_prev != SIG_IGN)
    g_sigabrt_prev(sig);
}

static INIT_ONCE g_log_env_once = INIT_ONCE_STATIC_INIT;
static char const* g_hce_log;
static char const* g_post_log;
static char const* g_raw_log;
static char const* g_veh_log;

static BOOL CALLBACK HtsLogEnvInit(PINIT_ONCE once, PVOID param, PVOID* ctx)
{
  (void)once;
  (void)param;
  (void)ctx;
  g_hce_log = getenv("HTS_HCEXPORT_LOG");
  g_post_log = getenv("HTS_POST_LOG");
  g_raw_log = getenv("HTS_RAW_LOG");
  g_veh_log = getenv("HTS_VEH_LOG");
  return TRUE;
}

static char const* HtsLogEnv(char const* name)
{
  InitOnceExecuteOnce(&g_log_env_once, HtsLogEnvInit, NULL, NULL);
  switch (name[4])
  {
    case 'H': return g_hce_log;
    case 'P': return g_post_log;
    case 'R': return g_raw_log;
    default:  return g_veh_log;
  }
}

static void HtsSigArm(void)
{
  void (*prev)(int);

  if (HtsLogEnv("HTS_VEH_LOG") == NULL)
    return;
  prev = signal(SIGABRT, HtsSigAbort);
  if (prev != SIG_ERR)
    g_sigabrt_prev = prev;
}


/* Resolve the C++ type of a thrown object the standard MSVC way:
   ThrowInfo -> CatchableTypeArray -> CatchableType.pType -> TypeDescriptor.name.
   Every pointer in that chain is an RVA against the image that holds the
   ThrowInfo.  The mangled name is what names the exception class. */
static void HtsVehThrowName(unsigned long long ti, char* out, int cap)
{
  unsigned long long base = 0, cta, td;
  unsigned char      buf[64];
  SIZE_T             got = 0;
  unsigned int       rva = 0;
  int                i, n;

  out[0] = 0;
  for (i = 0; i < g_veh_nmods; i++)
    if (ti >= g_veh_mods[i].base && ti < g_veh_mods[i].base + g_veh_mods[i].size)
      base = g_veh_mods[i].base;
  if (base == 0)
    return;
  if (!ReadProcessMemory(GetCurrentProcess(), (LPCVOID)ti, buf, 16, &got) || got < 16)
    return;
  memcpy(&rva, buf + 12, 4);                   /* pCatchableTypeArray */
  if (rva == 0)
    return;
  cta = base + rva;
  if (!ReadProcessMemory(GetCurrentProcess(), (LPCVOID)cta, buf, 8, &got) || got < 8)
    return;
  memcpy(&n, buf, 4);
  if (n < 1)
    return;
  memcpy(&rva, buf + 4, 4);                    /* CatchableType[0] */
  if (rva == 0)
    return;
  if (!ReadProcessMemory(GetCurrentProcess(), (LPCVOID)(base + rva), buf, 8, &got) || got < 8)
    return;
  memcpy(&rva, buf + 4, 4);                    /* CatchableType.pType */
  if (rva == 0)
    return;
  td = base + rva;
  if (!ReadProcessMemory(GetCurrentProcess(), (LPCVOID)(td + 16), buf, sizeof buf, &got) || got < 8)
    return;
  buf[sizeof buf - 1] = 0;
  _snprintf_s(out, (size_t)cap, _TRUNCATE, "%.*s", (int)sizeof buf - 1, (char const*)buf);
}

static BOOL CALLBACK HtsVehInit(PINIT_ONCE once, PVOID param, PVOID* ctx)
{
  HMODULE mods[512];
  DWORD   need = 0, i;
  char    path[512];

  (void)once; (void)param; (void)ctx;
  if (getenv("HTS_VEH_LOG") == NULL)
    return TRUE;
  if (!EnumProcessModules(GetCurrentProcess(), mods, sizeof mods, &need))
    return TRUE;
  for (i = 0; i < need / sizeof(HMODULE) && g_veh_nmods < 256; i++)
  {
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)mods[i];
    IMAGE_NT_HEADERS* nt;
    char* slash;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE)
      continue;
    nt = (IMAGE_NT_HEADERS*)((char*)mods[i] + dos->e_lfanew);
    if (!GetModuleFileNameA(mods[i], path, sizeof path))
      continue;
    slash = strrchr(path, '\\');
    g_veh_mods[g_veh_nmods].base = (unsigned long long)mods[i];
    g_veh_mods[g_veh_nmods].size = nt->OptionalHeader.SizeOfImage;
    _snprintf_s(g_veh_mods[g_veh_nmods].name, sizeof g_veh_mods[0].name, _TRUNCATE,
                "%s", slash ? slash + 1 : path);
    g_veh_nmods++;
  }
  AddVectoredExceptionHandler(1, HtsVeh);
  return TRUE;
}

static void HtsVehArm(void)
{
  InitOnceExecuteOnce(&g_veh_once, HtsVehInit, NULL, NULL);
}

/* hproc_internal.h declares HPROC_PARAM_FLAG_HTS_BLOCK (bit 2): set when the
   operator allocated the element block itself. Because that block already uses
   the layout F_destroy_tuple frees (see tuple_op.c), adopting it only clears
   this mark; the caller keeps the allocation. */
#define HTS_ADOPT_BLOCK_FLAG 0x4

typedef union
{
  INT4_8 l;
  double d;
  void*  s;
  void*  h;
} HtsAdoptPar;

typedef struct
{
  HtsAdoptPar par;
  int         type;
} HtsAdoptCpar;

/* The halcon side allocates output element blocks with the layout the tuple
   layer frees (a refcount/reserved header in front of the payload, one
   allocation per string element). An operator output block is therefore a
   legal caller tuple already, and adopting it means nothing more than dropping
   the "allocated by halcon" mark so the caller's F_destroy_tuple takes
   ownership. See source/hlib/tuple/tuple_op.c (HtsOutBlockAlloc). */
void HtsAdoptBlock(Htuple* out)
{
  if (out == NULL)
    return;
  out->flags &= ~HTS_ADOPT_BLOCK_FLAG;
}

/* Herror HcPreCall(int proc_index, Hproc_handle* ph) */
Herror HcPreCall(int proc_index, Hproc_handle* ph)
{
  if (HtsLogEnv("HTS_VEH_LOG") != NULL)
  {
    HtsVehArm();
    HtsSigArm();
  }
  g_veh_last_op = proc_index;
  { /* HTS_HCEXPORT_LOG records the operator that starts each call, not just the
       entry point -- that is what identified the three get_system calls. */
    char const* lp = HtsLogEnv("HTS_HCEXPORT_LOG");
    if (lp != NULL && lp[0] != 0)
    {
      FILE* f = fopen(lp, "a");
      if (f != NULL) { fprintf(f, "HcPreCall opid=%d\n", proc_index); fclose(f); }
    }
  }
  Herror        err;
  HProcInstance* proc;

  err = HCreateHProc(proc_index, ph);
  if (err != H_MSG_OK || ph == NULL || *ph == NULL)
    return err;

  proc = (HProcInstance*)*ph;
  if (proc->p28 != NULL)
    ((unsigned char*)proc->p28)[4] = 1;
  return H_MSG_OK;
}

/* Herror HcPostCall(Hproc_handle ph, Herror err) */
Herror HcPostCall(Hproc_handle ph, Herror err)
{
  HtsExportHit("HcPostCall");
  HProcInstance* proc = (HProcInstance*)ph;
  int            quiet;
  Herror         del;

  if (proc == NULL)
    return err;

  quiet = proc->p48 != NULL && (((unsigned char*)proc->p48)[0x30] & 0x20) != 0;

  del = HDeleteHProc(ph, false, err);
  {
    char const* lp = HtsLogEnv("HTS_POST_LOG");

    if (lp != NULL && lp[0] != 0)
    {
      FILE* f = fopen(lp, "a");

      if (f != NULL)
      {
        int const   oid = (int)proc->creator;
        char const* nm  = (oid >= 0) ? HLILogicalName(oid) : NULL;

        fprintf(f, "post opid=%d err=%d del=%d %s\n", oid, (int)err, (int)del,
                (nm != NULL) ? nm : "?");
        fclose(f);
      }
    }
  }
  if ((unsigned)(err + del) <= 4u)
    return H_MSG_OK;

  if (!quiet)
    return del == H_MSG_OK ? err : del;

  /* The shipped runtime only stays silent for license errors here; anything
     else is printed and then ends the process, which HalconLite never does. */
  return err;
}

/* HcCall @0x180001180 -- `mov rax,[IAT]; jmp rax`, i.e. a bare forward to the
   dispatch core. The operator result therefore reaches the caller unchanged. */
/* Diagnostic: HTS_RAW_LOG records the raw Hc* primitives HDevelop resolves
   through GetProcAddress, with their results. */
static void HtsRawLog(char const* what, int a, int b, void* p)
{
  char const* lp = HtsLogEnv("HTS_RAW_LOG");
  FILE*       f;

  if (lp == NULL || lp[0] == 0)
    return;
  f = fopen(lp, "a");
  if (f == NULL)
    return;
  fprintf(f, "%s a=%d b=%d p=%p\n", what, a, b, p);
  fclose(f);
}

Herror HcCall(Hproc_handle ph)
{
  Herror rc;

  HtsExportHit("HcCall");
  rc = CCallHProc(ph);
  HtsRawLog("HcCall",
            ph != NULL ? (int)((HProcInstance*)ph)->creator : -1,
            (int)rc, NULL);
  return rc;
}
