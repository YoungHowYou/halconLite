/*****************************************************************************
 * extpkg.c -- extension package host loader (relative-path discovery).
 *
 * Protocol (SDK include/HCtype.h + any hcomp -H generated H<name>.c):
 *
 *   host  LoadLibrary(<dir>\<base>.dll), GetProcAddress("HXPkgInit")
 *   host  HXPkgInit(xpkg_id)
 *   pkg   HXPkgOpenId(xpkg_id, HALCON_VERSION_CODE, H_OPERATOR_INFO_DERIVATE,
 *                     op_num, &osid)          -> osid = first dynamic opid
 *   pkg   HXPkgSetOpInfo(xpkg_id, op_idx, HOIID_*, ...) for every operator
 *   host  finalize: append engine signatures, rebuild the signature index
 *
 * The operator table, the dispatch table and the engine signature table all
 * grow at load time; the shipped 2312 operators keep their ids.
 *
 * No environment variable is consulted to *find* a package. Packages are
 * discovered relative to the host executable and to litecore itself (see
 * HtsPkgDiscoverInto); HTS_XPKG_LOG only records why a candidate was dropped.
 *****************************************************************************/

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#endif

#include "Halcon.h"
#include "HCtype.h"
#include "hlib/HInstance.h"
#include "operator_table.h"

extern int  HtsOpAppendName(char const* name);
extern int  HtsOpSigAppend(char const* name, int opid, char const* kinds);
extern void HtsOpSigRebuild(void);
extern Herror HtsOpRegisterPkgBody(int opid, Herror (*body)(Hproc_handle));
extern void HLISetPkgOpArity(int opid, int field, int value);

#define HTS_PKG_MAX_OPS   2048
#define HTS_PKG_MAX_PARAM 64

typedef struct
{
  int      used;
  int      base;                    /* first opid of this package */
  int      op_num;
  /* per-op registration, op-relative */
  struct
  {
    char const* logical;
    int         n_in_obj;
    int         n_out_obj;
    int         n_in_ctrl;
    int         n_out_ctrl;
    char const* ptypes[4];  /* HOIID_ParameterType codes per section, or NULL */
    int         module_id;  /* HOIID_module registration, 0 when absent      */
  } ops[HTS_PKG_MAX_OPS];
} HtsPkgSession;

static HtsPkgSession g_session;
static int           g_loaded;

/* Auto-discovery probes are silent by design, which also hides a package that
   cannot be loaded or registered at all -- then every call is skipped without an
   error, exactly like the shipped engine skips an unknown operator. Setting
   HTS_XPKG_LOG to a path records each candidate and why it was dropped. */
void HtsPkgDiag(char const* fmt, ...)
{
  static int         enabled = -1;
  static char const* path;
  char               text[1200];
  va_list            ap;
  FILE*              f;

  if (enabled < 0)
  {
    path    = getenv("HTS_XPKG_LOG");
    enabled = path != NULL && path[0] != 0;
  }
  if (!enabled)
    return;
  va_start(ap, fmt);
  vsnprintf(text, sizeof text, fmt, ap);
  va_end(ap);
  f = fopen(path, "a");
  if (f != NULL)
  {
    fprintf(f, "%s\n", text);
    fclose(f);
  }
}

/* --------------------------------------------------------------- table -- */

extern char const** g_operator_names; /* operator_table.c (dynamic) */
extern int          g_operator_count;

/* Reserve `count` consecutive dynamic opids, returning the first. */
static int HtsOpTableReserve(int count)
{
  int first;

  if (count <= 0)
    return -1;
  first = HtsOpAppendName(NULL); /* grows the table to the live count */
  if (first < 0)
    return -1;
  /* HtsOpAppendName appended one NULL slot; reserve the rest */
  {
    int i;

    for (i = 1; i < count; i++)
    {
      int id = HtsOpAppendName(NULL);

      if (id != first + i)
        return -1;
    }
  }
  return first;
}

/* ------------------------------------------------------------ registry -- */

