/*****************************************************************************
 * hengine_global.c -- global control variables
 *****************************************************************************
 *
 * `hrun -t` runs procedures in threads and then dumps the GLOBAL control
 * variables instead of the procedure's locals.  Measured on the shipped hrun,
 * a script that declares nothing at all still answers ten of them:
 *
 *   gAlphaDeselected        : []
 *   gDispObjOffset          : []
 *   gInfoDecor              : []
 *   gInfoPos                : []
 *   gIsSinglePose           : []
 *   gLabelsDecor            : []
 *   gTerminationButtonLabel : []
 *   gTitleDecor             : []
 *   gTitlePos               : []
 *   gUsesOpenGL             : []
 *
 * and the order was identical in six consecutive runs, byte for byte, so it is
 * the registration order and not a hash.  They are the engine's own controller
 * for the HDevelop graphics windows, and they are therefore present whether or
 * not the script mentions them.
 *
 * The same measurement pins down -D.  On a normal (non threaded) run
 *
 *   hrun -D Foo=1 -c Foo script.hdev
 *
 * answers "  Error #21091: Access to an unknown global variable: " and exits
 * -1, because nothing declared Foo; while in threaded mode
 *
 *   hrun -t Worker -D gInfoPos=hello -d script.hdev
 *
 * answers gInfoPos : "hello".  So SetGlobal answers whether or not the name is
 * known, and the caller turns the false into #21091.
 *
 * Values live for the whole process, which is what "global" means, and the
 * host only enumerates them after every worker has been joined, so no lock is
 * taken here.
 *****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "HalconC.h"

#include "hengine.h"

#define ENG_MAX_GLOBALS 64
#define ENG_MAX_GLOBALS_VEC 32

typedef struct EngGlobal
{
  char*  name;
  Htuple tup;
} EngGlobal;

static EngGlobal g_globals[ENG_MAX_GLOBALS];
static int       g_global_count;
static int       g_global_ready;

/* Registration order, taken from the six-run measurement above. */
static char const* const g_builtin_globals[] = {
  "gAlphaDeselected",
  "gDispObjOffset",
  "gInfoDecor",
  "gInfoPos",
  "gIsSinglePose",
  "gLabelsDecor",
  "gTerminationButtonLabel",
  "gTitleDecor",
  "gTitlePos",
  "gUsesOpenGL"
};

static void EngGlobalEnsure(void)
{
  size_t i;

  if (g_global_ready)
    return;
  g_global_ready = 1;
  for (i = 0; i < sizeof(g_builtin_globals) / sizeof(g_builtin_globals[0]); i++)
  {
    g_globals[g_global_count].name = _strdup(g_builtin_globals[i]);
    g_globals[g_global_count].tup  = (Htuple)HCTUPLE_INITIALIZER;
    g_global_count++;
  }
}

static EngGlobal* EngGlobalFind(char const* name)
{
  int i;

  if (name == NULL)
    return NULL;
  for (i = 0; i < g_global_count; i++)
    if (g_globals[i].name != NULL && strcmp(g_globals[i].name, name) == 0)
      return &g_globals[i];
  return NULL;
}

int EngGlobalCtrlVarCount(void)
{
  EngGlobalEnsure();
  return g_global_count;
}

char const* EngGlobalCtrlVarName(int index)
{
  EngGlobalEnsure();
  if (index < 0 || index >= g_global_count)
    return NULL;
  return g_globals[index].name;
}

Htuple const* EngPeekGlobalTuple(char const* name)
{
  EngGlobal* g;

  EngGlobalEnsure();
  g = EngGlobalFind(name);
  return g != NULL ? &g->tup : NULL;
}

bool EngSetGlobalTuple(char const* name, Htuple const* value)
{
  EngGlobal* g;

  EngGlobalEnsure();
  g = EngGlobalFind(name);
  if (g == NULL || value == NULL)
    return false;
  F_destroy_tuple(&g->tup);
  F_copy_tuple(value, &g->tup);
  return true;
}

/* ---- global vectors ------------------------------------------------------
 *
 * `global object vector(1) NAME` declares a process wide vector. The C++ side
 * registers it so GetGlobalIconicVarDimension answers before Execute runs, and
 * the interpreter asks here for the declared length when it evaluates
 * NAME.length(). The values themselves stay with the engine.
 */
