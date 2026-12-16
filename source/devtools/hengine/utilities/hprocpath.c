/*****************************************************************************
 * hprocpath.c -- locate the file that defines an external procedure
 *****************************************************************************
 *
 * Every rule here was measured on the shipped hrun.exe with a throw away
 * HALCONROOT, so the search order is evidence, not documentation:
 *
 *   procedures\deep\er\tuple_shuffle.hdvp present, procedures\ empty
 *     -> found (sub directories are searched)
 *   procedures\tuple_shuffle.hdvp and procedures\deep\er\... both present
 *     -> the flat one wins
 *   procedures\aaa\x.hdvp and procedures\deep\er\x.hdvp both present
 *     -> aaa wins (directories are visited in name order)
 *   x.hdvp next to main.hdev, nothing else
 *     -> not found (the script directory is not part of the path)
 *   x.hdvp next to main.hdev plus `hrun -p <that dir>`
 *     -> found
 *   `-p A -p B` and `-p B -p A` with a different x.hdvp in each
 *     -> the first -p wins, i.e. the list is searched in order
 *   camera_parameters.hdpl copied in alone (no .hdvp anywhere)
 *     -> gen_cam_par_area_scan_division resolves, so a library is matched by
 *        the procedure it contains rather than by its file name
 *   a .hdvp without its closing </procedure>
 *     -> the call is skipped silently, exactly like an unknown name
 *
 *****************************************************************************/

#include "hprocpath.h"

#include "hxml.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _MSC_VER
#include <io.h>
#endif

#define MAX_WALK_DIRS 512
#define MAX_WALK_DEPTH 8

typedef struct DirList
{
  char* dirs[MAX_WALK_DIRS];
  int   count;
} DirList;

typedef struct LibEntry
{
  char* name;
  char* path;
} LibEntry;

static LibEntry* g_libs;
static int       g_lib_count;
static int       g_lib_cap;
static int       g_libs_built;

static int HtsFileExists(char const* file)
{
  FILE* f;

  if (file == NULL || file[0] == '\0')
    return 0;
  f = HXmlOpenUtf8(file);
  if (f == NULL)
    return 0;
  fclose(f);
  return 1;
}

static void JoinPath(char* out, int size, char const* dir, char const* name)
{
  size_t n = (dir != NULL) ? strlen(dir) : 0;
  char const* sep = "";

  if (n > 0 && dir[n - 1] != '\\' && dir[n - 1] != '/')
    sep = "\\";
  snprintf(out, (size_t)size, "%s%s%s", dir != NULL ? dir : "", sep,
           name != NULL ? name : "");
}

static void DirListAdd(DirList* list, char const* dir)
{
  char* copy;

  if (list->count >= MAX_WALK_DIRS)
    return;
  copy = (char*)malloc(strlen(dir) + 1);
  if (copy == NULL)
    return;
  strcpy(copy, dir);
  list->dirs[list->count++] = copy;
}

static void DirListFree(DirList* list)
{
  int i;

  for (i = 0; i < list->count; i++)
    free(list->dirs[i]);
  list->count = 0;
}

/* One directory level: append `dir` itself, then recurse into its sub
   directories in the order the file system reports them (name order on NTFS,
   which is what the shipped runtime was measured to follow). */
static void WalkDir(DirList* list, char const* dir, int depth)
{
#ifdef _MSC_VER
  struct _finddata_t data;
  intptr_t           handle;
  char               pattern[HTS_MAX_PROC_PATH];

  DirListAdd(list, dir);
  if (depth >= MAX_WALK_DEPTH || list->count >= MAX_WALK_DIRS)
    return;
  JoinPath(pattern, (int)sizeof(pattern), dir, "*");
  handle = _findfirst(pattern, &data);
  if (handle == -1)
    return;
  do
  {
    char child[HTS_MAX_PROC_PATH];

    if ((data.attrib & _A_SUBDIR) == 0)
      continue;
    if (strcmp(data.name, ".") == 0 || strcmp(data.name, "..") == 0)
      continue;
    JoinPath(child, (int)sizeof(child), dir, data.name);
    WalkDir(list, child, depth + 1);
  } while (_findnext(handle, &data) == 0);
  _findclose(handle);
#else
  DirListAdd(list, dir);
  (void)depth;
#endif
}

/* Append every sub directory of every entry of `paths`, in order. */
static void BuildDirList(DirList* list, char const* paths)
{
  char const* p = paths;

  if (paths == NULL)
    return;
  while (*p != '\0' && list->count < MAX_WALK_DIRS)
  {
    char one[HTS_MAX_PROC_PATH];
    size_t len = 0;

    while (p[len] != '\0' && p[len] != ';')
      len++;
    if (len > 0 && len < sizeof(one))
    {
      memcpy(one, p, len);
      one[len] = '\0';
      WalkDir(list, one, 0);
    }
    p += len;
    if (*p == ';')
      p++;
  }
}