HLibExport Herror HXPkgOpenId(int32_t xpkg_id, uint32_t halcon_version,
                              uint32_t opinfo_version, int op_num,
                              int* osid)
{
  int base;

  (void)xpkg_id;
  (void)opinfo_version;
  HtsPkgDiag("HXPkgOpenId called: xpkg=%d version=0x%X op_num=%d", (int)xpkg_id,
             (unsigned)halcon_version, op_num);
  if (op_num <= 0 || op_num > HTS_PKG_MAX_OPS || osid == NULL)
    return H_MSG_FAIL;
  /* any 24.x build registers; mismatches are logged, not fatal */
  if ((halcon_version >> 16) != 24)
    fprintf(stderr, "extpkg: halcon version 0x%X not 24.x, trying anyway\n",
            (unsigned)halcon_version);

  memset(&g_session, 0, sizeof g_session);
  base = HtsOpTableReserve(op_num);
  if (base < 0)
  {
    HtsPkgDiag("HXPkgOpenId: cannot reserve %d operator ids", op_num);
    return H_MSG_FAIL;
  }
  g_session.used   = 1;
  g_session.base   = base;
  g_session.op_num = op_num;
  *osid = base;
  HtsPkgDiag("HXPkgOpenId: %d operators at id %d (version 0x%X, opinfo 0x%X)",
             op_num, base, (unsigned)halcon_version, (unsigned)opinfo_version);
  return H_MSG_OK;
}

HLibExport Herror HXPkgSetOpInfo(int32_t xpkg_id, int32_t op_id, int32_t oi_id,
                                 ...)
{
  va_list ap;
  Herror  err = H_MSG_OK;

  (void)xpkg_id;
  if (!g_session.used || op_id < 0 || op_id >= g_session.op_num)
  {
    HtsPkgDiag("HXPkgSetOpInfo rejected: xpkg=%d op=%d oiid=%d used=%d opnum=%d",
               (int)xpkg_id, (int)op_id, (int)oi_id, g_session.used,
               g_session.op_num);
    return H_MSG_FAIL;
  }

  va_start(ap, oi_id);
  switch (oi_id)
  {
    case HOIID_LogicalName:
    {
      char const* name = va_arg(ap, char const*);

      if (name == NULL)
      {
        err = H_MSG_FAIL;
        break;
      }
      g_session.ops[op_id].logical = name;
      g_operator_names[g_session.base + op_id] = name;
      break;
    }
    case HOIID_NumInpObjPar:
      g_session.ops[op_id].n_in_obj = va_arg(ap, int);
      HLISetPkgOpArity(g_session.base + op_id, 0,
                       g_session.ops[op_id].n_in_obj);
      break;
    case HOIID_NumOutpObjPar:
      g_session.ops[op_id].n_out_obj = va_arg(ap, int);
      HLISetPkgOpArity(g_session.base + op_id, 1,
                       g_session.ops[op_id].n_out_obj);
      break;
    case HOIID_NumInpCtrlPar:
      g_session.ops[op_id].n_in_ctrl = va_arg(ap, int);
      HLISetPkgOpArity(g_session.base + op_id, 2,
                       g_session.ops[op_id].n_in_ctrl);
      break;
    case HOIID_NumOutpCtrlPar:
      g_session.ops[op_id].n_out_ctrl = va_arg(ap, int);
      HLISetPkgOpArity(g_session.base + op_id, 3,
                       g_session.ops[op_id].n_out_ctrl);
      break;
    case HOIID_procedure:
    {
      void* raw = va_arg(ap, void*);

      err = HtsOpRegisterPkgBody(g_session.base + op_id,
                                 (Herror (*)(Hproc_handle))raw);
      break;
    }
    case HOIID_module:
      /* the module id the operator belongs to; surfaced by
         get_operator_info(..., 'module'). */
      g_session.ops[op_id].module_id = (int)va_arg(ap, int);
      break;
    case HOIID_ParameterType:
    {
      /* (xid, op_idx, HOIID_ParameterType, section, "xy...") -- one character
         per control parameter of the section; kept so the info operators can
         answer arity-consistent type lists for package operators. */
      int         section = va_arg(ap, int);
      char const* codes   = va_arg(ap, char const*);

      if (section >= 0 && section < 4)
        g_session.ops[op_id].ptypes[section] = codes;
      break;
    }
    default:
      /* ParameterName / ParameterType / parallelization / ... are accepted
         and ignored for now (introspection for package operators answers the
         safe empty tuple, which HDevelop tolerates). */
      break;
  }
  va_end(ap);
  return err;
}

/* --------------------------------------------------------------- loader -- */