typedef struct EngGlobalVec
{
  char*    name;
  int      is_object;
  int      dim;  /* declared depth: `global tuple vector(2)` is dim 2 */
  int      len;  /* element count, filled when the values are published */
  Hkey*    keys; /* object vector contents, borrowed references */
  Htuple*  tups; /* tuple vector contents, one tuple per top level element */
} EngGlobalVec;

static EngGlobalVec g_vecs[ENG_MAX_GLOBALS_VEC];
static int          g_vec_count;

void EngDeclareGlobalVector(char const* name, int is_object, int dim)
{
  int i;

  if (name == NULL || name[0] == '\0' || dim < 1)
    return;
  for (i = 0; i < g_vec_count; i++)
    if (strcmp(g_vecs[i].name, name) == 0)
    {
      g_vecs[i].is_object = is_object;
      g_vecs[i].dim       = dim;
      return;
    }
  if (g_vec_count >= ENG_MAX_GLOBALS_VEC)
    return;
  g_vecs[g_vec_count].name      = _strdup(name);
  g_vecs[g_vec_count].is_object = is_object;
  g_vecs[g_vec_count].dim       = dim;
  g_vec_count++;
}

int EngGlobalVectorDim(char const* name, int* is_object)
{
  int i;

  if (name == NULL)
    return 0;
  for (i = 0; i < g_vec_count; i++)
    if (strcmp(g_vecs[i].name, name) == 0)
    {
      if (is_object != NULL)
        *is_object = g_vecs[i].is_object;
      return g_vecs[i].dim;
    }
  return 0;
}

int EngGlobalVectorLen(char const* name, int* is_object)
{
  int i;

  if (name == NULL)
    return 0;
  for (i = 0; i < g_vec_count; i++)
    if (strcmp(g_vecs[i].name, name) == 0)
    {
      if (is_object != NULL)
        *is_object = g_vecs[i].is_object;
      return g_vecs[i].len;
    }
  return 0;
}

/* The values themselves live with the C++ engine; it hands them over so the
   interpreter can answer NAME.at(i). A vector element is kept as a borrowed
   object key or a copied tuple, which is enough for the lifetime of a run. */
void EngSetGlobalObjectVectorKeys(char const* name, Hkey const* keys, int n)
{
  int i;

  if (name == NULL || n < 1)
    return;
  for (i = 0; i < g_vec_count; i++)
    if (strcmp(g_vecs[i].name, name) == 0)
    {
      int k;

      if (g_vecs[i].keys != NULL)
        free(g_vecs[i].keys);
      g_vecs[i].keys = (Hkey*)calloc((size_t)n, sizeof(Hkey));
      if (g_vecs[i].keys == NULL)
        return;
      for (k = 0; k < n; k++)
        g_vecs[i].keys[k] = keys != NULL ? keys[k] : NULL;
      g_vecs[i].len = n;
      return;
    }
}

void EngSetGlobalTupleVectorTuples(char const* name, Htuple const* tups, int n)
{
  int i;

  if (name == NULL || n < 1)
    return;
  for (i = 0; i < g_vec_count; i++)
    if (strcmp(g_vecs[i].name, name) == 0)
    {
      int k;

      if (g_vecs[i].tups != NULL)
      {
        for (k = 0; k < g_vecs[i].len; k++)
          F_destroy_tuple(&g_vecs[i].tups[k]);
        free(g_vecs[i].tups);
      }
      g_vecs[i].tups = (Htuple*)calloc((size_t)n, sizeof(Htuple));
      if (g_vecs[i].tups == NULL)
        return;
      for (k = 0; k < n; k++)
      {
        g_vecs[i].tups[k] = (Htuple)HCTUPLE_INITIALIZER;
        if (tups != NULL)
          F_copy_tuple(&tups[k], &g_vecs[i].tups[k]);
      }
      g_vecs[i].len = n;
      return;
    }
}

Hkey EngGlobalVectorKey(char const* name, int index)
{
  int i;

  for (i = 0; i < g_vec_count; i++)
    if (strcmp(g_vecs[i].name, name) == 0)
      return (g_vecs[i].keys != NULL && index >= 0 && index < g_vecs[i].len)
                 ? g_vecs[i].keys[index]
                 : NULL;
  return NULL;
}

Htuple const* EngGlobalVectorTuple(char const* name, int index)
{
  int i;

  for (i = 0; i < g_vec_count; i++)
    if (strcmp(g_vecs[i].name, name) == 0)
      return (g_vecs[i].tups != NULL && index >= 0 && index < g_vecs[i].len)
                 ? &g_vecs[i].tups[index]
                 : NULL;
  return NULL;
}