static void LibAdd(char const* name, char const* path)
{
  if (g_lib_count >= g_lib_cap)
  {
    int       cap = g_lib_cap > 0 ? g_lib_cap * 2 : 64;
    LibEntry* grown = (LibEntry*)realloc(g_libs, (size_t)cap * sizeof(LibEntry));

    if (grown == NULL)
      return;
    g_libs     = grown;
    g_lib_cap  = cap;
  }
  g_libs[g_lib_count].name = (char*)malloc(strlen(name) + 1);
  g_libs[g_lib_count].path = (char*)malloc(strlen(path) + 1);
  if (g_libs[g_lib_count].name == NULL || g_libs[g_lib_count].path == NULL)
  {
    free(g_libs[g_lib_count].name);
    free(g_libs[g_lib_count].path);
    return;
  }
  strcpy(g_libs[g_lib_count].name, name);
  strcpy(g_libs[g_lib_count].path, path);
  g_lib_count++;
}

/* Index every <procedure name="x"> a single .hdpl file declares. */
static void LibScanFile(char const* file)
{
  FILE*       f;
  char*       buf;
  long        size;
  size_t      got;
  char const* at;

  f = HXmlOpenUtf8(file);
  if (f == NULL)
    return;
  if (fseek(f, 0, SEEK_END) != 0)
  {
    fclose(f);
    return;
  }
  size = ftell(f);
  if (size <= 0 || size > (long)(16 * 1024 * 1024))
  {
    fclose(f);
    return;
  }
  rewind(f);
  buf = (char*)malloc((size_t)size + 1);
  if (buf == NULL)
  {
    fclose(f);
    return;
  }
  got = fread(buf, 1, (size_t)size, f);
  fclose(f);
  buf[got] = '\0';
  at       = buf;
  while ((at = strstr(at, "<procedure name=\"")) != NULL)
  {
    char const* proc = at + 17;
    char const* close = strchr(proc, '"');
    char        name[256];
    size_t      len;

    if (close == NULL)
      break;
    len = (size_t)(close - proc);
    if (len > 0 && len < sizeof(name))
    {
      memcpy(name, proc, len);
      name[len] = '\0';
      LibAdd(name, file);
    }
    at = close;
  }
  free(buf);
}

/* Build the library index once: for every *.hdpl of the walk, every
   <procedure name="x"> it declares becomes a (name, file) entry in visit
   order, so the first directory that declares a name wins.

   A procedure path may also name a library file directly -- producer_consumer_mt
   calls SetProcedurePath (".../procedures/producer_consumer.hdpl"). Joining that
   with *.hdpl would build an impossible pattern, so such an entry is indexed as
   the file it is. */
static void BuildLibIndex(char const* paths, DirList* list)
{
  int i;

  (void)paths;
  if (g_libs_built)
    return;
  g_libs_built = 1;
  for (i = 0; i < list->count; i++)
  {
#ifdef _MSC_VER
    struct _finddata_t data;
    intptr_t           handle;
    char               pattern[HTS_MAX_PROC_PATH];
    size_t             dl = strlen(list->dirs[i]);

    if (dl > 5 && _stricmp(list->dirs[i] + dl - 5, ".hdpl") == 0 &&
        HtsFileExists(list->dirs[i]))
    {
      LibScanFile(list->dirs[i]);
      continue;
    }
    JoinPath(pattern, (int)sizeof(pattern), list->dirs[i], "*.hdpl");
    handle = _findfirst(pattern, &data);
    if (handle == -1)
      continue;
    do
    {
      char file[HTS_MAX_PROC_PATH];

      if ((data.attrib & _A_SUBDIR) != 0)
        continue;
      JoinPath(file, (int)sizeof(file), list->dirs[i], data.name);
      LibScanFile(file);
    } while (_findnext(handle, &data) == 0);
    _findclose(handle);
#else
    (void)list;
    (void)i;
#endif
  }
}

void HtsProcedurePathReset(void)
{
  int i;

  for (i = 0; i < g_lib_count; i++)
  {
    free(g_libs[i].name);
    free(g_libs[i].path);
  }
  free(g_libs);
  g_libs       = NULL;
  g_lib_count  = 0;
  g_lib_cap    = 0;
  g_libs_built = 0;
}

int HtsFindProcedureFile(char const* paths, char const* name, char* path,
                         int path_size)
{
  DirList list;
  int     i;

  if (paths == NULL || paths[0] == '\0' || name == NULL || name[0] == '\0')
    return 0;

  list.count = 0;
  BuildDirList(&list, paths);

  for (i = 0; i < list.count; i++)
  {
    char candidate[HTS_MAX_PROC_PATH];
    char file[HTS_MAX_PROC_PATH];

    snprintf(file, sizeof(file), "%s.hdvp", name);
    JoinPath(candidate, (int)sizeof(candidate), list.dirs[i], file);
    if (HtsFileExists(candidate))
    {
      snprintf(path, (size_t)path_size, "%s", candidate);
      DirListFree(&list);
      return 1;
    }
  }

  BuildLibIndex(paths, &list);
  for (i = 0; i < g_lib_count; i++)
    if (strcmp(g_libs[i].name, name) == 0)
    {
      snprintf(path, (size_t)path_size, "%s", g_libs[i].path);
      DirListFree(&list);
      return 1;
    }

  DirListFree(&list);
  return 0;
}