static void HtsPkgFinalize(void)
{
  int i;

  for (i = 0; i < g_session.op_num; i++)
  {
    /* HtsOpSigAppend stores the kinds pointer without copying, so every
       operator needs its own block; it lives as long as the loaded package. */
    char*          kinds = (char*)malloc(HTS_PKG_MAX_PARAM + 1);
    HtsPkgSession* s = &g_session;
    int            at = 0;
    int            k;

    if (s->ops[i].logical == NULL || kinds == NULL)
    {
      free(kinds);
      continue;
    }
    /* HDevelop lists input objects, output objects, input controls and output
       controls in this order, which matches the grouped accumulation of the
       HOIID_Num*Par registrations. */
    for (k = 0; k < s->ops[i].n_in_obj && at < HTS_PKG_MAX_PARAM; k++)
      kinds[at++] = 'I';
    for (k = 0; k < s->ops[i].n_out_obj && at < HTS_PKG_MAX_PARAM; k++)
      kinds[at++] = 'O';
    for (k = 0; k < s->ops[i].n_in_ctrl && at < HTS_PKG_MAX_PARAM; k++)
      kinds[at++] = 'i';
    for (k = 0; k < s->ops[i].n_out_ctrl && at < HTS_PKG_MAX_PARAM; k++)
      kinds[at++] = 'o';
    kinds[at] = '\0';
    if (HtsOpSigAppend(s->ops[i].logical, s->base + i, kinds) < 0)
      free(kinds);
  }
  HtsOpSigRebuild();
  g_session.used = 0;
}

/* Add a directory to the process' user DLL search list.
 *
 * The package resolves its own dependencies from its own directory and the host
 * from the host directory, whatever the current directory or PATH says. */
static void HtsPkgAddSearchDir(char const* dir)
{
  wchar_t wide[1024];

  if (dir == NULL || dir[0] == 0)
    return;
  if (MultiByteToWideChar(CP_ACP, 0, dir, -1, wide,
                          (int)(sizeof wide / sizeof wide[0])) <= 0)
    return;
  (void)AddDllDirectory(wide);
}

/* Load the package sitting in `dir` (package name = directory base name,
   so the DLL is <dir>\<basename>.dll). Returns 1 when a package was
   registered. `quiet` silences the diagnostics used while probing
   auto-discovered candidates. */
static int HtsPkgLoadOne(char const* dir, int quiet)
{
#ifdef _WIN32
  char  base[512];
  char  dll[1200];
  const char* p;
  HMODULE mod;
  Herror (*init)(int32_t);
  size_t  len;

  /* package name = directory base name */
  p = strrchr(dir, '\\');
  if (p == NULL)
    p = strrchr(dir, '/');
  p = (p != NULL) ? p + 1 : dir;
  strncpy(base, p, sizeof base - 1);
  base[sizeof base - 1] = '\0';
  len = strlen(base);
  while (len > 0 && (base[len - 1] == '\\' || base[len - 1] == '/'))
    base[--len] = '\0';
  if (len == 0)
    return 0;

  snprintf(dll, sizeof dll, "%s\\%s.dll", dir, base);
  /* The package directory is a user search directory for this load, so its own
     OpenVINO/OpenCV/tbb copies win over anything the host has already loaded
     or has on PATH -- a host application may keep an older openvino.dll next to its
     own exe, and the package used to fail to bind there with #127 before a
     single operator was registered. LOAD_WITH_ALTERED_SEARCH_PATH stays as the
     fallback for systems without AddDllDirectory. */
  HtsPkgAddSearchDir(dir);
  mod = LoadLibraryExA(dll, NULL,
                       LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR |
                           LOAD_LIBRARY_SEARCH_DEFAULT_DIRS |
                           LOAD_LIBRARY_SEARCH_USER_DIRS);
  if (mod == NULL && GetLastError() == ERROR_INVALID_PARAMETER)
    mod = LoadLibraryExA(dll, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
  if (mod == NULL)
  {
    HtsPkgDiag("candidate %s: LoadLibrary failed (error %lu)", dll,
               (unsigned long)GetLastError());
    if (!quiet)
      fprintf(stderr, "extpkg: cannot load %s (error %lu)\n", dll,
              (unsigned long)GetLastError());
    return 0;
  }
  /* The package binds HXPkgOpenId/HXPkgSetOpInfo to whatever `halcon.dll` the
     loader already has. A host that pulled the shipped halcon.dll into the
     process first would send the package's registration there, and its own
     compatibility check answers 2220 -- so record which file it got. */
  {
    HMODULE host_dll = GetModuleHandleA("halcon.dll");

    if (host_dll != NULL)
    {
      char path[1024];

      path[0] = '\0';
      GetModuleFileNameA(host_dll, path, sizeof path);
      HtsPkgDiag("candidate %s: halcon.dll resolves to %s", dll, path);
    }
  }
  init = (Herror (*)(int32_t))GetProcAddress(mod, "HXPkgInit");
  if (init == NULL)
  {
    HtsPkgDiag("candidate %s: no HXPkgInit export", dll);
    if (!quiet)
      fprintf(stderr, "extpkg: %s has no HXPkgInit\n", dll);
    return 0;
  }
  {
    Herror rc = init(1);

    if (rc == H_MSG_OK)
    {
      HtsPkgFinalize();
      HtsPkgDiag("loaded %s: %d operators from id %d", dll, g_session.op_num,
                 g_session.base);
      return 1;
    }
    HtsPkgDiag("candidate %s: HXPkgInit returned %d", dll, (int)rc);
  }
#endif
  return 0;
}

/* ------------------------------------------------- relative-path discovery */

#define HTS_PKG_MAX_CANDIDATES 16

typedef struct
{
  char dir[HTS_PKG_MAX_CANDIDATES][1024];
  int  n;
} HtsPkgCandidates;

static void HtsPkgCandAdd(HtsPkgCandidates* c, char const* dir)
{
  int i;

  if (dir == NULL || dir[0] == '\0' || c->n >= HTS_PKG_MAX_CANDIDATES)
    return;
  for (i = 0; i < c->n; i++)
    if (_stricmp(c->dir[i], dir) == 0)
      return;
  strncpy(c->dir[c->n], dir, sizeof c->dir[0] - 1);
  c->dir[c->n][sizeof c->dir[0] - 1] = '\0';
  c->n++;
}

/* Add every <base>\<d>\<d>.dll shaped entry below `root` (one level). */
static void HtsPkgScanSubdirs(HtsPkgCandidates* c, char const* root)
{
  char  probe[2100];
  char  glob[1100];
  DWORD attr;
  WIN32_FIND_DATAA fd;
  HANDLE h;

  snprintf(glob, sizeof glob, "%s\\*", root);
  h = FindFirstFileA(glob, &fd);
  if (h == INVALID_HANDLE_VALUE)
    return;
  do
  {
    if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
        strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
      continue;
    snprintf(probe, sizeof probe, "%s\\%s\\%s.dll", root, fd.cFileName,
             fd.cFileName);
    attr = GetFileAttributesA(probe);
    if (attr != INVALID_FILE_ATTRIBUTES &&
        (attr & FILE_ATTRIBUTE_DIRECTORY) == 0)
    {
      char dir[1024];

      snprintf(dir, sizeof dir, "%s\\%s", root, fd.cFileName);
      HtsPkgCandAdd(c, dir);
    }
  } while (FindNextFileA(h, &fd));
  FindClose(h);
}

/* Auto-discovery for deployments that do not set HALCONEXTENSIONS:
   the package is expected at a relative, convention-based path.  Both the
   host executable's directory and litecore's own directory are searched:

     <base>\<name>\<name>.dll           (e.g. bin\VisionExt\VisionExt.dll)
     <base>\extensions\<name>\<name>.dll
     <base>\<baseName>.dll              (the base directory itself is a package)

   A candidate only qualifies when the DLL exists; HtsPkgLoadOne additionally
   requires the HXPkgInit export, so unrelated DLLs are never registered. */
static void HtsPkgDiscoverInto(HtsPkgCandidates* c, char const* base)
{
  char  self[2100];
  char  ext[1100];
  char  name[512];
  DWORD attr;
  const char* p;

  if (base == NULL || base[0] == '\0')
    return;

  /* the base directory itself may be a package directory */
  p = strrchr(base, '\\');
  p = (p != NULL) ? p + 1 : base;
  if (*p != '\0')
  {
    snprintf(name, sizeof name, "%s", p);
    snprintf(self, sizeof self, "%s\\%s.dll", base, name);
    attr = GetFileAttributesA(self);
    if (attr != INVALID_FILE_ATTRIBUTES &&
        (attr & FILE_ATTRIBUTE_DIRECTORY) == 0)
      HtsPkgCandAdd(c, base);
  }

  HtsPkgScanSubdirs(c, base);

  snprintf(ext, sizeof ext, "%s\\extensions", base);
  HtsPkgScanSubdirs(c, ext);
}

static void HtsModuleDirA(HMODULE mod, char* out, size_t cap)
{
  DWORD len = GetModuleFileNameA(mod, out, (DWORD)cap);
  char* p;

  if (len == 0 || len >= cap)
  {
    out[0] = '\0';
    return;
  }
  out[len] = '\0';
  p = strrchr(out, '\\');
  if (p != NULL)
    *p = '\0';
}

/* Mirror the shipped host. hdevelop.exe and halcon.dll are one runtime image, so
   a package's `halcon.dll` import always binds to the running host. This tree
   keeps the runtime in litecore.dll and exposes the official names from a shim
   that no package has imported yet, while LOAD_WITH_ALTERED_SEARCH_PATH (needed
   so a package picks up its own OpenVINO/OpenCV next to itself) *replaces* the
   executable directory with the package directory in the search order. The
   import therefore fell through to PATH and bound an installed HALCON, whose own
   HXPkgOpenId then answered 2220 and dropped every operator of the package.
   Loading the shim by absolute path first gives the name the same meaning it has
   in the shipped host. */
static void HtsPkgPreloadOne(char const* dir, char const* name)
{
  char path[1400];

  if (dir == NULL || dir[0] == '\0')
    return;
  if (GetModuleHandleA(name) != NULL)
    return;                        /* already bound; never second-guess it */
  snprintf(path, sizeof path, "%s\\%s", dir, name);
  if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES)
    return;
  if (LoadLibraryExA(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH) != NULL)
    HtsPkgDiag("preload: %s", path);
  else
    HtsPkgDiag("preload: cannot load %s (error %lu)", path,
               (unsigned long)GetLastError());
}

static void HtsPkgPreloadHost(char const* exe_dir, char const* mod_dir)
{
  static char const* const names[] = {"halcon.dll", "halconcpp.dll"};
  size_t i;

  for (i = 0; i < sizeof names / sizeof names[0]; i++)
  {
    HtsPkgPreloadOne(exe_dir, names[i]);
    if (mod_dir != NULL && _stricmp(mod_dir, exe_dir) != 0)
      HtsPkgPreloadOne(mod_dir, names[i]);
  }
}

void HtsExtPkgLoadAll(void)
{
  HtsPkgCandidates cand = {0};
  char  exe_dir[1024];
  char  mod_dir[1024];
  HMODULE self = NULL;
  int i;

  if (g_loaded)
    return;
  g_loaded = 1;

  {
    HMODULE early = GetModuleHandleA("halcon.dll");

    if (early != NULL)
    {
      char path[1024];

      path[0] = '\0';
      GetModuleFileNameA(early, path, sizeof path);
      HtsPkgDiag("startup: halcon.dll already loaded from %s", path);
    }
    else
      HtsPkgDiag("startup: halcon.dll not loaded yet");
  }

  /* Packages live at convention-based paths relative to the host exe and to
     litecore itself; no environment variable is consulted. */
  HtsModuleDirA(NULL, exe_dir, sizeof exe_dir);
  if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                             GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         (LPCSTR)(void*)HtsExtPkgLoadAll, &self))
    HtsModuleDirA(self, mod_dir, sizeof mod_dir);
  else
    mod_dir[0] = '\0';

  /* The host's own copies (the halcon/halconcpp bridges, opencv, tbb) live next
     to the executable or next to litecore; register both so a package in a
     subdirectory still resolves them by name. */
  HtsPkgAddSearchDir(exe_dir);
  HtsPkgAddSearchDir(mod_dir);

  HtsPkgDiscoverInto(&cand, exe_dir);
  if (mod_dir[0] != '\0' && _stricmp(mod_dir, exe_dir) != 0)
    HtsPkgDiscoverInto(&cand, mod_dir);
  HtsPkgDiag("discovery: exe=%s module=%s candidates=%d", exe_dir, mod_dir,
             cand.n);

  HtsPkgPreloadHost(exe_dir, mod_dir);

  for (i = 0; i < cand.n; i++)
    (void)HtsPkgLoadOne(cand.dir[i], 1);
}

/* opdispatch info operators: the compact HOIID_ParameterType codes of one
   control section ('h' handle, one character per parameter), or NULL when the
   package announced none.  Package memory outlives the session, and this tree
   loads a single package per process. */
HLibExport char const* HtsPkgOpTypeCodes(int opid, int section)
{
  int idx;

  if (section < 0 || section > 3)
    return NULL;
  if (opid < g_session.base || opid >= g_session.base + g_session.op_num)
    return NULL;
  idx = opid - g_session.base;
  return g_session.ops[idx].ptypes[section];
}

/* get_operator_info('module'): the registered module id of a package
   operator, or 0. */
HLibExport int HtsPkgOpModuleId(int opid)
{
  int idx;

  if (opid < g_session.base || opid >= g_session.base + g_session.op_num)
    return 0;
  idx = opid - g_session.base;
  return g_session.ops[idx].module_id;
}
