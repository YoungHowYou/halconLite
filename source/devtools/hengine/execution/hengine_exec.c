/*****************************************************************************
 * hengine_exec.c -- interpreter for parsed HDevelop programs
 *****************************************************************************
 *
 * Expressions are evaluated by calling the tuple operators of the shipped
 * runtime (tuple_add, tuple_less, ...), so arithmetic, comparison and
 * string semantics are the measured ones instead of a re-implementation. The
 * built in functions below were established with hrun -d:
 *
 *   abs  min  max  sqrt  sin  cos  tan  atan  exp  log
 *   round (half away from zero: 2.5 -> 3, -2.5 -> -3)  int  real
 *   number  sum  mean  deg  rad  strlen
 *
 * Element access `t[i]` is 0 based: [1,2,3][1] is 2.
 *
 * Operator calls bind their arguments with the Hc* framework: input objects
 * with HcStoreIO, input control parameters with HcStoreICT, output control
 * parameters with HcInitOCT (zero copy: the operator writes straight into the
 * caller tuple), output objects with HcStoreOO, and HcCall runs the body.
 *
 *****************************************************************************/

#include <math.h>
#include <stdio.h>
#include <windows.h>
#include <stdlib.h>
#include <string.h>

#include "HalconC.h"

#include "hengine.h"
#include "hengine_internal.h"
#include "hprocpath.h"
#include "op_signatures.h"

#define ENG_MAX_CTRL 20

/* One external procedure file per name, and the shipped hrun resolves each
   unknown name once, so the count only has to cover what one run can call. */
#define ENG_MAX_EXT_PROGS 64
/* Names that were looked for and not found. Without this every `dev_display`
   of a 692 script corpus would walk the procedure tree again. */
#define ENG_MAX_PROC_MISS 1024

static char  g_procedure_path[2048];
static char* g_proc_miss[ENG_MAX_PROC_MISS];
static int   g_proc_miss_count;

/* ------------------------------------------------------------ variables */

typedef struct EngVar
{
  char*          name;
  bool           is_object;
  bool           defined;
  /* Declared because it sits in an output slot of an operator or procedure
     call.  Reading such a name before it received a value is #21061, while
     a name that only appears on the right hand side of an assignment reads
     back as the empty tuple (measured on `count_obj (x, n); m := n + 1`
     versus `q := never_seen + 1`). */
  bool           out_slot;
  Hobject        obj;
  Htuple         tup;
  /* When vec is not NULL the variable holds an HDevelop vector instead of a
     scalar: `global object vector(1) GObjectVector`, a procedure parameter
     declared with dimension="1", or a local built by X.at(i) := v. */
  void*          vec;
  /* A vector formal shares the actual's tree, and a vector handed in from the
     C++ layer belongs to the named vector table; neither may be freed when this
     variable goes away. Freeing them anyway is what corrupted the heap. */
  int            vec_borrowed;
  /* An object formal that shares the caller's key instead of holding a value of
     its own: overwriting or dropping it must not clear that key, or the caller
     loses the object it still refers to (#4051). */
  int            obj_borrowed;
  int            seq;
  int            frame;
  struct EngVar* next;
} EngVar;

/* ------------------------------------------------- process wide tables ---
 *
 * The interpreter keeps a few tables that belong to the process rather than to
 * one engine: the procedure-miss cache, the named vector table and the cached
 * global vector trees. HDevEngine allows several procedure calls to run in
 * parallel (producer_consumer runs a producer and a consumer thread at the same
 * time), and those tables were written without any lock -- the two threads
 * corrupted them as soon as both entered Execute.
 *
 * One recursive critical section covers them. It is never held across an
 * operator call, only around the table access itself.
 */
static CRITICAL_SECTION g_tables_lock;
static INIT_ONCE        g_tables_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK EngTablesInit(PINIT_ONCE once, PVOID param, PVOID* ctx)
{
  (void)once;
  (void)param;
  (void)ctx;
  InitializeCriticalSection(&g_tables_lock);
  return TRUE;
}

static void EngTablesEnter(void)
{
  InitOnceExecuteOnce(&g_tables_once, EngTablesInit, NULL, NULL);
  EnterCriticalSection(&g_tables_lock);
}

static void EngTablesLeave(void)
{
  LeaveCriticalSection(&g_tables_lock);
}

/* ------------------------------------------------------------ vectors */

/* An HDevelop vector is a tree: dimension n elements are dimension n-1
   vectors, and a dimension 0 vector is the leaf that carries one object or one
   tuple. The interpreter needs this because a procedure parameter may be
   declared dimension="1"/"2", and `X.at(i)` has to answer either an object or a
   tuple depending on the declaration. */
typedef struct EngVec EngVec;
struct EngVec
{
  int     dim;
  int     len;
  int     is_object;
  EngVec* kids;   /* dim > 0, len entries */
  Hobject obj;    /* dim == 0 */
  Htuple  tup;    /* dim == 0 */
};

static EngVec* EngVecNew(int dim, int is_object)
{
  EngVec* v = (EngVec*)calloc(1, sizeof(EngVec));

  if (v == NULL)
    return NULL;
  v->dim       = dim;
  v->is_object = is_object;
  v->tup       = (Htuple)HCTUPLE_INITIALIZER;
  return v;
}

/* Children live INSIDE the parent's kids array (EngVecSlot reallocs one block),
   so a child must release its own subtree but never free itself -- freeing it
   would hand an interior address to free(), which is what corrupted the heap.
   Only the top level node, allocated by EngVecNew, is freed here. */
static void EngVecRelease(EngVec* v, int free_self)
{
  int i;

  if (v == NULL)
    return;
  for (i = 0; i < v->len; i++)
    EngVecRelease(&v->kids[i], 0);
  free(v->kids);
  v->kids = NULL;
  v->len  = 0;
  /* only a tuple leaf owns a tuple; an object leaf or an inner node does not */
  if (v->dim == 0 && !v->is_object)
    F_destroy_tuple(&v->tup);
  if (free_self)
    free(v);
}

static void EngVecFree(EngVec* v)
{
  EngVecRelease(v, 1);
}

/* Grow to hold `index`, filling gaps with empty lower dimension vectors. */
static EngVec* EngVecSlot(EngVec* v, int index)
{
  if (v == NULL || index < 0)
    return NULL;
  if (v->dim <= 0)
    return NULL;
  if (index >= v->len)
  {
    EngVec* grown = (EngVec*)realloc(v->kids,
                                     (size_t)(index + 1) * sizeof(EngVec));
    int i;

    if (grown == NULL)
      return NULL;
    v->kids = grown;
    for (i = v->len; i <= index; i++)
    {
      memset(&v->kids[i], 0, sizeof(EngVec));
      v->kids[i].dim       = v->dim - 1;
      v->kids[i].is_object = v->is_object;
      v->kids[i].tup       = (Htuple)HCTUPLE_INITIALIZER;
    }
    v->len = index + 1;
  }
  return &v->kids[index];
}

/* Vectors handed in from the C++ layer for one procedure call. The engine keeps
   them by name because a formals-only view is not enough: the C++ side sets
   InputObjectVector before Execute runs. */
#define ENG_MAX_NAMED_VECS 32
typedef struct EngNamedVec
{
  char*   name;
  EngVec* vec;
} EngNamedVec;

static EngNamedVec g_named_vecs[ENG_MAX_NAMED_VECS];
static int         g_named_vec_count;

static void EngNamedVecSet(char const* name, int is_object, int dim, int n,
                           Hkey const* keys, Htuple const* tups)
{
  int i;
  int k;

  if (name == NULL || n < 1)
    return;
  EngTablesEnter();
  for (i = 0; i < g_named_vec_count; i++)
    if (strcmp(g_named_vecs[i].name, name) == 0)
      break;
  if (i == g_named_vec_count)
  {
    if (g_named_vec_count >= ENG_MAX_NAMED_VECS)
    {
      EngTablesLeave();
      return;
    }
    g_named_vecs[i].name = _strdup(name);
    g_named_vecs[i].vec  = NULL;
    g_named_vec_count++;
  }
  EngVecFree(g_named_vecs[i].vec);
  g_named_vecs[i].vec = NULL;
  {
    EngVec* v = EngVecNew(dim > 0 ? dim : 1, is_object);

    if (v == NULL)
    {
      g_named_vecs[i].vec = NULL;
      return;
    }
    if (dim > 1)
    {
      /* Multi dimensional input arrives as the leaf tuples of the top level
         elements; wrap each one in its own 1-dimensional sub vector. */
      EngVecSlot(v, n - 1);
      for (k = 0; k < n; k++)
      {
        EngVec* sub = EngVecSlot(&v->kids[k], 0);

        if (sub == NULL)
          continue;
        if (is_object)
          sub->obj = (Hobject)(keys != NULL ? keys[k] : NULL);
        else if (tups != NULL)
          F_copy_tuple(&tups[k], &sub->tup);
      }
    }
    else
    {
      EngVecSlot(v, n - 1);
      for (k = 0; k < n; k++)
      {
        if (is_object)
          v->kids[k].obj = (Hobject)(keys != NULL ? keys[k] : NULL);
        else if (tups != NULL)
          F_copy_tuple(&tups[k], &v->kids[k].tup);
      }
    }
    g_named_vecs[i].vec = v;
  }
  EngTablesLeave();
}

void EngSetNamedObjectVector(char const* name, Hkey const* keys, int n,
                             int dim)
{
  EngNamedVecSet(name, 1, dim, n, keys, NULL);
}

void EngSetNamedTupleVector(char const* name, Htuple const* tups, int n,
                            int dim)
{
  EngNamedVecSet(name, 0, dim, n, NULL, tups);
}

static EngVar* EngFindVar(EngEngine* eng, char const* name);

/* Read a vector variable back for the C++ layer. The leaves are copied into the
   caller's arrays (object keys borrowed, tuples copied); the return value is the
   element count. */
static EngVec* EngVecOfVar(EngEngine* eng, char const* name)
{
  EngVar* v;

  if (eng == NULL || name == NULL)
    return NULL;
  v = EngFindVar(eng, name);
  if (v == NULL)
    return NULL;
  return (EngVec*)v->vec;
}

int EngVectorDim(EngEngine* eng, char const* name)
{
  EngVec* v = EngVecOfVar(eng, name);

  return v != NULL ? v->dim : 0;
}

static EngVec* EngVecLeafAt(EngVec* v, int i)
{
  EngVec* leaf = &v->kids[i];
  int     d;

  for (d = v->dim; d > 1; d--)
  {
    if (leaf->len <= 0)
      return NULL;
    leaf = &leaf->kids[0];
  }
  return leaf;
}

int EngReadObjectVectorKeys(EngEngine* eng, char const* name, Hkey* out,
                            int cap)
{
  EngVec* v = EngVecOfVar(eng, name);
  int     n;
  int     i;

  if (v == NULL)
    return 0;
  if (v->dim > 0 && v->len == 0)
    return 0;
  n = v->len;
  for (i = 0; i < n && i < cap && out != NULL; i++)
  {
    EngVec* leaf = EngVecLeafAt(v, i);

    out[i] = (leaf != NULL && leaf->is_object) ? leaf->obj : (Hkey)NULL;
  }
  return n;
}

int EngReadTupleVectorTuples(EngEngine* eng, char const* name, Htuple* out,
                             int cap)
{
  EngVec* v = EngVecOfVar(eng, name);
  int     n;
  int     i;

  if (v == NULL)
    return 0;
  n = v->len;
  for (i = 0; i < n && i < cap && out != NULL; i++)
  {
    EngVec* leaf = EngVecLeafAt(v, i);

    if (leaf == NULL)
      continue;
    out[i] = (Htuple)HCTUPLE_INITIALIZER;
    F_copy_tuple(&leaf->tup, &out[i]);
  }
  return n;
}

static EngVec* EngNamedVecGet(char const* name)
{
  int i;

  if (name == NULL)
    return NULL;
  for (i = 0; i < g_named_vec_count; i++)
    if (strcmp(g_named_vecs[i].name, name) == 0)
      return g_named_vecs[i].vec;
  return NULL;
}

/* Walk an index chain; missing intermediate slots are created. */
static EngVec* EngVecWalk(EngVec* v, int const* idx, int n)
{
  int k;

  for (k = 0; k < n; k++)
  {
    v = EngVecSlot(v, idx[k]);
    if (v == NULL)
      return NULL;
  }
  return v;
}

static void EngVecSetTupleLeaf(EngVec* leaf, Htuple const* value)
{
  if (leaf == NULL || value == NULL)
    return;
  F_destroy_tuple(&leaf->tup);
  leaf->tup = (Htuple)HCTUPLE_INITIALIZER;
  F_copy_tuple(value, &leaf->tup);
}

enum
{
  RUN_NORMAL = 0,
  RUN_BREAK,
  RUN_CONTINUE,
  RUN_RETURN,
  RUN_ERROR
};

struct EngEngine
{
  EngProgram* prog;
  EngVar*     vars;
  bool        trace;
  bool        pedantic; /* hrun -P: an unresolvable statement is an error */
  bool        undefined; /* last EngEval yielded an undefined variable */
  char        proc_name[128];
  EngStmt const* cur_stmt;
  bool        nested; /* the last failure happened inside a callee */
  int         current_line;
  int         status;
  int         switch_seq; /* > 0 while a non integer switch runs its blocks in
                             source order; `break` is ignored there */
  int         call_depth;
  int         frame;
  int         var_seq;
  long long   thread_seq; /* par_start handles in the sequential builtin model */
  Herror      err;
  char        message[256];
  char        short_msg[96]; /* the text the shipped engine prints after the
                                line number, before " in procedure" */
  /* the exception that a `catch` clause will receive; filled by EngFail and by
     `throw`, consumed and reset by EngExecTry */
  bool        exc_valid;
  /* the failure came from inside a par_start "thread": the shipped engine runs
     such a body on its own thread, where a failure is NOT catchable by an
     enclosing try (measured with bin/hrun.exe).  EngExecTry therefore lets it
     unwind instead of running the catch branch. */
  bool        exc_hard;
  bool        exc_user; /* the value came from `throw`, keep it verbatim */
  Herror      exc_code;
  Herror      exc_sub;
  int         exc_line;
  char        exc_op[128];
  char        exc_proc[128];
  char        exc_detail[512];
  Htuple      exc_value;
  /* external procedures, parsed on demand from the procedure path and kept
     for the rest of the run (shipped hrun loads each file once) */
  EngProgram* ext[ENG_MAX_EXT_PROGS];
  int         ext_count;
  volatile long stop_requested;
  volatile long pause_requested;
  /* Objects replaced by an operator output while the producing call is still
     live.  They cannot be clear_obj'ed from pass 2: a nested operator call
     made while the outer call instance is still referenced reuses that
     instance without resetting its creator (the shipped semantics), so the
     nested call would dispatch the outer operator again.  They are released
     after HcPostCall, once the instance is back to refcount 0. */
  Hobject     pending_obj_clear[32];
  int         pending_obj_clear_n;
};

bool EngEval(EngEngine* eng, EngExpr const* e, Htuple* out);

static void EngFailOperator(EngEngine* eng, char const* label, Herror err);

static bool EngBuiltinParallelName(char const* name);

/* ------------------------------------------------------------- helpers */

/* The name the shipped engine prints after the line: the operator for a call,
   `assign` / `assign_at` for an assignment, the keyword for control flow. */
static char const* EngStmtOperatorName(EngStmt const* st)
{
  if (st == NULL)
    return "";
  switch (st->kind)
  {
    case ST_ASSIGN:
      return (st->lhs_index != NULL || st->lhs_from != NULL) ? "assign_at"
                                                            : "assign";
    case ST_CALL:
      return st->name != NULL ? st->name : "";
    case ST_IF:
    case ST_ELSEIF:
      return "if";
    case ST_FOR:
      return "for";
    case ST_WHILE:
      return "while";
    case ST_REPEAT:
      return "repeat";
    case ST_THROW:
      return "throw";
    default:
      return "";
  }
}

static void EngFail(EngEngine* eng, Herror err, char const* text)
{
  eng->err      = err;
  eng->status   = RUN_ERROR;
  eng->exc_valid = true;
  eng->exc_user  = false;
  eng->exc_hard  = false;
  eng->exc_code  = err;
  eng->exc_sub   = 21000; /* "LITE operator error", the code of the last
                             line of the detail chain */
  eng->exc_line  = eng->cur_stmt != NULL ? eng->cur_stmt->line : -1;
  snprintf(eng->exc_op, sizeof(eng->exc_op), "%s",
           EngStmtOperatorName(eng->cur_stmt));
  snprintf(eng->exc_proc, sizeof(eng->exc_proc), "%s", eng->proc_name);
  /* A failed operator call carries no text of its own: the shipped runtime
     prints the message of the code, and so do we. */
  snprintf(eng->exc_detail, sizeof(eng->exc_detail), "%s",
           text != NULL ? text : "");
  snprintf(eng->short_msg, sizeof(eng->short_msg), "LITE operator error");
  /* HTS_OPFAIL_LOG also receives engine-level failures: a procedure error (a
     missing output object, a failed call) is not an operator, so without this
     the log stops at the last successful operator and the reason is lost. */
  {
    char const* lp = getenv("HTS_OPFAIL_LOG");

    if (lp != NULL && lp[0] != 0)
    {
      FILE* f = fopen(lp, "a");

      if (f != NULL)
      {
        fprintf(f, "engfail proc=%s line=%lld op=%s err=%d text=%s\n",
                eng->proc_name, (long long)eng->exc_line, eng->exc_op, (int)err,
                text != NULL ? text : "");
        fclose(f);
      }
    }
  }
  if (text != NULL)
  {
    strncpy(eng->message, text, sizeof(eng->message) - 1);
    eng->message[sizeof(eng->message) - 1] = '\0';
  }
}

/* Record an out-of-range tuple access in HTS_OPFAIL_LOG: the value and the
   tuple length name the failing expression, which the operator name alone does
   not (the access happens while the arguments are evaluated). */
static void EngLogIndexMiss(EngEngine* eng, INT4_8 k, INT4_8 num)
{
  char const* lp = getenv("HTS_OPFAIL_LOG");
  FILE*       f;

  if (lp == NULL || lp[0] == 0)
    return;
  f = fopen(lp, "a");
  if (f == NULL)
    return;
  fprintf(f, "tupleidx k=%lld num=%lld proc=%s op=%s\n", (long long)k,
          (long long)num, eng != NULL ? eng->proc_name : "",
          eng != NULL ? eng->exc_op : "");
  fclose(f);
}

static EngVar* EngFindVar(EngEngine* eng, char const* name)
{
  EngVar* v;

  for (v = eng->vars; v != NULL; v = v->next)
    if (strcmp(v->name, name) == 0)
      return v;
  return NULL;
}

static EngVar* EngDefineVar(EngEngine* eng, char const* name)
{
  EngVar* v = EngFindVar(eng, name);

  if (v != NULL)
    return v;
  v = (EngVar*)calloc(1, sizeof(EngVar));
  if (v == NULL)
  {
    EngFail(eng, H_MSG_FAIL, "out of memory");
    return NULL;
  }
  v->name = (char*)malloc(strlen(name) + 1);
  if (v->name == NULL)
  {
    free(v);
    EngFail(eng, H_MSG_FAIL, "out of memory");
    return NULL;
  }
  strcpy(v->name, name);
  v->tup   = (Htuple)HCTUPLE_INITIALIZER;
  v->seq   = eng->var_seq++;
  v->frame = eng->frame;
  v->next  = eng->vars;
  eng->vars = v;
  return v;
}

static void EngSetVarTuple(EngEngine* eng, EngVar* v, Htuple const* value)
{
  (void)eng;
  if (v->is_object)
  {
    if (v->obj != (Hobject)0 && !v->obj_borrowed)
      (void)clear_obj(v->obj);
    v->is_object     = false;
    v->obj           = (Hobject)0;
    v->obj_borrowed  = 0;
  }
  F_destroy_tuple(&v->tup);
  v->tup = (Htuple)HCTUPLE_INITIALIZER;
  F_copy_tuple(value, &v->tup);
  v->defined = true;
}

/* ------------------------------------------------------- element access */

static void EngMakeLong(Htuple* t, INT4_8 v) { F_create_tuple_i(t, (Hlong)v); }

static void EngMakeDouble(Htuple* t, double v) { F_create_tuple_d(t, v); }

static void EngMakeString(Htuple* t, char const* s)
{
  F_create_tuple_s(t, s != NULL ? s : "");
}

/* 0 empty, 1 long, 2 double, 3 string, 4 mixed, 5 handle, -1 unsupported */
static int EngValKind(Htuple const* t)
{
  if (t->num == 0)
    return 0;
  switch (t->val.type)
  {
    case INT_PAR:    return 1;
    case DOUBLE_PAR: return 2;
    case STRING_PAR: return 3;
    case MIXED_PAR:  return 4;
    case HANDLE_PAR: return 5;
    default:         return -1;
  }
}

/* Kind of one element: the whole-tuple kind for a homogeneous tuple, the
 * per-element flag for a mixed one.  Reading through EngElemLong on a mixed
 * tuple picks the integer slot of the Hcpar union, which silently turns a
 * string element into 0 -- that is why the setter has to be chosen per element
 * and not from EngValKind of the whole tuple. */
static int EngElemKind(Htuple const* t, INT4_8 i)
{
  if (t->val.type == MIXED_PAR)
  {
    if (i < 0 || i >= t->num)
      return 0;
    switch (t->elem.cpar[i].type)
    {
      case INT_PAR:    return 1;
      case DOUBLE_PAR: return 2;
      case STRING_PAR: return 3;
      case HANDLE_PAR: return 5;
      default:         return 0;
    }
  }
  return EngValKind(t);
}

static INT4_8 EngElemLong(Htuple const* t, INT4_8 i)
{
  if (t->val.type == INT_PAR)
    return t->elem.l[i];
  if (t->val.type == DOUBLE_PAR)
    return (INT4_8)t->elem.d[i];
  if (t->val.type == MIXED_PAR)
  {
    Hcpar const* e = t->elem.cpar + i;
    if (e->type == INT_PAR)
      return e->par.l;
    if (e->type == DOUBLE_PAR)
      return (INT4_8)e->par.d;
  }
  return 0;
}

static double EngElemDouble(Htuple const* t, INT4_8 i)
{
  if (t->val.type == DOUBLE_PAR)
    return t->elem.d[i];
  if (t->val.type == INT_PAR)
    return (double)t->elem.l[i];
  if (t->val.type == MIXED_PAR)
  {
    Hcpar const* e = t->elem.cpar + i;
    if (e->type == DOUBLE_PAR)
      return e->par.d;
    if (e->type == INT_PAR)
      return (double)e->par.l;
  }
  return 0.0;
}

static char const* EngElemString(Htuple const* t, INT4_8 i)
{
  if (t->val.type == STRING_PAR)
    return t->elem.s[i];
  if (t->val.type == MIXED_PAR)
  {
    Hcpar const* e = t->elem.cpar + i;
    if (e->type == STRING_PAR)
      return e->par.s;
  }
  return NULL;
}

static Hphandle EngElemHandle(Htuple const* t, INT4_8 i)
{
  if (t->val.type == HANDLE_PAR)
    return t->val.par.h;
  if (t->val.type == MIXED_PAR)
  {
    Hcpar const* e = t->elem.cpar + i;
    if (e->type == HANDLE_PAR)
      return e->par.h;
  }
  return (Hphandle)NULL;
}

static double EngFirstDouble(Htuple const* t) { return EngElemDouble(t, 0); }

/* A condition must evaluate to exactly one control value; the shipped engine
   reports #21067 for an empty or multi element condition tuple. */
static bool EngCondOk(EngEngine* eng, Htuple const* t)
{
  if (t->num == 1)
    return true;
  /* the shipped engine prints this one as the short text only */
  EngFail(eng, 21067, "");
  return false;
}

/* A tuple is true when its first element is a non-zero number; a non empty
   string tuple is true as well. */
static bool EngTruth(Htuple const* t)
{
  int kind = EngValKind(t);

  if (kind <= 0)
    return false;
  if (kind == 1 || kind == 2 || kind == 4)
    return EngFirstDouble(t) != 0.0;
  return true;
}/* ---------------------------------------------------------- evaluation */

/* Run one tuple operator through the C call framework.
 *
 * The T_ wrappers of the tuple domain are still generated stubs in this build,
 * so the engine drives the framework itself: HcPreCall with the operator id of
 * the generated signature table, HcStoreICT for the inputs, HcInitOCT for the
 * single output (zero copy, the operator writes into the caller tuple), HcCall
 * to run the body and HcStoreOCT to finish it. */
/* Every HcPostCall in this file passes H_MSG_OK, including the ones on error
 * paths.  HcPostCall is not only a deallocator: the shipped halconc.dll
 * forwards a non-OK status into its low level error channel, whose default
 * do_low_error is "message_box".  The result was a modal "LITE error #nnnn"
 * dialog that blocked the process instead of the catchable engine exception
 * the engine is about to build from the same code.  Measured: tuple_real
 * rejects a string ("1.5") with #1201 and open_file with a missing directory
 * with #5215; both popped the dialog and hung hrun until the error paths were
 * switched to H_MSG_OK.  The error code itself is still carried by EngFail /
 * EngFailOperator / EngFailCall, so nothing about reporting is lost. */
static bool EngCallOpId(EngEngine* eng, int32_t opid, char const* label,
                        Htuple const* in, int n_in, Htuple* out)
{
  Hproc_handle proc = NULL;
  Herror       err;
  char         msg[192];
  int          i;

  *out = (Htuple)HCTUPLE_INITIALIZER;
  err  = HcPreCall((int)opid, &proc);
  if (err != H_MSG_OK || proc == NULL)
  {
    snprintf(msg, sizeof(msg), "cannot start '%s'", label);
    EngFail(eng, err, msg);
    return false;
  }
  for (i = 0; i < n_in; i++)
  {
    err = HcStoreICT(proc, i, &in[i]);
    if (err != H_MSG_OK)
    {
      snprintf(msg, sizeof(msg), "cannot bind argument %d of '%s'", i + 1,
               label);
      HcPostCall(proc, H_MSG_OK);
      EngFail(eng, err, msg);
      return false;
    }
  }
  HcInitOCT(proc, 0, out);
  err = HcCall(proc);
  if (err == H_MSG_OK)
    err = HcStoreOCT(proc, 0, out, err);
  HcPostCall(proc, H_MSG_OK);
  if (err != H_MSG_OK)
  {
    EngFailOperator(eng, label, err);
    return false;
  }
  return true;
}

/* A failing tuple operator inside an expression is reported by the shipped
   engine as a three line detail chain, and the exception carries 1301 in [0]
   with the inner code in [1]. Measured with `v := t[9]` and `t[-1] := 5`. */
/* The host installs the runtime's error table here (see EngSetErrorTextLookup),
   which is how the engine reproduces the detail line the shipped runtime prints:
   measured #1301 -> "Wrong value of control parameter 1", #4051 -> "Image data
   management: object has been deleted already", #5200 -> "File not found". */
/* halcon.dll (hlib/ext/exthli.cpp): the per-thread copy HSetErrText keeps, which
   is how an extension package's reason survives the call context. */
extern char const* HtsExtLastErrText(void);
/* halcon.dll (hlib/host/hlibenv.c): the HSetExtendedErrorInfo record, which the
   packages in this tree use because it takes the proc handle. */
extern INT4_8 HtsGetExtendedErrorInfo(Hproc_handle proc, char* text,
                                      size_t cap);

static EngErrorTextFn g_error_text = NULL;

void EngSetErrorTextLookup(EngErrorTextFn fn) { g_error_text = fn; }

static char const* EngErrorText(Herror err)
{
  char const* text = (g_error_text != NULL) ? g_error_text((int)err) : NULL;

  if (text != NULL)
    return text;
  switch ((int)err)
  {
    case 1301: return "Wrong value of control parameter 1";
    case 1302: return "Wrong value of control parameter 2";
    case 1303: return "Wrong value of control parameter 3";
    case 1201: return "Wrong type of control parameter 1";
    case 1402: return "Wrong number of values of control parameter 2";
    case 1403: return "Wrong number of values of control parameter 3";
    default:   return NULL;
  }
}

static void EngFailOperator(EngEngine* eng, char const* label, Herror err)
{
  if (label != NULL && strncmp(label, "tuple_", 6) == 0 && err >= 1201 &&
      err <= 1450)
  {
    /* An out of range index or a bad operand type inside an expression is
       wrapped by the shipped engine: the exception reports 1301 in [0] and the
       real code in [1], the detail chain reads head first, and the uncaught
       report prints it tail first without the head (measured: w9, w17 for the
       index cases, and 1 / 0, 1.0 / 0.0, 'abc' / 0 for the arithmetic ones). */
    char        detail[512];
    char        caught[512];
    char const* inner = EngErrorText(err);
    char const* op    = label + 6;

    snprintf(detail, sizeof(detail),
             "Internal operation in expression failed\n%s\nin operation: %s",
             inner != NULL ? inner : "", op);
    snprintf(caught, sizeof(caught), "error in operation: '%s'\n%s", op,
             inner != NULL ? inner : "");
    EngFail(eng, 1301, caught);
    snprintf(eng->short_msg, sizeof(eng->short_msg),
             "Internal operation in expression failed");
    eng->exc_sub = err;
    snprintf(eng->exc_detail, sizeof(eng->exc_detail), "%s", detail);
    return;
  }
  EngFail(eng, err, "LITE operator error");
}

/* A failed operator call. The line the shipped runtime prints after the colon
   is the message of the error code, but element 3 of the exception tuple stays
   the constant "LITE operator error" -- the two are different (measured:
   `get_dict_param (D, 'zzz', [], R)` prints "Wrong value of control parameter
   2" while Exception[3] is "LITE operator error"). */
/* `extra` carries a text the runtime could still read while the call context was
   alive -- extension package operators keep their reason in the proc error-text
   slot (HSetErrText) and HcPostCall tears that context down, so the caller reads
   it first and hands it here. */
static void EngFailCall(EngEngine* eng, Herror err, char const* extra)
{
  char const* text = (extra != NULL && extra[0] != 0) ? extra : EngErrorText(err);

  EngFail(eng, err, text != NULL ? text : "LITE operator error");
  snprintf(eng->exc_detail, sizeof(eng->exc_detail), "LITE operator error");
}

/* Operator name of a binary operator code. */
static char const* EngBinaryOpName(int op)
{
  switch (op)
  {
    case ENG_OP_PLUS:    return "tuple_add";
    case ENG_OP_MINUS:   return "tuple_sub";
    case ENG_OP_STAR:    return "tuple_mult";
    case ENG_OP_SLASH:   return "tuple_div";
    case ENG_OP_PERCENT: return "tuple_mod";
    case ENG_OP_LT:      return "tuple_less";
    case ENG_OP_LE:      return "tuple_less_equal";
    case ENG_OP_GT:      return "tuple_greater";
    case ENG_OP_GE:      return "tuple_greater_equal";
    case ENG_OP_EQ:      return "tuple_equal";
    case ENG_OP_BAND:    return "tuple_band";
    case ENG_OP_BOR:     return "tuple_bor";
    case ENG_OP_BXOR:    return "tuple_bxor";
    case ENG_OP_EQ_ELEM: return "tuple_equal_elem";
    case ENG_OP_NE_ELEM: return "tuple_not_equal_elem";
    case ENG_OP_LT_ELEM: return "tuple_less_elem";
    case ENG_OP_LE_ELEM: return "tuple_less_equal_elem";
    case ENG_OP_GT_ELEM: return "tuple_greater_elem";
    case ENG_OP_GE_ELEM: return "tuple_greater_equal_elem";
    case ENG_OP_NE:      return "tuple_not_equal";
    case ENG_OP_AND:     return "tuple_and";
    case ENG_OP_OR:      return "tuple_or";
    default:             return NULL;
  }
}

/* `i + 1` and `N <= 0` inside a loop are the interpreter's hottest operations,
   and each one used to cost a complete operator frame (HcPreCall .. HcPostCall,
   measured at 18 us on this build) even for two one element tuples. The plain
   numeric cases are answered here instead. The rules are copied from the tuple
   domain so the fast path and the operator cannot drift apart:

     hlib/tuple/tuple_arith.c  a single long operand pair keeps the long type,
                               everything else (including element wise long
                               against long) becomes double; tuple_div and
                               tuple_mod truncate long operands and reject a zero
                               divisor
     hlib/tuple/tuple_cmp.c    an element wise comparison broadcasts a single
                               element and always answers longs, and a whole
                               tuple comparison answers one long
                               lexicographically
     hlib/tuple/tuple_list.c   and/or broadcast the same way and answer longs

   Anything outside these shapes -- a string element, a mixed block, a length
   mismatch, a zero divisor -- returns false and the caller uses the operator,
   so the error report the shipped runtime prints stays exactly the same. */
static double EngNumAt(Htuple const* t, INT4_8 i)
{
  return (t->val.type == DOUBLE_PAR) ? t->elem.d[i] : (double)t->elem.l[i];
}

static bool EngFastNumeric(int op, Htuple const* a, Htuple const* b,
                           Htuple* out)
{
  INT4_8 n;
  INT4_8 i;
  bool   a_br;
  bool   b_br;
  bool   cmp;
  bool   lg;

  if (a == NULL || b == NULL || out == NULL)
    return false;
  if (a->val.type != INT_PAR && a->val.type != DOUBLE_PAR)
    return false;
  if (b->val.type != INT_PAR && b->val.type != DOUBLE_PAR)
    return false;
  if (a->num < 1 || b->num < 1)
    return false;
  if (a->num == b->num)
  {
    n    = a->num;
    a_br = false;
    b_br = false;
  }
  else if (a->num == 1)
  {
    n    = b->num;
    a_br = true;
    b_br = false;
  }
  else if (b->num == 1)
  {
    n    = a->num;
    a_br = false;
    b_br = true;
  }
  else
    return false;

  /* The whole tuple comparison used by `if`, `while` and `until` answers one
     long and is lexicographic (hlib/tuple/tuple_cmp.c HtsCompare). Two scalars
     are the case a loop condition hits a million times. */
  if ((op == ENG_OP_LT || op == ENG_OP_LE || op == ENG_OP_GT ||
       op == ENG_OP_GE || op == ENG_OP_EQ || op == ENG_OP_NE) &&
      a->num == 1 && b->num == 1)
  {
    double av = EngNumAt(a, 0);
    double bv = EngNumAt(b, 0);
    int    c  = (av < bv) ? -1 : ((av > bv) ? 1 : 0);
    int    r;

    switch (op)
    {
      case ENG_OP_EQ: r = (c == 0); break;
      case ENG_OP_NE: r = (c != 0); break;
      case ENG_OP_GT: r = (c > 0); break;
      case ENG_OP_LT: r = (c < 0); break;
      case ENG_OP_GE: r = (c >= 0); break;
      default:        r = (c <= 0); break;
    }
    F_create_tuple_i(out, (Hlong)r);
    return true;
  }
  cmp = false;
  lg  = false;
  switch (op)
  {
    case ENG_OP_EQ_ELEM:
    case ENG_OP_NE_ELEM:
    case ENG_OP_LT_ELEM:
    case ENG_OP_LE_ELEM:
    case ENG_OP_GT_ELEM:
    case ENG_OP_GE_ELEM: cmp = true; break;
    case ENG_OP_AND:
    case ENG_OP_OR:      lg = true; break;
    case ENG_OP_PLUS:
    case ENG_OP_MINUS:
    case ENG_OP_STAR:
    case ENG_OP_SLASH:
    case ENG_OP_PERCENT: break;
    default:             return false;
  }

  if (cmp)
  {
    F_create_tuple_type(out, (Hlong)n, INT_PAR);
    for (i = 0; i < n; i++)
    {
      double av = EngNumAt(a, a_br ? 0 : i);
      double bv = EngNumAt(b, b_br ? 0 : i);
      int    r;

      switch (op)
      {
        case ENG_OP_EQ_ELEM: r = (av == bv); break;
        case ENG_OP_NE_ELEM: r = (av != bv); break;
        case ENG_OP_LT_ELEM: r = (av < bv); break;
        case ENG_OP_LE_ELEM: r = (av <= bv); break;
        case ENG_OP_GT_ELEM: r = (av > bv); break;
        default:             r = (av >= bv); break;
      }
      F_set_i(out, (Hlong)r, (Hlong)i);
    }
    return true;
  }
  if (lg)
  {
    F_create_tuple_type(out, (Hlong)n, INT_PAR);
    for (i = 0; i < n; i++)
    {
      INT4_8 av = (INT4_8)EngNumAt(a, a_br ? 0 : i);
      INT4_8 bv = (INT4_8)EngNumAt(b, b_br ? 0 : i);
      INT4_8 r  = (op == ENG_OP_AND) ? ((av != 0) && (bv != 0))
                                     : ((av != 0) || (bv != 0));

      F_set_i(out, (Hlong)r, (Hlong)i);
    }
    return true;
  }
  if (op == ENG_OP_SLASH || op == ENG_OP_PERCENT)
  {
    for (i = 0; i < n; i++)
      if (EngNumAt(b, b_br ? 0 : i) == 0.0)
        return false; /* a zero divisor is the operator's error to report */
  }
  /* the operator keeps the long type only for a single long pair */
  if (n == 1 && a->val.type == INT_PAR && b->val.type == INT_PAR)
  {
    INT4_8 av = a->elem.l[0];
    INT4_8 bv = b->elem.l[0];
    INT4_8 r;

    switch (op)
    {
      case ENG_OP_PLUS:    r = (INT4_8)((double)av + (double)bv); break;
      case ENG_OP_MINUS:   r = (INT4_8)((double)av - (double)bv); break;
      case ENG_OP_STAR:    r = (INT4_8)((double)av * (double)bv); break;
      case ENG_OP_SLASH:   r = av / bv; break;
      default:             r = av % bv; break;
    }
    F_create_tuple_i(out, (Hlong)r);
    return true;
  }
  F_create_tuple_type(out, (Hlong)n, DOUBLE_PAR);
  for (i = 0; i < n; i++)
  {
    double av = EngNumAt(a, a_br ? 0 : i);
    double bv = EngNumAt(b, b_br ? 0 : i);
    double r;

    switch (op)
    {
      case ENG_OP_PLUS:    r = av + bv; break;
      case ENG_OP_MINUS:   r = av - bv; break;
      case ENG_OP_STAR:    r = av * bv; break;
      case ENG_OP_SLASH:   r = av / bv; break;
      default:             r = (bv == 0.0) ? 0.0 : fmod(av, bv); break;
    }
    F_set_d(out, r, (Hlong)i);
  }
  return true;
}

/* Built in function name -> tuple operator name. Only the functions that the
   shipped hrun accepted are listed; each one was measured with hrun -d. */
static char const* EngBuiltinOpName(char const* n)
{
  if (n == NULL)
    return NULL;
  if (strcmp(n, "abs") == 0)    return "tuple_abs";
  if (strcmp(n, "min") == 0)    return "tuple_min";
  if (strcmp(n, "max") == 0)    return "tuple_max";
  if (strcmp(n, "sqrt") == 0)   return "tuple_sqrt";
  if (strcmp(n, "sin") == 0)    return "tuple_sin";
  if (strcmp(n, "cos") == 0)    return "tuple_cos";
  if (strcmp(n, "tan") == 0)    return "tuple_tan";
  if (strcmp(n, "atan") == 0)   return "tuple_atan";
  if (strcmp(n, "exp") == 0)    return "tuple_exp";
  if (strcmp(n, "log") == 0)    return "tuple_log";
  if (strcmp(n, "round") == 0)  return "tuple_round";
  if (strcmp(n, "int") == 0)    return "tuple_int";
  if (strcmp(n, "real") == 0)   return "tuple_real";
  if (strcmp(n, "number") == 0) return "tuple_number";
  if (strcmp(n, "sum") == 0)    return "tuple_sum";
  if (strcmp(n, "mean") == 0)   return "tuple_mean";
  if (strcmp(n, "median") == 0) return "tuple_median";
  if (strcmp(n, "remove") == 0) return "tuple_remove";
  if (strcmp(n, "is_string_elem") == 0) return "tuple_is_string_elem";
  if (strcmp(n, "deg") == 0)    return "tuple_deg";
  if (strcmp(n, "rad") == 0)    return "tuple_rad";
  if (strcmp(n, "strlen") == 0) return "tuple_strlen";
  /* list_image_files (procedures/general/list_image_files.hdvp) calls
     split(HalconImages,';') to break the image directory list apart. */
  if (strcmp(n, "split") == 0) return "tuple_split";
  /* matching_deformed_bulb.hdev uses regexp_match(Files[i],'none') == 'none' */
  if (strcmp(n, "regexp_match") == 0) return "tuple_regexp_match";
  if (strcmp(n, "regexp_select") == 0) return "tuple_regexp_select";
  if (strcmp(n, "regexp_replace") == 0) return "tuple_regexp_replace";
  if (strcmp(n, "regexp_test") == 0) return "tuple_regexp_test";
  /* file_exists is an operator (opid 1639) that HDevelop also allows in the
     expression form file_exists(Path); list_image_files uses it that way. */
  if (strcmp(n, "file_exists") == 0) return "file_exists";
if (strcmp(n, "strstr") == 0) return "tuple_strstr";
  /* HDevelop spells the const generators with a gen_ prefix: the shipped hrun
     accepts gen_tuple_const(6, 348) and answers six 348s (apply_metrology_model
     calls it on its third line). */
  if (strcmp(n, "gen_tuple_const") == 0) return "tuple_gen_const";
  /* The rest of the built in functions the shipped hrun accepts; each name was
     run through `hrun -d` before it was added, and a name it rejects would make
     the engine keep a line the shipped one drops. */
  if (strcmp(n, "find") == 0)      return "tuple_find";
  if (strcmp(n, "ord") == 0)       return "tuple_ord";
  if (strcmp(n, "chr") == 0)       return "tuple_chr";
  if (strcmp(n, "sort") == 0)      return "tuple_sort";
  if (strcmp(n, "ceil") == 0)      return "tuple_ceil";
  if (strcmp(n, "floor") == 0)     return "tuple_floor";
  if (strcmp(n, "asin") == 0)      return "tuple_asin";
  if (strcmp(n, "acos") == 0)      return "tuple_acos";
  if (strcmp(n, "atan2") == 0)     return "tuple_atan2";
  if (strcmp(n, "log10") == 0)     return "tuple_log10";
  if (strcmp(n, "type") == 0)      return "tuple_type";
  if (strcmp(n, "type_elem") == 0) return "tuple_type_elem";
  if (strcmp(n, "is_number") == 0) return "tuple_is_number";
  if (strcmp(n, "is_string") == 0) return "tuple_is_string";
  if (strcmp(n, "is_int") == 0)    return "tuple_is_int";
  if (strcmp(n, "is_real") == 0)   return "tuple_is_real";
  if (strcmp(n, "is_handle") == 0) return "tuple_is_handle";
  if (strcmp(n, "bnot") == 0)      return "tuple_bnot";
  if (strcmp(n, "min2") == 0)      return "tuple_min2";
  if (strcmp(n, "max2") == 0)      return "tuple_max2";
  /* |t| is HDevelop sugar for tuple_length, which the table has */
  if (strcmp(n, "tuple_length") == 0) return "tuple_length";
  if (strcmp(n, "rand") == 0) return "tuple_rand";
  if (strcmp(n, "sort_index") == 0) return "tuple_sort_index";
  return NULL;
}

static bool EngCallByName(EngEngine* eng, char const* opname,
                          Htuple const* in, int n_in, Htuple* out)
{
  HOpSig const* sig;
  char          msg[160];

  if (opname == NULL)
  {
    EngFail(eng, H_MSG_FAIL, "unsupported operator");
    return false;
  }
  sig = HOpSigFind(opname);
  if (sig == NULL)
  {
    snprintf(msg, sizeof(msg), "operator '%s' is not in the table", opname);
    EngFail(eng, 9055, msg);
    return false;
  }
  return EngCallOpId(eng, sig->opid, opname, in, n_in, out);
}

/* ---- string concatenation ------------------------------------------------ */

/* In HDevelop `+` concatenates when either operand holds a string, which is
 * *not* what the tuple_add operator does (the operator answers 0.0 for strings,
 * see baseline/tuple_ops.txt). Measured with hrun -d:
 *     'ab' + 'cd'      -> "abcd"
 *     'ab' + 1         -> "ab1"
 *     ['a','b'] + 'c'  -> ["ac","bc"]
 * A long element prints with %lld, a real with %g ("1.5", "0.1", "1e+20", and
 * "2" for 2.0). */
static bool EngAnyString(Htuple const* t)
{
  INT4_8 i;

  if (t->num <= 0)
    return false;
  if (t->val.type == STRING_PAR)
    return true;
  if (t->val.type != MIXED_PAR)
    return false;
  for (i = 0; i < t->num; i++)
    if (t->elem.cpar[i].type == STRING_PAR)
      return true;
  return false;
}

static char const* EngElemText(Htuple const* t, INT4_8 i, char* buf,
                               size_t bufsize)
{
  char const* s = EngElemString(t, i);

  if (s != NULL)
    return s;
  if (t->val.type == INT_PAR ||
      (t->val.type == MIXED_PAR &&
       t->elem.cpar[i].type == INT_PAR))
    snprintf(buf, bufsize, "%lld", (long long)EngElemLong(t, i));
  else
    snprintf(buf, bufsize, "%g", EngElemDouble(t, i));
  return buf;
}

static bool EngAddStrings(EngEngine* eng, Htuple const* a, Htuple const* b,
                          Htuple* out)
{
  INT4_8 n    = a->num > b->num ? a->num : b->num;
  bool   a_br = (a->num == 1);
  bool   b_br = (b->num == 1);
  char** parts;
  INT4_8 i;

  if (a->num > 1 && b->num > 1 && a->num != b->num)
  {
    EngFail(eng, H_MSG_FAIL, "tuple lengths do not match for '+'");
    return false;
  }
  /* measured with the shipped runtime: any concatenation with an empty tuple
   * is empty ('a' + [], [] + ',', [] + [] all answer an empty tuple) */
  if (a->num == 0 || b->num == 0)
  {
    F_create_tuple(out, 0);
    return true;
  }
  parts = (char**)calloc((size_t)n, sizeof(char*));
  if (parts == NULL)
  {
    EngFail(eng, H_MSG_FAIL, "out of memory");
    return false;
  }
  for (i = 0; i < n; i++)
  {
    char        bufa[64];
    char        bufb[64];
    char const* sa = EngElemText(a, a_br ? 0 : i, bufa, sizeof(bufa));
    char const* sb = EngElemText(b, b_br ? 0 : i, bufb, sizeof(bufb));
    size_t      la = strlen(sa);
    size_t      lb = strlen(sb);

    parts[i] = (char*)malloc(la + lb + 1);
    if (parts[i] == NULL)
    {
      INT4_8 k;
      for (k = 0; k < i; k++)
        free(parts[k]);
      free(parts);
      EngFail(eng, H_MSG_FAIL, "out of memory");
      return false;
    }
    memcpy(parts[i], sa, la);
    memcpy(parts[i] + la, sb, lb + 1);
  }
  F_create_tuple_type(out, (Hlong)n, STRING_PAR);
  for (i = 0; i < n; i++)
    F_set_s(out, parts[i], i);
  for (i = 0; i < n; i++)
    free(parts[i]);
  free(parts);
  return true;
}

static bool EngEvalBinary(EngEngine* eng, EngExpr const* e, Htuple* out)
{
  Htuple in[2];
  bool   ok;

  in[0] = (Htuple)HCTUPLE_INITIALIZER;
  in[1] = (Htuple)HCTUPLE_INITIALIZER;

  if (!EngEval(eng, e->a, &in[0]))
    return false;
  if (!EngEval(eng, e->b, &in[1]))
  {
    F_destroy_tuple(&in[0]);
    return false;
  }
  if (e->op == ENG_OP_PLUS && (EngAnyString(&in[0]) || EngAnyString(&in[1])))
    ok = EngAddStrings(eng, &in[0], &in[1], out);
  else if (EngFastNumeric(e->op, &in[0], &in[1], out))
    ok = true;
  else
    ok = EngCallByName(eng, EngBinaryOpName(e->op), in, 2, out);
  F_destroy_tuple(&in[0]);
  F_destroy_tuple(&in[1]);
  return ok;
}

static bool EngEvalUnary(EngEngine* eng, EngExpr const* e, Htuple* out)
{
  Htuple in   = (Htuple)HCTUPLE_INITIALIZER;
  bool   ok;

  if (!EngEval(eng, e->a, &in))
    return false;
  ok = EngCallByName(eng, e->op == 'n' ? "tuple_not" : "tuple_neg", &in, 1,
                     out);
  F_destroy_tuple(&in);
  return ok;
}

/* One dictionary read inside an expression.  The shipped engine ends the run
   with 21012 when the key is neither a string nor an integer, and when the key
   names no entry; its detail line is the generic "Wrong value of control
   parameter 2" and the specific text goes to the extended error channel
   (measured: `D.['zz']` and `D.[1.5]`).  A standalone `get_dict_tuple` call
   instead skips the statement silently, which the operator layer already
   reproduces by answering the empty tuple, so this check belongs here and not
   in HtsOpGetDictTuple. */
static bool EngDictLookup(EngEngine* eng, Htuple const* dict, Htuple const* key,
                          Htuple* out)
{
  static char const bad[] = "LITE error: Wrong value of control parameter 2";
  Htuple            in[3];
  Htuple            exists = (Htuple)HCTUPLE_INITIALIZER;
  int               kind;

  if (key->num != 1)
  {
    EngFail(eng, 21012, bad);
    return false;
  }
  kind = EngElemKind(key, 0);
  if (kind != 1 && kind != 3)
  {
    EngFail(eng, 21012, bad);
    return false;
  }
  in[0] = *dict;
  F_create_tuple_s(&in[1], "key_exists");
  in[2] = *key;
  if (!EngCallByName(eng, "get_dict_param", in, 3, &exists))
  {
    F_destroy_tuple(&in[1]);
    return false;
  }
  F_destroy_tuple(&in[1]);
  if (exists.num != 1 || EngElemLong(&exists, 0) == 0)
  {
    F_destroy_tuple(&exists);
    EngFail(eng, 21012, bad);
    return false;
  }
  F_destroy_tuple(&exists);
  in[1] = *key;
  return EngCallByName(eng, "get_dict_tuple", in, 2, out);
}

static bool EngDictGetMulti(EngEngine* eng, Htuple const* base,
                            Htuple const* keys, Htuple* out);

/* ---- vector expressions ------------------------------------------------
 *
 * `X.length()` and `X.at(i)` are the two ways a script touches a vector. The
 * parser turns them into _vec_length / _vec_at calls with the receiver as the
 * first argument, so the interpreter resolves the receiver here.
 */

/* Trees for the global vectors. A procedure may declare an output vector
   formal fed by a global vector; the formal has to share the tree the global
   variable owns, otherwise a write lands in a copy that is freed straight away.
   The trees are rebuilt whenever the C++ layer republishes the contents. */
#define ENG_MAX_GTREES 32
typedef struct EngGlobalTree
{
  char*   name;
  EngVec* tree;
} EngGlobalTree;

static EngGlobalTree g_gtrees[ENG_MAX_GTREES];
static int            g_gtree_count;

static EngVec* EngGlobalTreeOf(char const* name)
{
  int     i;
  int     len;
  int     dim;
  int     is_object = 0;
  EngVec* v;

  if (name == NULL)
    return NULL;
  EngTablesEnter();
  for (i = 0; i < g_gtree_count; i++)
    if (strcmp(g_gtrees[i].name, name) == 0)
    {
      EngVec* hit = g_gtrees[i].tree;

      EngTablesLeave();
      return hit;
    }
  len = EngGlobalVectorLen(name, &is_object);
  dim = EngGlobalVectorDim(name, NULL);
  if (len <= 0 || dim < 1)
    return NULL;
  /* Build to the DECLARED depth: `global tuple vector(2) GTupleVector` is a
     two dimensional vector, so GTupleVector.at(i) has to answer a one
     dimensional sub vector whose [0] is the leaf the example reads. A fixed
     depth 1 left at(i) answering a leaf and at(i).at(0) raising 21099. */
  v = EngVecNew(dim, is_object);
  if (v == NULL)
    return NULL;
  EngVecSlot(v, len - 1);
  for (i = 0; i < len; i++)
  {
    EngVec* leaf = &v->kids[i];

    if (dim > 1)
    {
      leaf = EngVecSlot(leaf, 0);
      if (leaf == NULL)
        continue;
    }
    if (is_object)
      leaf->obj = (Hobject)EngGlobalVectorKey(name, i);
    else
    {
      Htuple const* t = EngGlobalVectorTuple(name, i);

      if (t != NULL)
        F_copy_tuple(t, &leaf->tup);
    }
  }
  if (g_gtree_count < ENG_MAX_GTREES)
  {
    g_gtrees[g_gtree_count].name = _strdup(name);
    g_gtrees[g_gtree_count].tree = v;
    g_gtree_count++;
  }
  EngTablesLeave();
  return v;
}

/* The C++ layer republished a global vector: drop the cached trees. */
void EngGlobalVectorsInvalidate(void)
{
  int i;

  EngTablesEnter();
  for (i = 0; i < g_gtree_count; i++)
  {
    EngVecFree(g_gtrees[i].tree);
    free(g_gtrees[i].name);
  }
  g_gtree_count = 0;
  EngTablesLeave();
}

/* The vector a name refers to. A local keeps its tree in the variable; a global
   vector carries its contents in the engine side table, so a borrowed tree is
   rebuilt from there on demand. The caller owns `*owned` and has to free it. */
static EngVec* EngVecOfName(EngEngine* eng, char const* name, EngVec** owned)
{
  EngVar* v;

  *owned = NULL;
  if (name == NULL)
    return NULL;
  v = EngFindVar(eng, name);
  if (v != NULL && v->vec != NULL)
    return (EngVec*)v->vec;
  {
    EngVec* named = EngNamedVecGet(name);

    if (named != NULL)
      return named;
  }
  /* A `global ... vector` declaration pre-declares the name in the frame, so it
     exists but carries no tree. Only a local that really holds a value shadows
     the global; otherwise the engine owned tree answers. It is borrowed for the
     duration of the access: a copy would be freed right after the read, and an
     output vector formal would then write into a dead tree instead of the
     global variable. */
  if (v != NULL && v->defined)
    return NULL;
  return EngGlobalTreeOf(name);
}

/* Resolve `X`, `X.at(i)` and `X.at(i).at(j)` to the addressed leaf. Missing
   intermediate slots are created. `owned` receives a tree the caller must free
   when the receiver was a global vector. */
static EngVec* EngVecResolve(EngEngine* eng, EngExpr const* e, EngVec** owned)
{
  *owned = NULL;
  if (e == NULL)
    return NULL;
  if (e->kind == EX_VAR)
    return EngVecOfName(eng, e->name, owned);
  if (e->kind == EX_CALL_FN && e->name != NULL &&
      strcmp(e->name, "_vec_at") == 0 && e->argc >= 2)
  {
    EngVec* parent = EngVecResolve(eng, e->args[0], owned);
    Htuple  idx    = (Htuple)HCTUPLE_INITIALIZER;
    EngVec* slot;

    if (parent == NULL)
      return NULL;
    if (!EngEval(eng, e->args[1], &idx))
      return NULL;
    slot = EngVecSlot(parent, (int)EngElemLong(&idx, 0));
    F_destroy_tuple(&idx);
    return slot;
  }
  return NULL;
}

static bool EngEvalVecLength(EngEngine* eng, EngExpr const* e, Htuple* out)
{
  EngVec* owned = NULL;
  EngVec* v;

  if (e->argc < 1)
  {
    EngFail(eng, H_MSG_FAIL, "_vec_length takes one argument");
    return false;
  }
  v = EngVecResolve(eng, e->args[0], &owned);
  if (v == NULL)
  {
    /* An undeclared name behaves like an empty vector. */
    F_create_tuple_i(out, 0);
    return true;
  }
  F_create_tuple_i(out, (Hlong)v->len);
  EngVecFree(owned);
  return true;
}

static bool EngEvalVecAt(EngEngine* eng, EngExpr const* e, Htuple* out)
{
  EngVec* owned = NULL;
  EngVec* leaf;

  if (e->argc < 2)
  {
    EngFail(eng, H_MSG_FAIL, "_vec_at takes two arguments");
    return false;
  }
  leaf = EngVecResolve(eng, e, &owned);
  if (leaf == NULL)
  {
    EngFail(eng, 21099, "vector element does not exist");
    EngVecFree(owned);
    return false;
  }
  if (leaf->is_object)
  {
    /* Reading an object element as a tuple is not meaningful. The value is
       fetched with EngEvalObjectExpr where an object is expected. */
    EngFail(eng, 21099, "vector element holds an object, not a tuple");
    EngVecFree(owned);
    return false;
  }
  F_copy_tuple(&leaf->tup, out);
  EngVecFree(owned);
  return true;
}

/* Evaluate an expression that has to yield an object: a plain object variable
   or a vector element that holds one. */
static bool EngEvalObjectExpr(EngEngine* eng, EngExpr const* e, Hobject* out)
{
  *out = (Hobject)0;
  if (e == NULL)
    return false;
  if (e->kind == EX_VAR)
  {
    EngVar* v = EngFindVar(eng, e->name);

    if (v == NULL || !v->defined)
      return false;
    if (v->vec != NULL)
      return false;
    if (!v->is_object)
      return false;
    *out = v->obj;
    return true;
  }
  if (e->kind == EX_CALL_FN && e->name != NULL &&
      strcmp(e->name, "_vec_at") == 0)
  {
    EngVec* owned = NULL;
    EngVec* leaf  = EngVecResolve(eng, e, &owned);

    if (leaf == NULL)
      return false;
    if (!leaf->is_object)
    {
      EngVecFree(owned);
      return false;
    }
    *out = leaf->obj;
    /* The key is borrowed, exactly like an object actual parameter: a global
       vector keeps its keys for the whole run and a local one refers to a key
       the caller still owns. EngVecFree only releases the tree, never the keys. */
    EngVecFree(owned);
    return *out != (Hobject)0;
  }
  return false;
}

/* `sum (NeighGoodMask)` runs twice per pixel in test_jit_speedup.hdev, and going
   through the operator frame costs 18 us for nine values. The sum of a
   homogeneous numeric block is answered here; anything else (a mixed block, a
   string, another argument count) falls back to the operator. */
static bool EngFastTupleSum(Htuple const* t, Htuple* out)
{
  INT4_8 i;

  if (t == NULL || out == NULL)
    return false;
  if (t->val.type == INT_PAR)
  {
    INT4_8 acc = 0;

    for (i = 0; i < t->num; i++)
      acc += t->elem.l[i];
    F_create_tuple_i(out, (Hlong)acc);
    return true;
  }
  if (t->val.type == DOUBLE_PAR)
  {
    double acc = 0.0;

    for (i = 0; i < t->num; i++)
      acc += t->elem.d[i];
    F_create_tuple_d(out, acc);
    return true;
  }
  return false;
}

static bool EngEvalCallFn(EngEngine* eng, EngExpr const* e, Htuple* out)
{
  Htuple in[2];
  bool   ok;
  char   msg[160];


  /* `dict{}` on the right hand side of an assignment */
  if (e->name != NULL && strcmp(e->name, "create_dict") == 0)
  {
    if (e->argc != 0)
    {
      EngFail(eng, H_MSG_FAIL, "dict{} takes no arguments");
      return false;
    }
    return EngCallByName(eng, "create_dict", NULL, 0, out);
  }
  /* `D.a` and `D.a.b`: a dotted read is a get_dict_tuple.  `D.[k1,k2]` walks
     the key tuple one element at a time -- the shipped engine issues one
     get_dict_tuple per key (its #21012 text names that operator) and joins the
     results, degenerating to a scalar when a single key survives. */
  if (e->name != NULL && strcmp(e->name, "_dict_get") == 0)
  {
    if (e->argc != 2)
    {
      EngFail(eng, H_MSG_FAIL, "a dict read takes a dictionary and a key");
      return false;
    }
    in[0] = (Htuple)HCTUPLE_INITIALIZER;
    in[1] = (Htuple)HCTUPLE_INITIALIZER;
    if (!EngEval(eng, e->args[0], &in[0]))
      return false;
    if (!EngEval(eng, e->args[1], &in[1]))
    {
      F_destroy_tuple(&in[0]);
      return false;
    }
    if (in[1].num == 0)
    {
      /* D.[[]] reads nothing at all and yields the empty tuple */
      F_destroy_tuple(&in[0]);
      F_destroy_tuple(&in[1]);
      F_create_tuple(out, 0);
      return true;
    }
    if (in[1].num > 1)
    {
      ok = EngDictGetMulti(eng, &in[0], &in[1], out);
      F_destroy_tuple(&in[0]);
      F_destroy_tuple(&in[1]);
      return ok;
    }
    ok = EngDictLookup(eng, &in[0], &in[1], out);
    F_destroy_tuple(&in[0]);
    F_destroy_tuple(&in[1]);
    return ok;
  }
  if (e->argc < 1)
  {
    EngFail(eng, H_MSG_FAIL, "built in functions take exactly one argument");
    return false;
  }
  {
    /* find, min2, max2 and atan2 take two arguments, so the whole argument
       list is forwarded instead of a single value.  The shipped hrun only
       accepts the curated names above in function form -- tuple_neg(8) and
       even neg(8) drop the line, measured with hrun -d -- so there is no
       fallback to the operator table here. */
    char const* opname = EngBuiltinOpName(e->name);
    Htuple*     args;
    int         i;

    if (opname == NULL)
    {
      snprintf(msg, sizeof(msg), "built in function '%s' is not available",
               e->name != NULL ? e->name : "?");
      EngFail(eng, 9055, msg);
      return false;
    }
    args = (Htuple*)calloc((size_t)e->argc, sizeof(Htuple));
    if (args == NULL)
    {
      EngFail(eng, H_MSG_FAIL, "out of memory");
      return false;
    }
    for (i = 0; i < e->argc; i++)
    {
      args[i] = (Htuple)HCTUPLE_INITIALIZER;
      if (!EngEval(eng, e->args[i], &args[i]))
      {
        int k;
        for (k = 0; k < i; k++)
          F_destroy_tuple(&args[k]);
        free(args);
        return false;
      }
    }
    /* HDevelop's gen_tuple_const takes (Length, Const) while the tuple
       operator behind it takes (Const, Length), so the tuple is built here
       instead of forwarding swapped arguments -- the value may be a long, a
       real or a string, and only the first two are handled this way.
       Measured on bin/hrun.exe: gen_tuple_const (6, 348) is six 348s,
       gen_tuple_const (348, 6) is 348 sixes, gen_tuple_const (3, 1.5) is
       three 1.5s. */
    if (strcmp(opname, "tuple_gen_const") == 0 && e->argc == 2 &&
        args[0].num == 1 && args[1].num == 1 &&
        (args[1].val.type == LONG_PAR || args[1].val.type == DOUBLE_PAR))
    {
      INT4_8 n = (args[0].val.type == DOUBLE_PAR)
                     ? (INT4_8)args[0].val.par.d
                     : (INT4_8)args[0].val.par.l;
      bool   is_real = (args[1].val.type == DOUBLE_PAR);
      INT4_8 k;

      if (n < 0)
        n = 0;
      if (n == 0)
        F_create_tuple(out, 0);
      else if (n == 1)
      {
        if (is_real)
          EngMakeDouble(out, args[1].val.par.d);
        else
          EngMakeLong(out, args[1].val.par.l);
      }
      else
      {
        /* Hcelem is a union of typed arrays: a LONG tuple is filled through
           elem.l, a real one through elem.d.  Writing through elem.cpar here
           would run past the end of the array (it crashed with 0xC0000374). */
        F_create_tuple_type(out, (Hlong)n, is_real ? DOUBLE_PAR : LONG_PAR);
        for (k = 0; k < n; k++)
        {
          if (is_real)
            out->elem.d[k] = args[1].val.par.d;
          else
            out->elem.l[k] = args[1].val.par.l;
        }
      }
      for (i = 0; i < e->argc; i++)
        F_destroy_tuple(&args[i]);
      free(args);
      return true;
    }
    ok = true;
    if (!(e->argc == 1 && e->name != NULL && strcmp(e->name, "sum") == 0 &&
          EngFastTupleSum(&args[0], out)))
      ok = EngCallByName(eng, opname, args, e->argc, out);
    for (i = 0; i < e->argc; i++)
      F_destroy_tuple(&args[i]);
    free(args);
  }
  return ok;
}

/* `t[a:b]` is select_range (t, a, b): both bounds are inclusive, and a range
 * that covers one element collapses to that element, exactly like t[a] does.
 * Measured with the shipped hrun: t[0:1] on [0,1,2,3] is [0, 1] and t[0:0] is
 * the scalar 0. */
/* `[a:b]` is the integer sequence a .. b with both ends included.  Measured:
 * [1:5] is [1,2,3,4,5], [0:0] is the scalar 0, and [3:1] is the empty tuple
 * rather than an error. */
/* [from:to] and [from:step:to].  The shipped engine lowers both to
   gen_sequence (from, to, step) and keeps the real type when any of the three
   is real -- measured on bin/hrun.exe:
     [1:3] -> [1,2,3]                [1:2:9] -> [1,3,5,7,9]
     [52:89:500] -> 6 members        [37:-1:1] -> 37 down to 1
     [1.5:3] -> [1.5,2.5]            [1:3.7] -> [1,2,3]
     [0:-2.5:-10] -> [0,-2.5,-5,-7.5,-10]      [3:1] and [3:-1] -> []
     [.1:.1] -> 0.1                  step 0 -> #1301 "control parameter 3" */
static bool EngEvalRange(EngEngine* eng, EngExpr const* e, Htuple* out)
{
  Htuple lo   = (Htuple)HCTUPLE_INITIALIZER;
  Htuple hi   = (Htuple)HCTUPLE_INITIALIZER;
  Htuple st   = (Htuple)HCTUPLE_INITIALIZER;
  double first;
  double last;
  double step = 1.0;
  double span;
  double n;
  bool   is_real;
  INT4_8 count;
  INT4_8 i;

  if (!EngEval(eng, e->a, &lo))
    return false;
  if (e->b != NULL && !EngEval(eng, e->b, &hi))
  {
    F_destroy_tuple(&lo);
    return false;
  }
  if (e->c != NULL && !EngEval(eng, e->c, &st))
  {
    F_destroy_tuple(&hi);
    F_destroy_tuple(&lo);
    return false;
  }

  is_real = EngElemKind(&lo, 0) == 2;
  if (e->b != NULL && EngElemKind(&hi, 0) == 2)
    is_real = true;
  if (e->c != NULL && EngElemKind(&st, 0) == 2)
    is_real = true;

  first = EngElemDouble(&lo, 0);
  last  = (e->b != NULL) ? EngElemDouble(&hi, 0) : first;
  if (e->c != NULL)
    step = EngElemDouble(&st, 0);

  F_destroy_tuple(&st);
  F_destroy_tuple(&hi);
  F_destroy_tuple(&lo);

  if (step == 0.0)
  {
    EngFailOperator(eng, "tuple_gen_sequence", 1303);
    return false;
  }
  if ((step > 0.0 && last < first) || (step < 0.0 && last > first))
  {
    F_create_tuple(out, 0);
    return true;
  }

  /* the member count that fits into [first, last] with this step */
  span  = (last - first) / step;
  n     = floor(span + 1e-9) + 1.0;
  count = (n > 0.0) ? (INT4_8)n : 0;
  if (count > 10000000)
  {
    EngFail(eng, H_MSG_FAIL, "range is too large");
    return false;
  }

  F_create_tuple_type(out, (Hlong)count, is_real ? DOUBLE_PAR : INT_PAR);
  for (i = 0; i < count; i++)
  {
    double v = first + (double)i * step;
    if (is_real)
      F_set_d(out, v, (Hlong)i);
    else
      F_set_i(out, (Hlong)(INT4_8)v, (Hlong)i);
  }
  return true;
}

static bool EngEvalSlice(EngEngine* eng, EngExpr const* e, Htuple* out)
{
  Htuple src  = (Htuple)HCTUPLE_INITIALIZER;
  Htuple from = (Htuple)HCTUPLE_INITIALIZER;
  Htuple to   = (Htuple)HCTUPLE_INITIALIZER;
  Htuple in[3];
  bool   ok;

  if (!EngEval(eng, e->a, &src))
    return false;
  if (!EngEval(eng, e->b, &from))
  {
    F_destroy_tuple(&src);
    return false;
  }
  if (e->c != NULL)
  {
    if (!EngEval(eng, e->c, &to))
    {
      F_destroy_tuple(&src);
      F_destroy_tuple(&from);
      return false;
    }
  }
  else
  {
    /* `t[a:]` runs to the last element */
    F_create_tuple_i(&to, (Hlong)src.num - 1);
  }

  in[0] = src;
  in[1] = from;
  in[2] = to;
  ok    = EngCallByName(eng, "tuple_select_range", in, 3, out);
  F_destroy_tuple(&src);
  F_destroy_tuple(&from);
  F_destroy_tuple(&to);
  return ok;
}

/* X{i} and X{a:b}.  Both are syntax, not callable operators -- writing
   `str_bit_select (S, 5, R)` or `substr (S, 0, 4, R)` blindly drops the line,
   the two names only show up in the error text.  Measured on bin/hrun.exe with
   S = 'abcdef':
     S{0} "a"   S{5} "f"   S{6} ""   S{7} ""   S{-1} #1301/1302
     S{[0,1]} #1301/1402 (the index must be a single value)
     S{0:3} "abcd"  -- b is inclusive, so the length is b-a+1
     S{4:2} ""   S{2:1} ""   (b < a is an empty result, not an error)
     S{0:6} S{6:6} S{0:99} S{0:-1} -> #1301/1303
     S{1.5:3} -> #1301/1302   (the position must be integral)
     U{0:2} with U = 42 -> #1301/1201 (the source must be a string) */
static bool EngEvalBrace(EngEngine* eng, EngExpr const* e, Htuple* out)
{
  Htuple src  = (Htuple)HCTUPLE_INITIALIZER;
  Htuple from = (Htuple)HCTUPLE_INITIALIZER;
  Htuple to   = (Htuple)HCTUPLE_INITIALIZER;
  char const* label = (e->c == NULL) ? "tuple_str_bit_select"
                                     : "tuple_substr";
  INT4_8      n;
  INT4_8      i;
  INT4_8      a;
  INT4_8      b      = 0;
  int         at     = 0;
  bool        sliced = (e->c != NULL);

  if (!EngEval(eng, e->a, &src))
    return false;
  if (!EngEval(eng, e->b, &from))
  {
    F_destroy_tuple(&src);
    return false;
  }
  if (e->c != NULL && !EngEval(eng, e->c, &to))
  {
    F_destroy_tuple(&from);
    F_destroy_tuple(&src);
    return false;
  }

  if (from.num != 1 || (e->c != NULL && to.num != 1))
  {
    EngFailOperator(eng, label, 1402);
    F_destroy_tuple(&to);
    F_destroy_tuple(&from);
    F_destroy_tuple(&src);
    return false;
  }
  if (EngElemKind(&from, 0) != 1 ||
      (e->c != NULL && EngElemKind(&to, 0) != 1))
  {
    EngFailOperator(eng, label, 1302);
    F_destroy_tuple(&to);
    F_destroy_tuple(&from);
    F_destroy_tuple(&src);
    return false;
  }
  a = EngElemLong(&from, 0);
  if (e->c != NULL)
    b = EngElemLong(&to, 0);
  n = src.num;
  if (a < 0)
  {
    EngFailOperator(eng, label, 1302);
    F_destroy_tuple(&to);
    F_destroy_tuple(&from);
    F_destroy_tuple(&src);
    return false;
  }
  if (e->c != NULL && b < 0)
  {
    EngFailOperator(eng, label, 1303);
    F_destroy_tuple(&to);
    F_destroy_tuple(&from);
    F_destroy_tuple(&src);
    return false;
  }

  F_create_tuple_type(out, (Hlong)n, STRING_PAR);
  for (i = 0; i < n; i++)
  {
    char const* text = EngElemString(&src, i);
    INT4_8   len;
    INT4_8   start;
    INT4_8   want;
    char*       buf;

    if (text == NULL)
    {
      EngFailOperator(eng, label, 1201);
      break;
    }
    len   = (INT4_8)strlen(text);
    start = a;
    want  = sliced ? (b - a + 1) : 1;
    if (sliced && b < a)
    {
      F_set_s(out, "", at++);
      continue;
    }
    if (start >= len)
    {
      if (!sliced)
      {
        F_set_s(out, "", at++);
        continue;
      }
      EngFailOperator(eng, label, 1303);
      break;
    }
    if (sliced && start + want > len)
    {
      EngFailOperator(eng, label, 1303);
      break;
    }
    buf = (char*)malloc((size_t)want + 1);
    if (buf == NULL)
    {
      EngFail(eng, H_MSG_FAIL, "out of memory");
      break;
    }
    memcpy(buf, text + start, (size_t)want);
    buf[want] = '\0';
    F_set_s(out, buf, at++);
    free(buf);
  }
  F_destroy_tuple(&to);
  F_destroy_tuple(&from);
  F_destroy_tuple(&src);
  if (at != n)
  {
    F_destroy_tuple(out);
    return false;
  }
  return true;
}

typedef struct EngElem
{
  int    kind; /* 1 long, 2 double, 3 string, 5 handle */
  Hlong  l;
  double d;
  char const* s;
  Hphandle h;
} EngElem;

static void EngReadElem(Htuple const* t, INT4_8 i, EngElem* out);
static bool EngBuildFromElems(EngEngine* eng, EngElem const* elem, int n,
                              Htuple* out);

static bool EngEvalIndex(EngEngine* eng, EngExpr const* e, Htuple* out)
{
  Htuple src = (Htuple)HCTUPLE_INITIALIZER;
  Htuple idx = (Htuple)HCTUPLE_INITIALIZER;
  Htuple in[2];
  Htuple sel = (Htuple)HCTUPLE_INITIALIZER;
  bool   ok;
  bool   borrowed = false;

  /* `T[i]` on a plain variable borrows its tuple instead of evaluating the
     operand. Evaluating copies the whole tuple, and a speedup benchmark
     (test_jit_speedup.hdev) indexes a 442368 element tuple once per image
     pixel, so the copy -- not the selection -- dominated the run. The tuple is
     only read here, so no ownership is taken. */
  if (e->a != NULL && e->a->kind == EX_VAR && e->a->name != NULL)
  {
    EngVar* v = EngFindVar(eng, e->a->name);

    if (v != NULL && v->defined && !v->is_object)
    {
      src      = v->tup;
      borrowed = true;
    }
  }
  if (!borrowed && !EngEval(eng, e->a, &src))
    return false;
  if (!EngEval(eng, e->b, &idx))
  {
    if (!borrowed) F_destroy_tuple(&src);
    return false;
  }
  /* `T[I]` takes one element, `T[Indices]` gathers: the shipped engine treats
     the bracketed expression as a tuple select, so tuple_shuffle's
     `Shuffled := Tuple[ShuffleIndices]` returns all elements reordered.
     An empty index tuple selects nothing. */
  if (idx.num == 0)
  {
    F_create_tuple(out, 0);
    if (!borrowed) F_destroy_tuple(&src);
    F_destroy_tuple(&idx);
    return true;
  }
  if (idx.num > 1)
  {
    /* Gather in place. Dispatching tuple_select costs a whole operator call per
       access, and a speedup benchmark (test_jit_speedup.hdev) reads 169
       neighbouring pixels per image pixel, so the dispatch dominated the run.
       The elements and their types are copied exactly like the single index
       case below. */
    INT4_8   cnt = (INT4_8)idx.num;
    EngElem* els = (EngElem*)malloc((size_t)cnt * sizeof(EngElem));
    INT4_8   i;
    bool     built;

    if (els == NULL)
    {
      if (!borrowed) F_destroy_tuple(&src);
      F_destroy_tuple(&idx);
      EngFail(eng, H_MSG_FAIL, "out of memory");
      return false;
    }
    for (i = 0; i < cnt; i++)
    {
      INT4_8 k = (INT4_8)EngElemLong(&idx, i);

      if (k < 0 || k >= (INT4_8)src.num)
      {
        free(els);
        if (!borrowed) F_destroy_tuple(&src);
        F_destroy_tuple(&idx);
        EngLogIndexMiss(eng, k, (INT4_8)src.num);
        EngFail(eng, 1302, "index out of range");
        return false;
      }
      EngReadElem(&src, k, &els[i]);
    }
    if (!borrowed) F_destroy_tuple(&src);
    F_destroy_tuple(&idx);
    built = EngBuildFromElems(eng, els, (int)cnt, out);
    free(els);
    return built;
  }
  {
    /* Single element access takes the element directly. Routing it through
       tuple_select costs a full operator dispatch per access, which is what the
       speedup example in test_jit_speedup.hdev measures: C[NeighOffs] runs once
       per neighbouring pixel. EngReadElem/EngBuildFromElems already implement
       the element copy for indexed assignment, so the value and its type come
       out exactly as tuple_select would answer them. */
    INT4_8  k = (INT4_8)EngElemLong(&idx, 0);
    EngElem one;

    F_destroy_tuple(&idx);
    if (k < 0 || k >= (INT4_8)src.num)
    {
      if (!borrowed) F_destroy_tuple(&src);
      EngLogIndexMiss(eng, k, (INT4_8)src.num);
      EngFail(eng, 1302, "index out of range");
      return false;
    }
    EngReadElem(&src, k, &one);
    if (!borrowed) F_destroy_tuple(&src);
    return EngBuildFromElems(eng, &one, 1, out);
  }
  F_create_tuple_type(&sel, 1, INT_PAR);
  F_set_i(&sel, (Hlong)EngElemLong(&idx, 0), 0);
  F_destroy_tuple(&idx);

  in[0] = src;
  in[1] = sel;
  ok    = EngCallByName(eng, "tuple_select", in, 2, out);
  if (!borrowed) F_destroy_tuple(&src);
  F_destroy_tuple(&sel);
  return ok;
}

/* Build a list literal. Elements of one type become a homogeneous tuple; a
   mixed list becomes a MIXED tuple, like the shipped runtime. */
static bool EngMakeList(EngEngine* eng, EngExpr const* e, Htuple* out)
{
  int     n = e->item_count;
  int     i;
  Htuple* parts;
  int     all_long   = 1;
  int     all_double = 1;
  int     all_string = 1;
  int     total      = 0;

  if (n == 0)
  {
    F_create_tuple(out, 0);
    return true;
  }

  parts = (Htuple*)calloc((size_t)n, sizeof(Htuple));
  if (parts == NULL)
  {
    EngFail(eng, H_MSG_FAIL, "out of memory");
    return false;
  }
  for (i = 0; i < n; i++)
  {
    int kind;
    parts[i] = (Htuple)HCTUPLE_INITIALIZER;
    if (!EngEval(eng, e->items[i], &parts[i]))
    {
      int k;
      for (k = 0; k < i; k++)
        F_destroy_tuple(&parts[k]);
      free(parts);
      return false;
    }
    kind = EngValKind(&parts[i]);
    if (kind < 0)
    {
      int k;
      for (k = 0; k <= i; k++)
        F_destroy_tuple(&parts[k]);
      free(parts);
      EngFail(eng, H_MSG_FAIL, "list element has an unsupported type");
      return false;
    }
    if (kind != 1)
      all_long = 0;
    if (kind != 2)
      all_double = 0;
    if (kind != 3)
      all_string = 0;
    total += (int)parts[i].num;
  }

  if (all_long || all_double)
  {
    int at = 0;
    F_create_tuple_type(out, total, all_long ? INT_PAR : DOUBLE_PAR);
    for (i = 0; i < n; i++)
    {
      INT4_8 k;
      for (k = 0; k < parts[i].num; k++)
      {
        if (all_long)
          F_set_i(out, (Hlong)EngElemLong(&parts[i], k), at);
        else
          F_set_d(out, EngElemDouble(&parts[i], k), at);
        at++;
      }
    }
  }
  else if (all_string)
  {
    int at = 0;
    F_create_tuple_type(out, total, STRING_PAR);
    for (i = 0; i < n; i++)
    {
      INT4_8 k;
      for (k = 0; k < parts[i].num; k++)
        F_set_s(out, EngElemString(&parts[i], k), at++);
    }
  }
  else
  {
    int at = 0;
    F_create_tuple_type(out, total, MIXED_PAR);
    for (i = 0; i < n; i++)
    {
      INT4_8 k;
      for (k = 0; k < parts[i].num; k++)
      {
        int ek = EngElemKind(&parts[i], k);

        if (ek == 3)
          F_set_s(out, EngElemString(&parts[i], k), at);
        else if (ek == 2)
          F_set_d(out, EngElemDouble(&parts[i], k), at);
        else if (ek == 5)
          F_set_h(out, EngElemHandle(&parts[i], k), at);
        else
          F_set_i(out, (Hlong)EngElemLong(&parts[i], k), at);
        at++;
      }
    }
  }

  for (i = 0; i < n; i++)
    F_destroy_tuple(&parts[i]);
  free(parts);
  return true;
}

/*===========================================================================*/
/*                       `expr $ 'spec'` formatting                          */
/*===========================================================================*/

/* The spec grammar and the type rules are recorded in hengine_internal.h next
 * to EX_FORMAT.  In short: a missing conversion is chosen from the operand
 * type (long -> d, double -> g, string -> s), the conversion must fit the
 * type, and a long may additionally use a floating conversion.  The work below
 * the spec is done by the C library, because that is what the shipped results
 * match. */
static bool EngIsIntConv(char c)
{
  return c == 'd' || c == 'i' || c == 'x' || c == 'X' || c == 'o' || c == 'u';
}

static bool EngIsFloatConv(char c)
{
  return c == 'f' || c == 'F' || c == 'e' || c == 'E' || c == 'g' || c == 'G';
}

/* The shipped runtime rounds a tie away from zero: -2.5$'.0f' is "-3" and
 * 2.5$'.1' is "3", while the C runtime this build links rounds ties to even
 * and answers "-2" and "2".  Pushing an exact tie one ulp away from zero makes
 * the C library produce the shipped digits, and leaves every non-tie alone. */
static double EngNudgeTie(double v, char conv, int has_prec, int prec)
{
  double scale;
  double scaled;
  int    e;

  if (v == 0.0 || !(v > -1e300 && v < 1e300))
    return v;
  if (conv == 'f' || conv == 'F' || conv == 'e' || conv == 'E')
    scale = pow(10.0, (double)(has_prec ? prec : 6));
  else
  {
    /* %g counts significant digits, so the scale depends on the magnitude */
    e     = (int)floor(log10(fabs(v)));
    scale = pow(10.0, (double)(e - (has_prec ? prec : 6) + 1));
  }
  scaled = v * scale;
  if (!(scaled > -1e18 && scaled < 1e18))
    return v;
  if (fabs(scaled - floor(scaled)) == 0.5)
    return nextafter(v, v > 0.0 ? 1e308 : -1e308);
  return v;
}

static bool EngApplyFormat(char const* spec, int kind, Hlong l, double d,
                           char const* str, char* buf, size_t bufsz)
{
  char  fmt[64];
  int   at = 0;
  int   prec = 6;
  int   has_prec = 0;
  char  conv = 0;
  char const* p;

  if (spec == NULL || buf == NULL || bufsz == 0)
    return false;
  /* an empty spec is not a format at all: the shipped engine drops `42$''`
     at compile time rather than printing the operand (measured) */
  if (spec[0] == '\0')
    return false;
  p = spec;

  fmt[at++] = '%';
  while (*p == '+' || *p == '-' || *p == ' ' || *p == '0' || *p == '#')
  {
    if (at >= (int)sizeof(fmt) - 12)
      return false;
    fmt[at++] = *p++;
  }
  while (*p >= '0' && *p <= '9')
  {
    if (at >= (int)sizeof(fmt) - 12)
      return false;
    fmt[at++] = *p++;
  }
  if (*p == '.')
  {
    has_prec = 1;
    prec     = 0;
    fmt[at++] = *p++;
    while (*p >= '0' && *p <= '9')
    {
      if (at >= (int)sizeof(fmt) - 12)
        return false;
      prec = prec * 10 + (*p - '0');
      fmt[at++] = *p++;
    }
  }
  if (*p != '\0')
    conv = *p++;
  if (*p != '\0')
    return false; /* trailing characters are not a valid spec */

  if (conv == '\0')
    conv = (kind == 1) ? 'd' : (kind == 2) ? 'g' : 's';

  if (kind == 1)
  {
    if (EngIsIntConv(conv))
    {
      /* Hlong is 64 bit, so the conversion needs the I64 size prefix */
      fmt[at++] = 'I';
      fmt[at++] = '6';
      fmt[at++] = '4';
      fmt[at++] = (conv == 'i') ? 'd' : conv;
      fmt[at]   = '\0';
      snprintf(buf, bufsz, fmt, (__int64)l);
      return true;
    }
    if (EngIsFloatConv(conv))
    {
      fmt[at++] = conv;
      fmt[at]   = '\0';
      snprintf(buf, bufsz, fmt,
               EngNudgeTie((double)l, conv, has_prec, prec));
      return true;
    }
    return false;
  }
  if (kind == 2)
  {
    if (!EngIsFloatConv(conv))
      return false;
    fmt[at++] = conv;
    fmt[at]   = '\0';
    snprintf(buf, bufsz, fmt, EngNudgeTie(d, conv, has_prec, prec));
    return true;
  }
  if (kind == 3)
  {
    if (conv != 's')
      return false;
    fmt[at++] = 's';
    fmt[at]   = '\0';
    snprintf(buf, bufsz, fmt, str != NULL ? str : "");
    return true;
  }
  return false;
}

static void EngFormatDescriptor(int kind, char const* spec, char* out, size_t n)
{
  char const* nm = (kind == 1) ? "long" : (kind == 2) ? "double" : "string";

  snprintf(out, n, "Wrong format specifier '%s' for a %s value",
           spec != NULL ? spec : "", nm);
}

static bool EngEvalFormat(EngEngine* eng, EngExpr const* e, Htuple* out)
{
  Htuple      src    = HCTUPLE_INITIALIZER;
  Htuple      spec_t = HCTUPLE_INITIALIZER;
  char        spec_buf[256];
  char const* spec = e->lit_s;
  int         kind;
  INT4_8      i;

  if (spec == NULL)
  {
    /* The spec came from an expression.  It has to be one string: several
       values report 1402 and a non string 1202, both with 'string' as the
       operation name (measured on bin/hrun.exe). */
    char const* s0;

    if (!EngEval(eng, e->b, &spec_t))
      return false;
    if (spec_t.num != 1)
    {
      EngFailOperator(eng, "tuple_string", 1402);
      F_destroy_tuple(&spec_t);
      return false;
    }
    s0 = EngElemString(&spec_t, 0);
    if (s0 == NULL)
    {
      EngFailOperator(eng, "tuple_string", 1202);
      F_destroy_tuple(&spec_t);
      return false;
    }
    if (strlen(s0) >= sizeof spec_buf)
    {
      F_destroy_tuple(&spec_t);
      EngFail(eng, H_MSG_FAIL, "format specifier is too long");
      return false;
    }
    memcpy(spec_buf, s0, strlen(s0) + 1);
    F_destroy_tuple(&spec_t);
    spec = spec_buf;
  }
  if (!EngEval(eng, e->a, &src))
    return false;
  kind = EngValKind(&src);
  if (kind == 0)
  {
    /* formatting the empty tuple yields the empty tuple */
    F_destroy_tuple(&src);
    *out = (Htuple)HCTUPLE_INITIALIZER;
    return true;
  }
  if (kind < 0 || kind == 4)
  {
    F_destroy_tuple(&src);
    EngFail(eng, H_MSG_FAIL,
            "The '$' operator needs a tuple of one element type");
    return false;
  }

  F_create_tuple_type(out, src.num, STRING_PAR);
  for (i = 0; i < src.num; i++)
  {
    char buf[1024];
    bool ok;

    if (kind == 1)
      ok = EngApplyFormat(spec, 1, (Hlong)EngElemLong(&src, i), 0.0, NULL,
                          buf, sizeof(buf));
    else if (kind == 2)
      ok = EngApplyFormat(spec, 2, 0, EngElemDouble(&src, i), NULL, buf,
                          sizeof(buf));
    else
      ok = EngApplyFormat(spec, 3, 0, 0.0, EngElemString(&src, i), buf,
                          sizeof(buf));
    if (!ok)
    {
      char msg[200];

      EngFormatDescriptor(kind, spec, msg, sizeof(msg));
      F_destroy_tuple(&src);
      F_destroy_tuple(out);
      *out = (Htuple)HCTUPLE_INITIALIZER;
      EngFail(eng, H_MSG_FAIL, msg);
      return false;
    }
    F_set_s(out, buf, i);
  }
  F_destroy_tuple(&src);
  return true;
}

bool EngEval(EngEngine* eng, EngExpr const* e, Htuple* out)
{
  *out = (Htuple)HCTUPLE_INITIALIZER;
  eng->undefined = false;

  switch (e->kind)
  {
    case EX_LIT:
      if (e->lit_kind == 0)
        EngMakeLong(out, e->lit_l);
      else if (e->lit_kind == 1)
        EngMakeDouble(out, e->lit_d);
      else
        EngMakeString(out, e->lit_s);
      return true;
    case EX_VAR:
    {
      EngVar* v = EngFindVar(eng, e->name);
      /* A name that was never seen becomes the empty tuple. A variable that
         exists because it sits in an output slot but never received a value
         is an error instead: measured with the shipped hrun, `count_obj (x,
         n)` on an unknown x leaves n declared, and `m := n + 1` then fails
         with #21061 while `q := never_seen + 1` succeeds with the empty
         tuple. */
      if (v == NULL)
      {
        v = EngDefineVar(eng, e->name);
        if (v == NULL)
          return false;
        EngSetVarTuple(eng, v, out);
        eng->undefined = true;
        return true;
      }
      if (!v->defined)
      {
        /* Only a name that was declared as an output slot reports #21061.
           A name pre-declared because an assignment reads it answers the
           empty tuple instead, which is what `q := never_seen + 1` does. */
        if (v->out_slot)
        {
          char msg[160];
          snprintf(msg, sizeof(msg),
                   "Control variable '%s' is not instantiated (no value)",
                   e->name != NULL ? e->name : "?");
          EngFail(eng, 21061, msg);
          return false;
        }
        EngSetVarTuple(eng, v, out);
        eng->undefined = true;
        return true;
      }
      /* `x := <object> + 1` yields the empty tuple in the shipped engine
         instead of failing. */
      if (v->is_object)
        return true;
      F_copy_tuple(&v->tup, out);
      return true;
    }
    case EX_LIST:
      return EngMakeList(eng, e, out);
    case EX_UNARY:
      return EngEvalUnary(eng, e, out);
    case EX_BINARY:
      return EngEvalBinary(eng, e, out);
    case EX_CALL_FN:
      if (e->name != NULL && strcmp(e->name, "_vec_length") == 0)
        return EngEvalVecLength(eng, e, out);
      if (e->name != NULL && strcmp(e->name, "_vec_at") == 0)
        return EngEvalVecAt(eng, e, out);
      return EngEvalCallFn(eng, e, out);
    case EX_INDEX:
      return EngEvalIndex(eng, e, out);
    case EX_FORMAT:
      return EngEvalFormat(eng, e, out);
    case EX_SLICE:
      return EngEvalSlice(eng, e, out);
    case EX_RANGE:
      return EngEvalRange(eng, e, out);
    case EX_BRACE:
      return EngEvalBrace(eng, e, out);
    default:
      EngFail(eng, H_MSG_FAIL, "unsupported expression");
      return false;
  }
}/* -------------------------------------------------- indexed assignment */

/* One element of the tuple being rebuilt. Strings are borrowed, never owned. */

static void EngReadElem(Htuple const* t, INT4_8 i, EngElem* out)
{
  out->l = 0;
  out->d = 0.0;
  out->s = NULL;
  out->h = (Hphandle)NULL;
  if (t->val.type == MIXED_PAR)
  {
    Hcpar const* e = t->elem.cpar + i;
    if (e->type == STRING_PAR)
    {
      out->kind = 3;
      out->s    = e->par.s;
    }
    else if (e->type == DOUBLE_PAR)
    {
      out->kind = 2;
      out->d    = e->par.d;
    }
    else if (e->type == HANDLE_PAR)
    {
      out->kind = 5;
      out->h    = e->par.h;
    }
    else
    {
      out->kind = 1;
      out->l    = e->par.l;
    }
    return;
  }
  switch (t->val.type)
  {
    case STRING_PAR:
      out->kind = 3;
      out->s    = t->elem.s[i];
      break;
    case DOUBLE_PAR:
      out->kind = 2;
      out->d    = t->elem.d[i];
      break;
    case HANDLE_PAR:
      out->kind = 5;
      out->h    = t->capacity == 0 ? t->val.par.h : t->elem.h[i];
      break;
    default:
      out->kind = 1;
      out->l    = t->elem.l[i];
      break;
  }
}

static bool EngBuildFromElems(EngEngine* eng, EngElem const* elem, int n,
                              Htuple* out)
{
  int all_long   = 1;
  int all_double = 1;
  int all_string = 1;
  int i;

  for (i = 0; i < n; i++)
  {
    if (elem[i].kind != 1)
      all_long = 0;
    if (elem[i].kind != 2)
      all_double = 0;
    if (elem[i].kind != 3)
      all_string = 0;
  }
  if (all_double)
    all_double = 1;
  if (n == 0)
  {
    F_create_tuple(out, 0);
    return true;
  }
  if (all_long || all_double)
  {
    F_create_tuple_type(out, (Hlong)n, all_long ? INT_PAR : DOUBLE_PAR);
    for (i = 0; i < n; i++)
    {
      if (all_long)
        F_set_i(out, elem[i].l, i);
      else
        F_set_d(out, elem[i].d, i);
    }
  }
  else if (all_string)
  {
    F_create_tuple_type(out, (Hlong)n, STRING_PAR);
    for (i = 0; i < n; i++)
      F_set_s(out, elem[i].s, i);
  }
  else
  {
    F_create_tuple_type(out, (Hlong)n, MIXED_PAR);
    for (i = 0; i < n; i++)
    {
      if (elem[i].kind == 3)
        F_set_s(out, elem[i].s, i);
      else if (elem[i].kind == 2)
        F_set_d(out, elem[i].d, i);
      else if (elem[i].kind == 5)
        F_set_h(out, elem[i].h, i);
      else
        F_set_i(out, elem[i].l, i);
    }
  }
  (void)eng;
  return true;
}

/* One-element tuple holding element i of a key tuple; a key tuple may mix
   integers and strings, so the element kind decides the setter. */
static void EngKeyAt(Htuple const* keys, INT4_8 i, Htuple* out)
{
  EngElem e;

  EngReadElem(keys, i, &e);
  if (e.kind == 3)
    F_create_tuple_s(out, e.s != NULL ? e.s : "");
  else if (e.kind == 2)
    F_create_tuple_d(out, e.d);
  else
    F_create_tuple_i(out, e.l);
}

static bool EngDictGetMulti(EngEngine* eng, Htuple const* base,
                            Htuple const* keys, Htuple* out)
{
  INT4_8  n     = keys->num;
  INT4_8  i;
  Htuple* parts = (Htuple*)calloc((size_t)n, sizeof(Htuple));
  EngElem* elem = NULL;
  int     total = 0;
  int     at    = 0;
  bool    ok    = false;
  char    msg[224];

  if (parts == NULL)
  {
    EngFail(eng, H_MSG_FAIL, "out of memory");
    return false;
  }
  for (i = 0; i < n; i++)
  {
    Htuple one = (Htuple)HCTUPLE_INITIALIZER;

    EngKeyAt(keys, i, &one);
    if (!EngDictLookup(eng, base, &one, &parts[i]))
    {
      F_destroy_tuple(&one);
      goto done;
    }
    F_destroy_tuple(&one);
    total += (int)parts[i].num;
  }
  if (total == 0)
  {
    F_create_tuple(out, 0);
    ok = true;
    goto done;
  }
  elem = (EngElem*)calloc((size_t)total, sizeof(EngElem));
  if (elem == NULL)
  {
    snprintf(msg, sizeof(msg), "out of memory");
    EngFail(eng, H_MSG_FAIL, msg);
    goto done;
  }
  for (i = 0; i < n; i++)
  {
    INT4_8 k;

    for (k = 0; k < parts[i].num; k++)
      EngReadElem(&parts[i], k, &elem[at++]);
  }
  ok = EngBuildFromElems(eng, elem, total, out);

done:
  for (i = 0; i < n; i++)
    F_destroy_tuple(&parts[i]);
  free(parts);
  free(elem);
  return ok;
}

/* Integer value of one index element; doubles are accepted (t[1.0] works). */
static Hlong EngIndexOf(Htuple const* t, INT4_8 i)
{
  if (t->val.type == DOUBLE_PAR)
    return (Hlong)t->elem.d[i];
  if (t->val.type == MIXED_PAR)
  {
    Hcpar const* e = t->elem.cpar + i;
    if (e->type == DOUBLE_PAR)
      return (Hlong)e->par.d;
    return (Hlong)e->par.l;
  }
  return (Hlong)t->elem.l[i];
}

/* An index must evaluate to integers; a string index ends the run with 21063
   (measured: `t := [1,2]` then `t['a'] := 9` reports "Input parameter 1
   ('Index') must evaluate to integer values"). */
/* assign_at reports a #2106x sub code inside the parameter class it belongs to
   (measured on bin/hrun.exe):
     21062 -> 1403 "Wrong number of values of control parameter 3"
     21063 -> 1201 "Wrong type of control parameter 1"
     21064 -> 1301 "Wrong value of control parameter 1"
   Exception[3] reads "<sub headline>\n<the specific message>". */
static void EngFailAssignAt(EngEngine* eng, Herror sub, char const* msg)
{
  Herror      outer = sub;
  char const* head  = "LITE operator error";
  char        detail[512];
  char const* outer_text;

  switch ((int)sub)
  {
    case 21062:
      outer = 1403;
      head  = "Wrong number of control values";
      break;
    case 21063:
      outer = 1201;
      head  = "Wrong value type of control parameter";
      break;
    case 21064:
      outer = 1301;
      head  = "Wrong value of control parameter";
      break;
    default:
      break;
  }
  snprintf(detail, sizeof(detail), "%s\n%s", head, msg != NULL ? msg : "");
  EngFail(eng, outer, detail);
  snprintf(eng->exc_detail, sizeof(eng->exc_detail), "%s", detail);
  eng->exc_sub = sub;
  outer_text   = EngErrorText(outer);
  snprintf(eng->short_msg, sizeof(eng->short_msg), "%s",
           outer_text != NULL ? outer_text : "LITE operator error");
}

static bool EngCheckIndex(EngEngine* eng, Htuple const* t)
{
  INT4_8 i;

  for (i = 0; i < t->num; i++)
  {
    int kind = EngElemKind(t, i);

    /* an index may be written as a real as long as it holds an integer:
       T[2.0] := 9 works, T[1.5] := 9 reports #21063 (measured). */
    if (kind == 2 && EngElemDouble(t, i) != floor(EngElemDouble(t, i)))
      kind = 0;
    if (kind != 1 && kind != 2)
    {
      EngFailAssignAt(
          eng, 21063,
          "Input parameter 1 ('Index') must evaluate to integer values");
      return false;
    }
  }
  return true;
}

static bool EngAssignAt(EngEngine* eng, EngStmt const* st, Htuple const* value)
{
  EngVar*  var  = EngFindVar(eng, st->name);
  Htuple   orig = (Htuple)HCTUPLE_INITIALIZER;
  Hlong*   idx  = NULL;
  int      nidx = 0;
  EngElem* elem = NULL;
  int      newlen;
  int      i;
  int      k;
  char     msg[224];
  EngElem  pad;

  if (var != NULL && var->is_object)
  {
    snprintf(msg, sizeof(msg), "'%s' is an object, not a tuple", st->name);
    EngFail(eng, H_MSG_FAIL, msg);
    return false;
  }
  if (var != NULL && var->defined)
    orig = var->tup;

  /* the index vector, either one expression or an expanded slice */
  if (st->lhs_from != NULL)
  {
    Htuple from = (Htuple)HCTUPLE_INITIALIZER;
    Htuple to   = (Htuple)HCTUPLE_INITIALIZER;
    Hlong  lo;
    Hlong  hi;

    if (!EngEval(eng, st->lhs_from, &from))
      return false;
    if (!EngEval(eng, st->lhs_to, &to))
    {
      F_destroy_tuple(&from);
      return false;
    }
    if (!EngCheckIndex(eng, &from) || !EngCheckIndex(eng, &to))
    {
      F_destroy_tuple(&from);
      F_destroy_tuple(&to);
      return false;
    }
    lo = EngIndexOf(&from, 0);
    hi = EngIndexOf(&to, 0);
    F_destroy_tuple(&from);
    F_destroy_tuple(&to);
    if (lo < 0 || hi < 0)
    {
      snprintf(msg, sizeof(msg),
               "Input parameter 1 ('Index') must be >= 0");
      EngFailAssignAt(eng, 21064, msg);
      return false;
    }
    if (hi < lo)
    {
      snprintf(msg, sizeof(msg), "empty slice %lld:%lld", (long long)lo,
               (long long)hi);
      EngFail(eng, H_MSG_FAIL, msg);
      return false;
    }
    nidx = (int)(hi - lo + 1);
    idx  = (Hlong*)malloc((size_t)nidx * sizeof(Hlong));
    if (idx == NULL)
    {
      EngFail(eng, H_MSG_FAIL, "out of memory");
      return false;
    }
    for (i = 0; i < nidx; i++)
      idx[i] = lo + i;
  }
  else
  {
    Htuple it = (Htuple)HCTUPLE_INITIALIZER;

    if (!EngEval(eng, st->lhs_index, &it))
      return false;
    if (!EngCheckIndex(eng, &it))
    {
      F_destroy_tuple(&it);
      return false;
    }
    nidx = (int)it.num;
    if (nidx <= 0)
    {
      F_destroy_tuple(&it);
      EngFail(eng, 21064, "Input parameter 1 ('Index') must be >= 0");
      return false;
    }
    idx = (Hlong*)malloc((size_t)nidx * sizeof(Hlong));
    if (idx == NULL)
    {
      F_destroy_tuple(&it);
      EngFail(eng, H_MSG_FAIL, "out of memory");
      return false;
    }
    for (i = 0; i < nidx; i++)
      idx[i] = EngIndexOf(&it, i);
    F_destroy_tuple(&it);
    for (i = 0; i < nidx; i++)
      if (idx[i] < 0)
      {
        free(idx);
        EngFailAssignAt(eng, 21064,
                        "Input parameter 1 ('Index') must be >= 0");
        return false;
      }
  }

  /* a value must be a single element or match the index count */
  if (value->num != 1 && value->num != (INT4_8)nidx)
  {
    free(idx);
    EngFailAssignAt(eng, 21062,
                    "Input parameter 2 ('Value') must have one element or the "
                    "same number of elements as parameter 1 ('Index')");
    return false;
  }

  /* Storing a real into a long tuple widens the whole tuple, which is one O(n)
     pass and then never again: after it the same fast path below applies. The
     generic path would rebuild all 442368 elements for every store, which is
     what test_jit_speedup.hdev hit when it wrote a division result into a tuple
     that a previous store had left long. */
  if (nidx == 1 && value->num == 1 && idx[0] >= 0 &&
      idx[0] < (INT4_8)orig.num && EngValKind(&orig) == 1 &&
      EngValKind(value) == 2)
  {
    EngVar* target = EngDefineVar(eng, st->name);
    Htuple  wide   = (Htuple)HCTUPLE_INITIALIZER;
    INT4_8  i;

    if (target == NULL)
    {
      free(idx);
      return false;
    }
    if (target->is_object)
    {
      target->is_object = false;
      target->obj       = (Hobject)0;
    }
    F_create_tuple_type(&wide, (Hlong)orig.num, DOUBLE_PAR);
    for (i = 0; i < orig.num; i++)
      F_set_d(&wide, (double)orig.elem.l[i], (Hlong)i);
    F_set_d(&wide, EngElemDouble(value, 0), (Hlong)idx[0]);
    F_destroy_tuple(&target->tup);
    target->tup     = wide;
    target->defined = true;
    free(idx);
    return true;
  }

  /* Fast path: one index and one value inside a homogeneous numeric tuple that
     already has room. The store is written in place: every tuple an EngVar owns
     arrived through F_copy_tuple, a deep copy (interfaces/C/tuple.c
     HctTupCopy), and F_attach_tuple is never used in this tree, so no second
     name can observe the buffer. test_jit_speedup.hdev stores one value per
     image pixel into a 442368 element tuple; copying that tuple per element cost
     9.6 ms per store and left the example running for hours. */
  if (nidx == 1 && value->num == 1 && idx[0] >= 0 && idx[0] < (INT4_8)orig.num)
  {
    int     okind = EngValKind(&orig);
    int     vkind = EngValKind(value);
    EngVar* target;

    if (okind == vkind && (okind == 1 || okind == 2))
    {
      target = EngDefineVar(eng, st->name);
      if (target == NULL)
      {
        free(idx);
        return false;
      }
      if (target->is_object)
      {
        target->is_object = false;
        target->obj       = (Hobject)0;
      }
      if (okind == 1)
        target->tup.elem.l[idx[0]] = EngElemLong(value, 0);
      else
        target->tup.elem.d[idx[0]] = EngElemDouble(value, 0);
      target->defined = true;
      free(idx);
      return true;
    }
  }

  newlen = (int)orig.num;
  for (i = 0; i < nidx; i++)
    if (idx[i] + 1 > newlen)
      newlen = (int)idx[i] + 1;

  elem = (EngElem*)calloc((size_t)newlen + 1, sizeof(EngElem));
  if (elem == NULL)
  {
    free(idx);
    EngFail(eng, H_MSG_FAIL, "out of memory");
    return false;
  }

  /* padding follows the tuple type: "" for a string tuple, 0 otherwise */
  pad.kind = 1;
  pad.l    = 0;
  pad.d    = 0.0;
  pad.s    = "";
  if (orig.num > 0 && EngValKind(&orig) == 3)
    pad.kind = 3;

  for (i = 0; i < newlen; i++)
  {
    if (i < (int)orig.num)
      EngReadElem(&orig, i, &elem[i]);
    else
      elem[i] = pad;
  }
  for (k = 0; k < nidx; k++)
  {
    int vi = (value->num == 1) ? 0 : k;
    EngReadElem(value, vi, &elem[idx[k]]);
  }

  {
    Htuple result = (Htuple)HCTUPLE_INITIALIZER;
    EngVar* target;

    if (!EngBuildFromElems(eng, elem, newlen, &result))
    {
      free(elem);
      free(idx);
      return false;
    }
    target = EngDefineVar(eng, st->name);
    if (target == NULL)
    {
      F_destroy_tuple(&result);
      free(elem);
      free(idx);
      return false;
    }
    F_destroy_tuple(&target->tup);
    target->tup       = (Htuple)HCTUPLE_INITIALIZER;
    target->is_object = false;
    EngSetVarTuple(eng, target, &result);
    F_destroy_tuple(&result);
  }

  free(elem);
  free(idx);
  return true;
}

/* One key of a dictionary step: a literal entry name, or the value of the
   expression between `.[` and `]`.  An empty key tuple writes nothing at all
   (measured: `D.[[]] := 9` leaves the dictionary untouched). */
static bool EngDictStepKey(EngEngine* eng, EngDictKey const* step, Htuple* out)
{
  if (step->is_expr)
    return EngEval(eng, step->expr, out);
  F_create_tuple_s(out, step->name != NULL ? step->name : "");
  return true;
}

/* D.a := v, D.a.b := v and D.[Expr] := v.  An unset dictionary is reported the
   way any unset control variable is (#21061); an intermediate step must name
   exactly one entry, and a multi key distributes the value element-wise (a
   single value broadcasts). */
static bool EngAssignDict(EngEngine* eng, EngStmt const* st, Htuple const* value)
{
  EngVar* v   = EngFindVar(eng, st->name);
  Htuple  cur = (Htuple)HCTUPLE_INITIALIZER;
  int     i;
  char    msg[224];

  if (v == NULL || !v->defined || v->is_object)
  {
    snprintf(msg, sizeof(msg),
             "Control variable '%s' is not instantiated (no value)", st->name);
    EngFail(eng, 21061, msg);
    return false;
  }
  F_copy_tuple(&v->tup, &cur);
  for (i = 0; i < st->dict_path_len; i++)
  {
    Htuple key = (Htuple)HCTUPLE_INITIALIZER;
    bool   last = (i == st->dict_path_len - 1);

    if (!EngDictStepKey(eng, &st->dict_path[i], &key))
    {
      F_destroy_tuple(&cur);
      return false;
    }
    if (key.num == 0)
    {
      F_destroy_tuple(&key);
      F_destroy_tuple(&cur);
      return true;
    }
    if (!last)
    {
      Htuple in[2];
      Htuple next = (Htuple)HCTUPLE_INITIALIZER;
      bool   ok;

      if (key.num != 1)
      {
        snprintf(msg, sizeof(msg),
                 "an intermediate dictionary key must name exactly one entry");
        EngFail(eng, 21012, msg);
        F_destroy_tuple(&key);
        F_destroy_tuple(&cur);
        return false;
      }
      in[0] = cur;
      in[1] = key;
      ok    = EngCallByName(eng, "get_dict_tuple", in, 2, &next);
      F_destroy_tuple(&key);
      F_destroy_tuple(&cur);
      if (!ok)
        return false;
      /* `next` lives in this block, so a plain struct copy would leave the
         scalar self reference of `cur` pointing at a dead stack slot; the next
         round then handed halcon a dangling elem pointer and set_dict_tuple
         answered 2453 (measured: D.['n'].['y'] := 8). */
      cur = next;
      if (cur.capacity == 0)
        cur.elem.cpar = &cur.val;
      continue;
    }
    if (key.num == 1)
    {
      Htuple in[3];
      Htuple next = (Htuple)HCTUPLE_INITIALIZER;
      bool   ok;

      in[0] = cur;
      in[1] = key;
      in[2] = *value;
      ok    = EngCallByName(eng, "set_dict_tuple", in, 3, &next);
      F_destroy_tuple(&key);
      F_destroy_tuple(&cur);
      F_destroy_tuple(&next);
      return ok;
    }
    {
      INT4_8 n     = key.num;
      INT4_8 k;
      bool   ok    = true;

      if (value->num != 1 && (INT4_8)value->num != n)
      {
        snprintf(msg, sizeof(msg),
                 "the key and the value of a dictionary write have different "
                 "lengths");
        EngFail(eng, 21012, msg);
        F_destroy_tuple(&key);
        F_destroy_tuple(&cur);
        return false;
      }
      for (k = 0; k < n && ok; k++)
      {
        Htuple in[3];
        Htuple one  = (Htuple)HCTUPLE_INITIALIZER;
        Htuple elem = (Htuple)HCTUPLE_INITIALIZER;
        Htuple next = (Htuple)HCTUPLE_INITIALIZER;

        EngKeyAt(&key, k, &one);
        if (value->num == 1)
          in[2] = *value;
        else
        {
          EngKeyAt(value, k, &elem);
          in[2] = elem;
        }
        in[0] = cur;
        in[1] = one;
        ok    = EngCallByName(eng, "set_dict_tuple", in, 3, &next);
        F_destroy_tuple(&one);
        F_destroy_tuple(&elem);
        F_destroy_tuple(&next);
      }
      F_destroy_tuple(&key);
      F_destroy_tuple(&cur);
      return ok;
    }
  }
  F_destroy_tuple(&cur);
  return true;
}

/* --------------------------------------------------------- user procedure */

#define ENG_MAX_CALL_DEPTH 64
#define ENG_MAX_CALL_PARAMS 128

static bool EngExecRange(EngEngine* eng, int from, int to);
static bool EngStmtResolvable(EngEngine* eng, EngStmt const* st);

/* Light profiling, enabled with HTS_PROF=1: how much of a run goes into
   procedure calls, statement predeclaration and operator dispatch. */
static long long g_pf_call, g_pf_self, g_pf_pre, g_pf_op, g_pf_n_call, g_pf_n_op;
static long long PfNow(void)
{
  LARGE_INTEGER t;
  QueryPerformanceCounter(&t);
  return t.QuadPart;
}
static long long PfFreq(void)
{
  static long long f;
  if (f == 0)
  {
    LARGE_INTEGER t;
    QueryPerformanceFrequency(&t);
    f = t.QuadPart;
  }
  return f;
}
/* getenv takes the CRT lock, and the probe sits on the statement path. */
static int PfOn(void)
{
  static int on = -1;

  if (on < 0)
    on = (getenv("HTS_PROF") != NULL) ? 1 : 0;
  return on;
}
#define PF_ON() (PfOn() != 0)
void EngPrintProfile(void)
{
  if (!PF_ON())
    return;
  fprintf(stderr,
          "PROF calls=%lld nest_ms=%.1f self_ms=%.1f pre_ms=%.1f ops=%lld op_ms=%.1f\n",
          g_pf_n_call, g_pf_call * 1000.0 / (double)PfFreq(),
          g_pf_self * 1000.0 / (double)PfFreq(),
          g_pf_pre * 1000.0 / (double)PfFreq(), g_pf_n_op,
          g_pf_op * 1000.0 / (double)PfFreq());
}

static void EngVarFreeOne(EngVar* v)
{
  if (v == NULL)
    return;
  F_destroy_tuple(&v->tup);
  if (!v->vec_borrowed)
    EngVecFree((EngVec*)v->vec);
  free(v->name);
  free(v);
}

/* Where the procedure path comes from, and why it is a plain ';' list: the
   shipped hrun builds exactly this string from HALCONROOT and its -p options
   (hrun.exe 0x1400022c0: the -p values joined with 0x3b, then HALCONROOT
   "\procedures" appended) and hands it to HDevEngine::SetProcedurePath. */
void EngSetProcedurePath(char const* paths)
{
  snprintf(g_procedure_path, sizeof(g_procedure_path), "%s",
           paths != NULL ? paths : "");
  HtsProcedurePathReset();
}

static bool EngProcMissed(char const* name)
{
  int  i;
  bool hit = false;

  EngTablesEnter();
  for (i = 0; i < g_proc_miss_count; i++)
    if (strcmp(g_proc_miss[i], name) == 0)
    {
      hit = true;
      break;
    }
  EngTablesLeave();
  return hit;
}

static void EngProcRememberMiss(char const* name)
{
  char* copy;

  if (name == NULL)
    return;
  EngTablesEnter();
  if (g_proc_miss_count >= ENG_MAX_PROC_MISS)
  {
    EngTablesLeave();
    return;
  }
  copy = (char*)malloc(strlen(name) + 1);
  if (copy == NULL)
  {
    EngTablesLeave();
    return;
  }
  strcpy(copy, name);
  g_proc_miss[g_proc_miss_count++] = copy;
  EngTablesLeave();
}

/* Index of the procedure called `name` and the program that owns it: the
   loaded program first, then every external file already parsed. */
static int EngFindProc(EngEngine* eng, char const* name, EngProgram** owner)
{
  int i;
  int k;

  if (name == NULL)
    return -1;
  for (i = 0; i < eng->prog->proc_count; i++)
    if (eng->prog->procs[i].name != NULL &&
        strcmp(eng->prog->procs[i].name, name) == 0)
    {
      *owner = eng->prog;
      return i;
    }
  for (k = 0; k < eng->ext_count; k++)
    for (i = 0; i < eng->ext[k]->proc_count; i++)
      if (eng->ext[k]->procs[i].name != NULL &&
          strcmp(eng->ext[k]->procs[i].name, name) == 0)
      {
        *owner = eng->ext[k];
        return i;
      }
  return -1;
}

/* Parse the file that declares `name`, once per run. A missing file and a file
   that fails to parse are the same outcome, because the shipped engine skips
   the call silently in both cases: a .hdvp without its closing </procedure>
   made `tuple_shuffle` a no-op while `after := 1` still ran. */
static EngProgram* EngLoadProcedure(EngEngine* eng, char const* name)
{
  char        file[HTS_MAX_PROC_PATH];
  EngProgram* prog;
  char        err[256];

  if (name == NULL || name[0] == '\0' || eng->ext_count >= ENG_MAX_EXT_PROGS)
    return NULL;
  if (EngProcMissed(name))
    return NULL;
  if (!HtsFindProcedureFile(g_procedure_path, name, file, (int)sizeof(file)))
  {
    EngProcRememberMiss(name);
    return NULL;
  }
  err[0] = '\0';
  prog   = EngParseFilePartial(file, err, (int)sizeof(err));
  if (prog == NULL)
  {
    EngProcRememberMiss(name);
    return NULL;
  }
  {
    int i;
    int declared = -1;

    for (i = 0; i < prog->proc_count; i++)
      if (prog->procs[i].name != NULL &&
          strcmp(prog->procs[i].name, name) == 0)
      {
        declared = i;
        break;
      }
    if (declared < 0)
    {
      /* the file parsed but does not declare that name */
      EngFreeProgram(prog);
      EngProcRememberMiss(name);
      return NULL;
    }
  }
  eng->ext[eng->ext_count++] = prog;
  return prog;
}

/* ------------------------------------------------------------ dev_* layer
 *
 * `dev_*` is not an operator: HDevEngine hands those calls to the
 * HDevOperatorImplCpp the host installed, and hrun installs its own subclass.
 * bin/hrun.exe holds it as `DevOperatorImpl` (vtable 0x14004b4a8, 17 slots in
 * the declaration order of include/hdevengine/HDevEngineCpp.h). Each slot is a
 * short composition of ordinary window operators, so this layer does the same
 * thing from the interpreter instead of re-creating the C++ subclass:
 *
 *   DevClearWindow         clear_window (current)                      0x140006480
 *   DevCloseWindow         close_window (current), drop it from the list 0x140006500
 *   DevSetWindow           move that handle to the front; 1301 if unknown 0x140006680
 *   DevGetWindow           the current handle (empty tuple when none)   0x140006600
 *   DevDisplay             autosize on a partial image domain, then
 *                          disp_obj (obj, current)                      0x1400069c0
 *   DevSetPart             set_part, then clear the autosize flag       0x140007740
 *   DevSetColor            set_color    (current)                       0x1400075c0
 *   DevSetDraw             set_draw     (current)                       0x1400072c0
 *   DevSetLineWidth        set_line_width (current)                     0x140007e80
 *   DevOpenWindow          open_window (..., 0, "visible", "", Win) then
 *                          set_color / set_window_param "background_color" /
 *                          set_part (0,0,H-1,W-1) / disp_rectangle1 / set_colored 12
 *                                                                      0x140007f40
 *
 * A call whose argument count does not match the table is skipped, exactly like
 * an unknown operator, and a failure inside the window operators is not raised
 * either: the shipped engine only reports the dev_* call when the operator
 * itself fails, and every script must keep running without a window system.
 */
#define ENG_DEV_MAX_WINDOWS 16
#define ENG_DEV_MAX_CTRL    8

typedef struct
{
  char const* name;
  char const* kinds; /* I input object, i input control, o output control */
} EngDevSig;

static EngDevSig const g_dev_sigs[] = {
    {"dev_open_window", "iiiiio"},
    {"dev_close_window", ""},
    {"dev_clear_window", ""},
    {"dev_display", "I"},
    {"dev_set_window", "i"},
    {"dev_get_window", "o"},
    {"dev_set_part", "iiii"},
    {"dev_set_color", "i"},
    {"dev_set_colored", "i"},
    {"dev_set_draw", "i"},
    {"dev_set_line_width", "i"},
    {"dev_set_shape", "i"},
    {"dev_set_lut", "i"},
    {"dev_set_paint", "i"},
    {"dev_set_contour_style", "i"},
    {"dev_set_window_extents", "iiii"},
    {"dev_disp_text", "iiiiiii"},
    {NULL, NULL}};

static Htuple g_dev_win[ENG_DEV_MAX_WINDOWS];
static int    g_dev_win_count;
static Htuple g_dev_cur;
static bool   g_dev_has_cur;
static bool   g_dev_autosized;

static double EngElemReal(Htuple const* t, INT4_8 i)
{
  if (t == NULL || t->num <= i)
    return 0.0;
  if (t->val.type == DOUBLE_PAR)
    return t->elem.d[i];
  if (t->val.type == MIXED_PAR && t->elem.cpar[i].type == DOUBLE_PAR)
    return t->elem.cpar[i].par.d;
  return (double)EngElemLong(t, i);
}

static void EngDevMakeLong(Htuple* t, INT4_8 v)
{
  F_create_tuple_type(t, 1, INT_PAR);
  F_set_i(t, v, 0);
}

static void EngDevMakeString(Htuple* t, char const* s)
{
  F_create_tuple_type(t, 1, STRING_PAR);
  F_set_s(t, s, 0);
}

/* Call `opname` with an optional single iconic input, the given control inputs
   and one control output. */
static bool EngCallOpCtrl(char const* opname, Hobject obj, Htuple const* ctrl,
                          int n_ctrl, Htuple* out)
{
  HOpSig const* sig = HOpSigFind(opname);
  Hproc_handle  proc = NULL;
  Htuple        spare = (Htuple)HCTUPLE_INITIALIZER;
  Herror        err;
  int           i;
  int           in_obj  = 0;
  int           in_ctrl = 0;
  int           out_ctrl = 0;

  if (sig == NULL)
    return false;
  if (HcPreCall((int)sig->opid, &proc) != H_MSG_OK || proc == NULL)
    return false;
  for (i = 0; i < sig->argc; i++)
  {
    char k = sig->kinds[i];

    if (k == 'I')
    {
      if (obj == 0 || ++in_obj > 1)
      {
        HcPostCall(proc, H_MSG_OK);
        return false;
      }
      if (HcStoreIO(proc, in_obj, obj) != H_MSG_OK)
      {
        HcPostCall(proc, H_MSG_OK);
        return false;
      }
    }
    else if (k == 'i')
    {
      if (in_ctrl >= n_ctrl || HcStoreICT(proc, in_ctrl, &ctrl[in_ctrl]) != H_MSG_OK)
      {
        HcPostCall(proc, H_MSG_OK);
        return false;
      }
      in_ctrl++;
    }
    else if (k == 'o')
    {
      HcInitOCT(proc, out_ctrl, out != NULL ? out : &spare);
      out_ctrl++;
    }
  }
  {
    long long pf_t = PF_ON() ? PfNow() : 0;

  err = HcCall(proc);
  if (PF_ON())
  {
    g_pf_op += PfNow() - pf_t;
    g_pf_n_op++;
  }
  }
  /* Release on success too. Otherwise this thread's next HcPreCall reuses the
     live open_window instance and CCallHProc dispatches its old opid again. */
  HcPostCall(proc, H_MSG_OK);
  if (err != H_MSG_OK)
    return false;
  return true;
}

/* dev_open_window: the subclass passes FatherWindow 0, Mode "visible" (or
   "buffer" with hrun -b, which this build has no switch for) and an empty
   window name, then paints the background. */
static bool EngDevOpenWindow(EngEngine* eng, Htuple const* in, Htuple* out)
{
  Htuple father = (Htuple)HCTUPLE_INITIALIZER;
  Htuple mode   = (Htuple)HCTUPLE_INITIALIZER;
  Htuple name   = (Htuple)HCTUPLE_INITIALIZER;
  Htuple args[8];
  Htuple bg;
  Htuple key;
  Htuple part;
  int    i;

  for (i = 0; i < 8; i++)
    args[i] = (Htuple)HCTUPLE_INITIALIZER;
  EngDevMakeLong(&father, 0);
  EngDevMakeString(&mode, "visible");
  EngDevMakeString(&name, "");
  F_copy_tuple(&in[0], &args[0]);
  F_copy_tuple(&in[1], &args[1]);
  F_copy_tuple(&in[2], &args[2]);
  F_copy_tuple(&in[3], &args[3]);
  F_copy_tuple(&father, &args[4]);
  F_copy_tuple(&mode, &args[5]);
  F_copy_tuple(&name, &args[6]);
  if (!EngCallOpCtrl("open_window", 0, args, 7, out))
  {
    F_destroy_tuple(&father);
    F_destroy_tuple(&mode);
    F_destroy_tuple(&name);
    for (i = 0; i < 8; i++)
      F_destroy_tuple(&args[i]);
    return false;
  }
  /* set_color(win, bg), set_window_param(win, "background_color", bg),
     set_part(win, 0, 0, height-1, width-1), disp_rectangle1(...),
     set_colored(win, 12) -- all best effort, like the subclass which ignores
     nothing but has nothing to report either */
  bg = (Htuple)HCTUPLE_INITIALIZER;
  key = (Htuple)HCTUPLE_INITIALIZER;
  part = (Htuple)HCTUPLE_INITIALIZER;
  if (in[4].num > 0)
  {
    Htuple two[2];
    Htuple rect[4];
    Htuple colored;

    F_copy_tuple(out, &two[0]);
    F_copy_tuple(&in[4], &two[1]);
    EngCallOpCtrl("set_color", 0, two, 2, NULL);
    F_destroy_tuple(&two[0]);
    F_destroy_tuple(&two[1]);

    EngDevMakeString(&key, "background_color");
    two[0] = (Htuple)HCTUPLE_INITIALIZER;
    two[1] = (Htuple)HCTUPLE_INITIALIZER;
    F_copy_tuple(out, &two[0]);
    F_copy_tuple(&key, &two[1]);
    {
      Htuple three[3];
      three[0] = (Htuple)HCTUPLE_INITIALIZER;
      three[1] = (Htuple)HCTUPLE_INITIALIZER;
      three[2] = (Htuple)HCTUPLE_INITIALIZER;
      F_copy_tuple(&two[0], &three[0]);
      F_copy_tuple(&two[1], &three[1]);
      F_copy_tuple(&in[4], &three[2]);
      EngCallOpCtrl("set_window_param", 0, three, 3, NULL);
      F_destroy_tuple(&three[0]);
      F_destroy_tuple(&three[1]);
      F_destroy_tuple(&three[2]);
    }
    F_destroy_tuple(&two[0]);
    F_destroy_tuple(&two[1]);

    for (i = 0; i < 4; i++)
      rect[i] = (Htuple)HCTUPLE_INITIALIZER;
    F_copy_tuple(out, &rect[0]);
    EngDevMakeLong(&part, 0);
    F_copy_tuple(&part, &rect[1]);
    F_copy_tuple(&part, &rect[2]);
    F_destroy_tuple(&part);
    EngDevMakeLong(&part, (INT4_8)(EngElemLong(&in[3], 0) - 1));
    F_copy_tuple(&part, &rect[3]);
    F_destroy_tuple(&part);
    EngDevMakeLong(&part, (INT4_8)(EngElemLong(&in[2], 0) - 1));
    {
      Htuple four[5];
      four[0] = (Htuple)HCTUPLE_INITIALIZER;
      F_copy_tuple(&rect[0], &four[0]);
      F_copy_tuple(&rect[1], &four[1]);
      F_copy_tuple(&rect[2], &four[2]);
      F_copy_tuple(&part, &four[3]);
      F_copy_tuple(&rect[3], &four[4]);
      EngCallOpCtrl("set_part", 0, four, 5, NULL);
      F_destroy_tuple(&four[0]);
      F_destroy_tuple(&four[1]);
      F_destroy_tuple(&four[2]);
      F_destroy_tuple(&four[3]);
      F_destroy_tuple(&four[4]);
    }
    {
      Htuple four[4];
      four[0] = (Htuple)HCTUPLE_INITIALIZER;
      F_copy_tuple(&rect[0], &four[0]);
      F_copy_tuple(&rect[1], &four[1]);
      F_copy_tuple(&rect[2], &four[2]);
      F_copy_tuple(&rect[3], &four[3]);
      EngCallOpCtrl("disp_rectangle1", 0, four, 4, NULL);
      F_destroy_tuple(&four[0]);
      F_destroy_tuple(&four[1]);
      F_destroy_tuple(&four[2]);
      F_destroy_tuple(&four[3]);
    }
    EngDevMakeLong(&colored, 12);
    {
      Htuple two2[2];
      two2[0] = (Htuple)HCTUPLE_INITIALIZER;
      two2[1] = (Htuple)HCTUPLE_INITIALIZER;
      F_copy_tuple(out, &two2[0]);
      F_copy_tuple(&colored, &two2[1]);
      EngCallOpCtrl("set_colored", 0, two2, 2, NULL);
      F_destroy_tuple(&two2[0]);
      F_destroy_tuple(&two2[1]);
    }
    F_destroy_tuple(&colored);
    for (i = 0; i < 4; i++)
      F_destroy_tuple(&rect[i]);
  }
  F_destroy_tuple(&bg);
  F_destroy_tuple(&key);
  F_destroy_tuple(&part);
  (void)eng;

  /* register the window and make it current */
  {
    int k;
    int found = -1;

    for (k = 0; k < g_dev_win_count; k++)
      if (g_dev_win[k].num == out->num)
      {
        found = k;
        break;
      }
    if (found < 0 && g_dev_win_count < ENG_DEV_MAX_WINDOWS)
    {
      g_dev_win[g_dev_win_count] = (Htuple)HCTUPLE_INITIALIZER;
      F_copy_tuple(out, &g_dev_win[g_dev_win_count]);
      g_dev_win_count++;
    }
  }
  F_destroy_tuple(&g_dev_cur);
  g_dev_cur     = (Htuple)HCTUPLE_INITIALIZER;
  F_copy_tuple(out, &g_dev_cur);
  g_dev_has_cur = true;
  g_dev_autosized = false;

  F_destroy_tuple(&father);
  F_destroy_tuple(&mode);
  F_destroy_tuple(&name);
  for (i = 0; i < 8; i++)
    F_destroy_tuple(&args[i]);
  return true;
}

static bool EngDevDisplay(Hobject obj)
{
  Htuple count = (Htuple)HCTUPLE_INITIALIZER;
  Htuple cls   = (Htuple)HCTUPLE_INITIALIZER;
  Htuple cur2[2];
  bool   ok = true;

  if (!g_dev_has_cur || obj == 0)
    return true;
  /* `count_obj (obj) != 0` and `get_obj_class (obj) == 'image'` decide whether
     the window follows the image size, exactly like 0x1400069c0 */
  if (EngCallOpCtrl("count_obj", obj, NULL, 0, &count) &&
      count.num > 0 && EngElemLong(&count, 0) != 0 &&
      EngCallOpCtrl("get_obj_class", obj, NULL, 0, &cls) &&
      cls.num > 0 && cls.elem.s != NULL && strcmp(cls.elem.s[0], "image") == 0)
  {
    Htuple size = (Htuple)HCTUPLE_INITIALIZER;
    Htuple area = (Htuple)HCTUPLE_INITIALIZER;
    Htuple dom  = (Htuple)HCTUPLE_INITIALIZER;

    if (EngCallOpCtrl("get_image_size", obj, NULL, 0, &size) && size.num >= 2)
    {
      INT4_8 w = EngElemLong(&size, 0);
      INT4_8 h = EngElemLong(&size, 1);

      if (EngCallOpCtrl("area_center", obj, NULL, 0, &area) &&
          area.num > 0 && EngElemLong(&area, 0) != w * h)
      {
        Htuple ext = (Htuple)HCTUPLE_INITIALIZER;
        Htuple two[2];

        two[0] = (Htuple)HCTUPLE_INITIALIZER;
        two[1] = (Htuple)HCTUPLE_INITIALIZER;
        F_copy_tuple(&g_dev_cur, &two[0]);
        if (EngCallOpCtrl("get_window_extents", 0, two, 1, &ext) &&
            ext.num >= 4)
        {
          INT4_8 ww = EngElemLong(&ext, 2);
          INT4_8 hh = EngElemLong(&ext, 3);

          if (w < ww)
            w = ww;
          if (h < hh)
            h = hh;
          if (w != ww || h != hh)
          {
            Htuple four[5];

            four[0] = (Htuple)HCTUPLE_INITIALIZER;
            F_copy_tuple(&g_dev_cur, &four[0]);
            EngDevMakeLong(&four[1], 0);
            EngDevMakeLong(&four[2], 0);
            EngDevMakeLong(&four[3], 0);
            EngDevMakeLong(&four[4], 0);
            /* set_window_extents (win, 0, 0, w, h) then set_part */
            {
              Htuple five[5];

              five[0] = (Htuple)HCTUPLE_INITIALIZER;
              F_copy_tuple(&four[0], &five[0]);
              EngDevMakeLong(&five[1], 0);
              EngDevMakeLong(&five[2], 0);
              EngDevMakeLong(&five[3], w);
              EngDevMakeLong(&five[4], h);
              EngCallOpCtrl("set_window_extents", 0, five, 5, NULL);
              F_destroy_tuple(&five[0]);
              F_destroy_tuple(&five[1]);
              F_destroy_tuple(&five[2]);
              F_destroy_tuple(&five[3]);
              F_destroy_tuple(&five[4]);
            }
            F_destroy_tuple(&four[1]);
            F_destroy_tuple(&four[2]);
            F_destroy_tuple(&four[3]);
            F_destroy_tuple(&four[4]);
            F_destroy_tuple(&four[0]);
            {
              Htuple five[5];

              five[0] = (Htuple)HCTUPLE_INITIALIZER;
              F_copy_tuple(&g_dev_cur, &five[0]);
              EngDevMakeLong(&five[1], 0);
              EngDevMakeLong(&five[2], 0);
              EngDevMakeLong(&five[3], h - 1);
              EngDevMakeLong(&five[4], w - 1);
              EngCallOpCtrl("set_part", 0, five, 5, NULL);
              F_destroy_tuple(&five[0]);
              F_destroy_tuple(&five[1]);
              F_destroy_tuple(&five[2]);
              F_destroy_tuple(&five[3]);
              F_destroy_tuple(&five[4]);
            }
          }
        }
        F_destroy_tuple(&ext);
        F_destroy_tuple(&two[0]);
        F_destroy_tuple(&two[1]);
        g_dev_autosized = true;
      }
    }
    F_destroy_tuple(&size);
    F_destroy_tuple(&area);
    F_destroy_tuple(&dom);
  }
  F_destroy_tuple(&count);
  F_destroy_tuple(&cls);

  cur2[0] = (Htuple)HCTUPLE_INITIALIZER;
  cur2[1] = (Htuple)HCTUPLE_INITIALIZER;
  F_copy_tuple(&g_dev_cur, &cur2[1]);
  /* disp_obj (obj, window): the object is the iconic input, the window the
     only control parameter */
  ok = EngCallOpCtrl("disp_obj", obj, &cur2[1], 1, NULL);
  F_destroy_tuple(&cur2[0]);
  F_destroy_tuple(&cur2[1]);
  return ok;
}

/* Returns false when `st->name` is not a dev_* entry, true when the statement
   was handled (or deliberately skipped). */
static bool EngDevDispatch(EngEngine* eng, EngStmt const* st)
{
  EngDevSig const* d = NULL;
  Htuple           ctrl[ENG_DEV_MAX_CTRL];
  Hobject          obj  = 0;
  int              n_ctrl = 0;
  int              out_at = -1;
  int              i;
  int              len;
  bool             ok = true;

  for (i = 0; g_dev_sigs[i].name != NULL; i++)
    if (strcmp(g_dev_sigs[i].name, st->name) == 0)
    {
      d = &g_dev_sigs[i];
      break;
    }
  if (d == NULL)
    return false;
  len = (int)strlen(d->kinds);
  if (st->argc != len)
    return true;

  for (i = 0; i < ENG_DEV_MAX_CTRL; i++)
    ctrl[i] = (Htuple)HCTUPLE_INITIALIZER;

  for (i = 0; i < len; i++)
  {
    EngExpr* arg = st->args[i];

    if (d->kinds[i] == 'I')
    {
      EngVar* v;
      if (arg == NULL || arg->kind != EX_VAR)
        break;
      v = EngFindVar(eng, arg->name);
      if (v == NULL || !v->defined || !v->is_object)
      {
        ok = false;
        break;
      }
      obj = v->obj;
    }
    else if (d->kinds[i] == 'i')
    {
      if (n_ctrl >= ENG_DEV_MAX_CTRL || !EngEval(eng, arg, &ctrl[n_ctrl]))
      {
        ok = false;
        break;
      }
      n_ctrl++;
    }
    else
      out_at = i;
  }

  if (ok)
  {
    if (strcmp(st->name, "dev_open_window") == 0)
    {
      Htuple value = (Htuple)HCTUPLE_INITIALIZER;

      ok = EngDevOpenWindow(eng, ctrl, &value);
      if (ok && out_at >= 0 && st->args[out_at]->kind == EX_VAR)
      {
        EngVar* v = EngDefineVar(eng, st->args[out_at]->name);

        if (v != NULL)
          EngSetVarTuple(eng, v, &value);
      }
      F_destroy_tuple(&value);
    }
    else if (strcmp(st->name, "dev_close_window") == 0)
    {
      Htuple one[1];
      int    k;

      if (g_dev_has_cur)
      {
        one[0] = (Htuple)HCTUPLE_INITIALIZER;
        F_copy_tuple(&g_dev_cur, &one[0]);
        EngCallOpCtrl("close_window", 0, one, 1, NULL);
        F_destroy_tuple(&one[0]);
        for (k = 0; k < g_dev_win_count; k++)
          if (g_dev_win[k].num == g_dev_cur.num)
          {
            int m;
            F_destroy_tuple(&g_dev_win[k]);
            for (m = k; m + 1 < g_dev_win_count; m++)
              g_dev_win[m] = g_dev_win[m + 1];
            g_dev_win[g_dev_win_count - 1] = (Htuple)HCTUPLE_INITIALIZER;
            g_dev_win_count--;
            break;
          }
        F_destroy_tuple(&g_dev_cur);
        g_dev_cur = (Htuple)HCTUPLE_INITIALIZER;
        g_dev_has_cur = false;
        if (g_dev_win_count > 0)
        {
          F_copy_tuple(&g_dev_win[0], &g_dev_cur);
          g_dev_has_cur = true;
        }
      }
    }
    else if (strcmp(st->name, "dev_clear_window") == 0)
    {
      Htuple one[1];

      if (g_dev_has_cur)
      {
        one[0] = (Htuple)HCTUPLE_INITIALIZER;
        F_copy_tuple(&g_dev_cur, &one[0]);
        EngCallOpCtrl("clear_window", 0, one, 1, NULL);
        F_destroy_tuple(&one[0]);
      }
    }
    else if (strcmp(st->name, "dev_display") == 0)
      ok = EngDevDisplay(obj);
    else if (strcmp(st->name, "dev_get_window") == 0)
    {
      Htuple value = (Htuple)HCTUPLE_INITIALIZER;

      if (g_dev_has_cur)
        F_copy_tuple(&g_dev_cur, &value);
      if (out_at >= 0 && st->args[out_at]->kind == EX_VAR)
      {
        EngVar* v = EngDefineVar(eng, st->args[out_at]->name);

        if (v != NULL)
          EngSetVarTuple(eng, v, &value);
      }
      F_destroy_tuple(&value);
    }
    else if (strcmp(st->name, "dev_set_window") == 0)
    {
      Htuple all[ENG_DEV_MAX_WINDOWS];
      bool   found = false;
      int    k;

      for (k = 0; k < ENG_DEV_MAX_WINDOWS; k++)
        all[k] = (Htuple)HCTUPLE_INITIALIZER;
      /* walk the open windows and move the requested handle to the front */
      for (k = 0; k < g_dev_win_count; k++)
        if (g_dev_win[k].num == ctrl[0].num)
        {
          Htuple moved = (Htuple)HCTUPLE_INITIALIZER;
          int    m;

          F_copy_tuple(&g_dev_win[k], &moved);
          F_destroy_tuple(&g_dev_win[k]);
          for (m = k; m + 1 < g_dev_win_count; m++)
            g_dev_win[m] = g_dev_win[m + 1];
          for (m = g_dev_win_count - 1; m > 0; m--)
            g_dev_win[m] = g_dev_win[m - 1];
          g_dev_win[0] = moved;
          F_destroy_tuple(&g_dev_cur);
          g_dev_cur = (Htuple)HCTUPLE_INITIALIZER;
          F_copy_tuple(&g_dev_win[0], &g_dev_cur);
          g_dev_has_cur = true;
          found = true;
          break;
        }
      for (k = 0; k < ENG_DEV_MAX_WINDOWS; k++)
        F_destroy_tuple(&all[k]);
      /* An unknown window is an error, not a silent no-op: measured with the
         shipped engine, `dev_set_window (12345)` answers 1201 with the short
         text "User defined error during execution". */
      if (!found)
      {
        EngFail(eng, 1201, "Wrong type of control parameter 1");
        snprintf(eng->short_msg, sizeof(eng->short_msg),
                 "User defined error during execution");
        return true;
      }
    }
    else if (g_dev_has_cur)
    {
      Htuple args[ENG_DEV_MAX_CTRL + 1];
      char const* target = st->name + 4; /* "dev_set_color" -> "set_color" */
      int    n = 0;

      for (i = 0; i <= ENG_DEV_MAX_CTRL; i++)
        args[i] = (Htuple)HCTUPLE_INITIALIZER;
      F_copy_tuple(&g_dev_cur, &args[0]);
      for (i = 0; i < n_ctrl; i++)
      {
        F_copy_tuple(&ctrl[i], &args[i + 1]);
        n++;
      }
      if (strcmp(st->name, "dev_set_window_extents") == 0)
        target = "set_window_extents";
      else if (strcmp(st->name, "dev_disp_text") == 0)
        target = "disp_text";
      ok = EngCallOpCtrl(target, 0, args, n + 1, NULL);
      if (strcmp(st->name, "dev_set_part") == 0)
        g_dev_autosized = false;
      for (i = 0; i <= ENG_DEV_MAX_CTRL; i++)
        F_destroy_tuple(&args[i]);
    }
  }

  for (i = 0; i < ENG_DEV_MAX_CTRL; i++)
    F_destroy_tuple(&ctrl[i]);
  return true;
}
/* An assignment registers the variables its right hand side reads before its
 * target, so `q := never_seen + 1` dumps never_seen first and q second
 * (measured on tests/hdev/semantics.hdev and on the minimal `q := never_seen + 1`).
 * Only names are registered here, nothing is evaluated. */
static void EngDeclareExprVars(EngEngine* eng, EngExpr const* e)
{
  int i;

  if (e == NULL)
    return;
  if (e->kind == EX_VAR)
  {
    if (e->name != NULL)
      EngDefineVar(eng, e->name);
    return;
  }
  if (e->kind == EX_LIST)
  {
    for (i = 0; i < e->item_count; i++)
      EngDeclareExprVars(eng, e->items[i]);
    return;
  }
  EngDeclareExprVars(eng, e->a);
  EngDeclareExprVars(eng, e->b);
  EngDeclareExprVars(eng, e->c);
  for (i = 0; i < e->argc; i++)
    EngDeclareExprVars(eng, e->args[i]);
}

/* The shipped engine registers a name before it runs anything: every assignment
   target, `for` variable, `catch` variable and control output parameter of an
   operator call already exists after a `-d` run even when the statement never
   executed (measured: w14, w20, w24). Object output parameters are *not*
   pre-declared, which is why a failed `read_image` leaves no `Img` behind
   (w2) while an unexecuted `gen_rectangle1 (R2, ...)` leaves no `R2` (w21). */
/* Declare a name that will receive a value from a call.  Such a slot reports
 * #21061 when it is read before the call filled it; a name that is only read by
 * an assignment does not. */
static void EngDeclareOutSlot(EngEngine* eng, char const* name)
{
  EngVar* v;

  if (name == NULL)
    return;
  v = EngDefineVar(eng, name);
  if (v != NULL)
    v->out_slot = true;
}

static void EngPreDeclare(EngEngine* eng, int from, int to)
{
  EngProgram* prog = eng->prog;
  int         i;

  for (i = from; i < to; i++)
  {
    EngStmt const* st = &prog->stmts[i];
    int            k;

    if (st->kind == ST_ASSIGN)
    {
      /* A dropped statement does not declare its target either (measured:
         `v := no_such_xyz(2)` leaves v out of the shipped dump). */
      if (st->name != NULL && EngStmtResolvable(eng, st))
      {
        EngDeclareExprVars(eng, st->expr);
        EngDefineVar(eng, st->name);
      }
    }
    else if (st->kind == ST_FOR)
    {
      if (st->loop_var != NULL)
        EngDefineVar(eng, st->loop_var);
    }
    else if (st->kind == ST_CATCH)
    {
      if (st->exc_var != NULL)
        EngDeclareOutSlot(eng, st->exc_var);
    }
    else if (st->kind == ST_GLOBAL && st->global_dim == 0 &&
             st->name != NULL)
    {
      /* Global variables are declared by the `global` statement itself, so
         they precede every local in the -d dump (measured on the shipped
         hrun: GDict/GMutex/... print before Width even though the calls
         that assign them come later). */
      EngDefineVar(eng, st->name);
    }
    else if (st->kind == ST_CALL && st->name != NULL)
    {
      HOpSig const* sig = HOpSigFind(st->name);

      /* A local procedure is not in the operator table, so HOpSigFind
         answers NULL and the call used to fall through without declaring
         its control outputs.  The shipped engine declares them in statement
         order like any other variable -- measured on tests/hdev/procedure.hdev,
         where sum1/prod/.../after come out in the order the calls appear. */
      if (sig == NULL)
      {
        EngProgram* owner = NULL;
        int         pi;

        /* HDevelop builtins: convert_vector_to_tuple's second argument and
           par_start's handle target are control outputs and appear in the
           shipped -d dump in statement order. */
        if (EngBuiltinParallelName(st->name))
        {
          if (strcmp(st->name, "convert_vector_to_tuple") == 0 &&
              st->argc == 2 && st->args[1] != NULL &&
              st->args[1]->kind == EX_VAR)
            EngDeclareOutSlot(eng, st->args[1]->name);
          else if (strcmp(st->name, "par_start") == 0 &&
                   st->par_target != NULL && st->par_target[0] != '\0')
            EngDeclareOutSlot(eng, st->par_target);
          continue;
        }

        pi = EngFindProc(eng, st->name, &owner);

        if (pi >= 0 && owner != NULL)
        {
          EngProc* pr = &owner->procs[pi];

          if (st->argc == pr->param_count)
            for (k = 0; k < pr->param_count; k++)
              if ((pr->params[k].kind == 'o' || pr->params[k].kind == 'O') &&
                  st->args[k] != NULL && st->args[k]->kind == EX_VAR)
                EngDeclareOutSlot(eng, st->args[k]->name);
        }
        else
        {
          /* dev_* is the host hook, not an operator either: dev_open_window's
             WindowHandle and dev_get_window's output are declared here so they
             appear in statement order like every other variable (measured on
             tests/hdev/dev_window.hdev: shipped order is WinHandle, Win2, after). */
          int di;

          for (di = 0; g_dev_sigs[di].name != NULL; di++)
            if (strcmp(g_dev_sigs[di].name, st->name) == 0)
            {
              int len = (int)strlen(g_dev_sigs[di].kinds);

              if (st->argc == len)
                for (k = 0; k < len; k++)
                  if (g_dev_sigs[di].kinds[k] == 'o' && st->args[k] != NULL &&
                      st->args[k]->kind == EX_VAR)
                    EngDeclareOutSlot(eng, st->args[k]->name);
              break;
            }
        }
        continue;
      }

      /* An unknown operator and a wrong argument count both make the shipped
         engine skip the whole call, without registering its outputs either
         (measured: `count_obj (R, N, X)` leaves no N behind). */
      if (sig == NULL || st->argc != sig->argc)
      {
        continue;
      }
      for (k = 0; k < st->argc && k < sig->argc; k++)
        if (sig->kinds[k] == 'o' && st->args[k] != NULL &&
            st->args[k]->kind == EX_VAR)
          EngDeclareOutSlot(eng, st->args[k]->name);
    }
  }
}

/* A procedure sees its formal parameters and its own locals and nothing else,
   so the caller name space is swapped out for the duration of the call instead
   of being searched and shadowed name by name. */
/* Hand a procedure's formal parameter (or a harvested output) an object of its
   own.
 *
 * Two variables that hold the same key hold one reference between them, so a
 * callee that reassigns its parameter -- `select_obj (Image, Image, 1)`, which
 * analyse_Shape_Class_Dll in EL.hdev does -- releases the key on overwrite and
 * destroys the caller's object. The shipped engine passes object parameters by
 * value; copy_obj gives the same effect (HALCON copies on write, so this is a
 * reference, not a pixel copy) and the receiver can release it safely. */
static Hobject EngObjectValue(Hobject src)
{
  Hobject copy = (Hobject)0;
  Hlong   n    = 0;

  if (src == (Hobject)0)
    return (Hobject)0;
  /* Copy every component explicitly: this tree's copy_obj treats NumObj as a
     plain count and rejects the shipped "-1 means all" shorthand with #1301
     (measured: copy_obj(Objects, Selected, 1, -1) fails, 1,|<count> does not). */
  if (count_obj(src, &n) != H_MSG_OK || n <= 0)
    return src;
  if (copy_obj(src, &copy, 1, (Hlong)n) != H_MSG_OK || copy == (Hobject)0)
    return src; /* sharing is still better than dropping the value */
  return copy;
}

static bool EngCallProcedure(EngEngine* eng, EngProgram* prog, int pindex,
                            EngStmt const* st)
{
  EngProc*    pr         = &prog->procs[pindex];
  long long   pf_t0      = PF_ON() ? PfNow() : 0;
  long long   pf_child   = PF_ON() ? g_pf_call : 0;
  EngVar*     caller     = NULL;
  EngProgram* outer_prog = NULL;
  Htuple      in_tup[ENG_MAX_CALL_PARAMS];
  Hobject     in_obj[ENG_MAX_CALL_PARAMS];
  bool        in_has[ENG_MAX_CALL_PARAMS];
  bool        in_isobj[ENG_MAX_CALL_PARAMS];
  Htuple      out_tup[ENG_MAX_CALL_PARAMS];
  Hobject     out_obj[ENG_MAX_CALL_PARAMS];
  char const* out_target[ENG_MAX_CALL_PARAMS];
  bool        out_has[ENG_MAX_CALL_PARAMS];
  bool        out_got[ENG_MAX_CALL_PARAMS];
  void*       in_vec[ENG_MAX_CALL_PARAMS];
  int         k;
  int         n_slots;
  bool        ok = true;
  char        msg[224];

  /* Only the formal parameters are ever addressed through these arrays, so the
     slots past them stay untouched: fib(20) reaches 13528 calls and touching
     all ENG_MAX_CALL_PARAMS slots twice per call was pure overhead. */
  n_slots = pr->param_count;
  if (n_slots > ENG_MAX_CALL_PARAMS)
    n_slots = ENG_MAX_CALL_PARAMS;
  for (k = 0; k < n_slots; k++)
  {
    in_tup[k]     = (Htuple)HCTUPLE_INITIALIZER;
    in_obj[k]     = (Hobject)0;
    in_has[k]     = false;
    in_isobj[k]   = false;
    out_tup[k]    = (Htuple)HCTUPLE_INITIALIZER;
    out_obj[k]    = (Hobject)0;
    out_target[k] = NULL;
    out_has[k]    = false;
    out_got[k]    = false;
    in_vec[k]     = NULL;
  }

  /* A call whose actual argument count differs from the formal count is
     skipped without a message: measured on the shipped hrun, `g (5, r, 9)`
     left the output variable untouched instead of failing. */
  if (eng->call_depth >= ENG_MAX_CALL_DEPTH)
  {
    EngFail(eng, H_MSG_FAIL, "procedure call nesting is too deep");
    return false;
  }

  /* Every actual argument is evaluated in the caller scope, which is also why a
     parameter may be fed from a variable of the same name. An undefined control
     actual becomes the empty tuple in the caller, matching the shipped engine. */
  for (k = 0; k < pr->param_count && ok; k++)
  {
    EngParam const* p   = &pr->params[k];
    EngExpr*        arg = (k < st->argc) ? st->args[k] : NULL;

    if (p->dim > 0)
    {
      /* A vector parameter is shared, not copied: use_vector_variables.hdvp
         writes through OutputObjectVector and the example reads the same
         variable back, so both sides have to address one tree. */
      EngVec* owned = NULL;
      EngVec* vv;

      if (arg == NULL)
        continue;
      vv = EngVecResolve(eng, arg, &owned);
      if (vv != NULL && owned != NULL)
      {
        EngVar* av = (arg->kind == EX_VAR && arg->name != NULL)
                         ? EngFindVar(eng, arg->name)
                         : NULL;

        if (av != NULL && av->vec == NULL)
          av->vec = owned; /* the variable adopts the tree */
        else
        {
          /* The actual already owns a tree, so the borrowed one is dropped and
             `vv` has to point at the variable's tree instead: keeping the
             borrowed pointer would leave a dangling EngVec behind. */
          EngVecFree(owned);
          vv = (av != NULL) ? (EngVec*)av->vec : NULL;
        }
      }
      if (vv != NULL)
      {
        in_vec[k] = vv;
        in_has[k] = vv != NULL;
        continue;
      }
      /* A vector formal fed with a plain value: fall through and bind it like a
         scalar parameter. Leaving it unbound made the formal undefined in the
         callee -- Detection_process takes its image tuple in a dimension="1"
         parameter, and the callee then saw an empty object. */
    }
    if (p->kind == 'i')
    {
      if (arg == NULL)
        continue;
      if (!EngEval(eng, arg, &in_tup[k]))
      {
        ok = false;
        break;
      }
      in_has[k] = true;
      if (arg->kind == EX_VAR)
      {
        EngVar* v = EngFindVar(eng, arg->name);
        if (v == NULL)
        {
          v = EngDefineVar(eng, arg->name);
          if (v == NULL)
          {
            ok = false;
            break;
          }
        }
        if (!v->defined)
          EngSetVarTuple(eng, v, &in_tup[k]);
      }
    }
    else if (p->kind == 'I')
    {
      EngVar* src;
      if (arg == NULL)
        continue;
      if (arg->kind != EX_VAR)
      {
        snprintf(msg, sizeof(msg),
                 "the input object parameter '%s' needs a variable", p->name);
        EngFail(eng, H_MSG_FAIL, msg);
        ok = false;
        break;
      }
      src = EngFindVar(eng, arg->name);
      if (src == NULL || !src->defined || !src->is_object)
        continue; /* leaves the formal undefined, the callee reports it */
      in_obj[k]   = src->obj;
      in_isobj[k] = true;
      in_has[k]   = true;
    }
    else if (arg != NULL && arg->kind == EX_VAR)
    {
      out_target[k] = arg->name;
      out_has[k]    = true;
    }
  }

  if (ok)
  {
    caller     = eng->vars;
    eng->vars  = NULL;
    /* EngExecRange and EngExecStmt address statements through eng->prog, so a
       procedure loaded from an external file has to be made current for the
       duration of the call. */
    outer_prog = eng->prog;
    eng->prog  = prog;

    for (k = 0; k < pr->param_count && ok; k++)
    {
      EngParam const* p = &pr->params[k];
      EngVar*         dst;

      if (p->kind != 'i' && p->kind != 'I' && !(p->dim > 0))
        continue;
      if (!in_has[k])
        continue;
      dst = EngDefineVar(eng, p->name);
      if (dst == NULL)
      {
        ok = false;
        break;
      }
      if (p->dim > 0 && in_vec[k] != NULL)
      {
        dst->vec          = in_vec[k];
        dst->vec_borrowed = 1;
        dst->defined      = true;
        continue;
      }
      if (in_isobj[k])
      {
        /* Borrowed, not copied: the value stays the caller's, so clearing or
           overwriting the formal must not release it (see obj_borrowed and the
           release sites below). Copying instead made every call leak one
           reference per object parameter. */
        dst->is_object    = true;
        dst->obj          = in_obj[k];
        dst->obj_borrowed = 1;
        dst->defined      = true;
      }
      else
        EngSetVarTuple(eng, dst, &in_tup[k]);
    }

    /* `global tuple GQ` inside the callee names a variable of the calling
       scope: copy the caller's value in before the body runs and copy it
       back when the call returns, so assignments the callee makes are
       visible process wide.  Without this the callee read every global as
       the empty tuple (a dequeue on it failed with #1401 on the shipped
       halconc).  Vector globals travel through the vector machinery above
       and are not mirrored here. */
    {
      char const* gnames[16];
      int         gcount = 0;
      int         gi;

      for (gi = pr->stmt_begin; gi < pr->stmt_end; gi++)
      {
        EngStmt const* gst = &prog->stmts[gi];
        EngVar*        src;
        EngVar*        dst;
        int            dup;

        if (gst->kind != ST_GLOBAL || gst->global_dim != 0 ||
            gst->name == NULL)
          continue;
        for (src = caller; src != NULL; src = src->next)
          if (strcmp(src->name, gst->name) == 0)
            break;
        if (src == NULL || !src->defined)
          continue;
        dst = EngDefineVar(eng, gst->name);
        if (dst == NULL)
        {
          ok = false;
          break;
        }
        if (gst->global_is_object)
        {
          if (!src->is_object)
            continue;
          dst->is_object = true;
          dst->obj       = src->obj;
          dst->defined   = true;
        }
        else
        {
          if (src->is_object)
            continue;
          EngSetVarTuple(eng, dst, &src->tup);
        }
        for (dup = 0; dup < gcount; dup++)
          if (strcmp(gnames[dup], gst->name) == 0)
            break;
        if (dup == gcount && gcount < (int)(sizeof(gnames) / sizeof(gnames[0])))
          gnames[gcount++] = dst->name;
      }

      /* `return` only leaves this procedure */
      if (ok)
      {
        char outer_name[128];
        bool outer_nested = eng->nested;

        snprintf(outer_name, sizeof(outer_name), "%s", eng->proc_name);
        snprintf(eng->proc_name, sizeof(eng->proc_name), "%s",
                 pr->name != NULL ? pr->name : "");
        eng->call_depth++;
        eng->nested = true;
        eng->status = RUN_NORMAL;
        {
          long long pf_t = PF_ON() ? PfNow() : 0;

          EngPreDeclare(eng, pr->stmt_begin, pr->stmt_end);
          if (PF_ON())
            g_pf_pre += PfNow() - pf_t;
        }
        ok          = EngExecRange(eng, pr->stmt_begin, pr->stmt_end);
        eng->status = RUN_NORMAL;
        eng->call_depth--;
        /* a failure keeps the callee name so the report can name it */
        if (ok)
        {
          snprintf(eng->proc_name, sizeof(eng->proc_name), "%s", outer_name);
          eng->nested = outer_nested;
        }
      }

      /* copy the globals back into the caller frame */
      if (ok)
      {
        for (gi = 0; gi < gcount; gi++)
        {
          EngVar* cdst = EngFindVar(eng, gnames[gi]);
          EngVar* csrc;

          if (cdst == NULL)
            continue;
          for (csrc = caller; csrc != NULL; csrc = csrc->next)
            if (strcmp(csrc->name, gnames[gi]) == 0)
              break;
          if (csrc == NULL)
            continue;
          if (cdst->is_object)
          {
            csrc->is_object = true;
            csrc->obj       = cdst->obj;
            csrc->defined   = cdst->defined;
          }
          else if (!csrc->is_object)
            EngSetVarTuple(eng, csrc, &cdst->tup);
        }
      }
    }

    /* Harvest before the formals disappear. A formal that never received a
       value leaves the caller variable untouched, as the shipped engine does. */
    if (ok)
    {
      for (k = 0; k < pr->param_count; k++)
      {
        EngParam const* p = &pr->params[k];
        EngVar*         v;

        if (!out_has[k])
          continue;
        v = EngFindVar(eng, p->name);
        if (v == NULL || !v->defined)
          continue;
        if (p->kind == 'O')
        {
          if (!v->is_object)
          {
            snprintf(msg, sizeof(msg),
                     "procedure '%s' did not produce the object '%s'",
                     pr->name, p->name);
            EngFail(eng, H_MSG_FAIL, msg);
            ok = false;
            break;
          }
          {
            /* The frame is released before the value is published, so the
               harvested object needs a value of its own (EngObjectValue). */
            out_obj[k] = EngObjectValue(v->obj);
          }
          out_got[k] = true;
        }
        else
        {
          if (v->is_object)
          {
            snprintf(msg, sizeof(msg),
                     "procedure '%s' produced an object for the control '%s'",
                     pr->name, p->name);
            EngFail(eng, H_MSG_FAIL, msg);
            ok = false;
            break;
          }
          F_copy_tuple(&v->tup, &out_tup[k]);
          out_got[k] = true;
        }
      }
    }

    /* Drop the callee frame: its variables and the object references they still
       hold belong to this call. The frame used to be dropped by only
       re-pointing eng->vars at the caller, which leaked every local and every
       object key a procedure left behind. Harvested outputs already own a
       reference of their own (taken above) and borrowed vectors are not the
       frame's to free. */
    {
      EngVar* cv = eng->vars;

      while (cv != NULL)
      {
        EngVar* next = cv->next;
        int     is_bound = 0;
        int     bi;

        /* Borrowed formals are the caller's values, so they are not released
           here; everything else in this frame belongs to the call. */
        (void)bi;
        (void)is_bound;
        if (cv->is_object && cv->obj != (Hobject)0 && !cv->obj_borrowed)
          (void)clear_obj(cv->obj);
        if (cv->vec != NULL && !cv->vec_borrowed)
          EngVecFree((EngVec*)cv->vec);
        F_destroy_tuple(&cv->tup);
        free(cv->name);
        free(cv);
        cv = next;
      }
      eng->vars = NULL;
    }

    eng->vars  = caller;
    eng->prog  = outer_prog;
    outer_prog = NULL;
  }
  if (outer_prog != NULL)
    eng->prog = outer_prog;

  if (PF_ON())
  {
    /* Nested calls are timed by their own frame, so only the exclusive part is
       accumulated here; otherwise the total would be the whole recursion. */
    g_pf_call += PfNow() - pf_t0;
    g_pf_self += (PfNow() - pf_t0) - (g_pf_call - pf_child);
    g_pf_n_call++;
  }
  /* Publish into the caller variables. A non variable argument was accepted and
     its result is dropped. */
  if (ok)
  {
    for (k = 0; k < pr->param_count; k++)
    {
      EngVar* v;

      if (!out_has[k] || !out_got[k])
        continue;
      if (pr->params[k].kind == 'O')
      {
        if (out_obj[k] == 0)
          continue;
        v = EngDefineVar(eng, out_target[k]);
        if (v == NULL)
        {
          ok = false;
          break;
        }
        F_destroy_tuple(&v->tup);
        v->tup       = (Htuple)HCTUPLE_INITIALIZER;
        v->is_object = true;
        v->obj       = out_obj[k];
        v->defined   = true;
        out_obj[k]   = (Hobject)0; /* ownership moved to the caller variable */
      }
      else
      {
        v = EngDefineVar(eng, out_target[k]);
        if (v == NULL)
        {
          ok = false;
          break;
        }
        EngSetVarTuple(eng, v, &out_tup[k]);
      }
    }
  }

  for (k = 0; k < n_slots; k++)
  {
    /* an output object that never reached a caller variable would keep its
       reference for ever */
    if (out_obj[k] != (Hobject)0)
      (void)clear_obj(out_obj[k]);
    F_destroy_tuple(&out_tup[k]);
    F_destroy_tuple(&in_tup[k]);
  }
  return ok;
}


/* ---------------------------------------------------------- list_image_files
 *
 * list_image_files (ImageDirectory, Extensions, Options : : : ImageFiles)
 *
 * Ported from the shipped HDevelop procedure
 * procedures/general/list_image_files.hdvp.  Running that .hdvp through the
 * engine answers an empty tuple, because the engine drops its
 * tuple_regexp_replace line (HTS_POST_LOG shows no opid 112 at all while the
 * identical statement works from a main program), so the procedure is
 * reproduced here directly instead of depending on that path.
 *
 * Behaviour taken from the procedure text:
 *   - Extensions [] / '' / 'default' means the full image suffix list
 *   - ImageDirectory may be a tuple; every entry is first tried as given and
 *     then under each entry of get_system('image_dir') (HALCONIMAGES, ';'
 *     separated on Windows), the first directory that exists wins
 *   - only files whose name ends in one of the extensions are kept, matched
 *     case insensitively
 *   - the result uses '/' separators and has no doubled ones
 */

static char const* const g_image_ext_default[] = {
    "ima", "tif",  "tiff", "gif",  "bmp",  "jpg", "jpeg",
    "jp2", "jxr",  "png",  "pcx",  "ras",  "xwd", "pbm",
    "pnm", "pgm",  "ppm",  NULL};

static bool EngPathIsDir(char const* path)
{
  DWORD attr = GetFileAttributesA(path);

  return attr != INVALID_FILE_ATTRIBUTES &&
         (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

/* Case insensitive "does name end with .ext". */
static bool EngHasExtension(char const* name, char const* ext)
{
  size_t nlen = strlen(name);
  size_t elen = strlen(ext);

  if (nlen < elen)
    return false;
  return _stricmp(name + nlen - elen, ext) == 0;
}

/* Append one string to `acc` through tuple_concat so the engine keeps
 * ownership of the tuple memory. */
static bool EngAppendString(EngEngine* eng, Htuple* acc, char const* value)
{
  Htuple one = (Htuple)HCTUPLE_INITIALIZER;
  Htuple in[2];
  Htuple res = (Htuple)HCTUPLE_INITIALIZER;
  bool   ok;

  EngMakeString(&one, value);
  in[0] = *acc;
  in[1] = one;
  ok    = EngCallByName(eng, "tuple_concat", in, 2, &res);
  F_destroy_tuple(&one);
  if (!ok)
    return false;
  F_destroy_tuple(acc);
  *acc = res;
  return true;
}

static bool EngBuiltinListImageFiles(EngEngine* eng, EngStmt const* st)
{
  Htuple  dirs_in = (Htuple)HCTUPLE_INITIALIZER;
  Htuple  exts_in = (Htuple)HCTUPLE_INITIALIZER;
  Htuple  opts_in = (Htuple)HCTUPLE_INITIALIZER;
  Htuple  result  = (Htuple)HCTUPLE_INITIALIZER;
  char    exts[32][16];
  int     n_ext = 0;
  char    opts[512] = "";
  char    buf[4096];
  char const* env;
  EngVar* out;
  INT4_8  d;
  bool    ok = true;

  if (st->argc != 4 || st->args[3] == NULL)
    return true; /* the shipped engine skips calls it cannot resolve */

  if (!EngEval(eng, st->args[0], &dirs_in))
    return false;
  if (!EngEval(eng, st->args[1], &exts_in))
  {
    F_destroy_tuple(&dirs_in);
    return false;
  }
  if (!EngEval(eng, st->args[2], &opts_in))
  {
    F_destroy_tuple(&dirs_in);
    F_destroy_tuple(&exts_in);
    return false;
  }

  /* Extensions */
  if (exts_in.num == 0)
  {
    int i;

    for (i = 0; g_image_ext_default[i] != NULL && n_ext < 31; i++)
      snprintf(exts[n_ext++], sizeof exts[0], ".%s", g_image_ext_default[i]);
  }
  else
  {
    INT4_8 i;

    for (i = 0; i < exts_in.num && n_ext < 31; i++)
    {
      char const* e = EngElemText(&exts_in, i, buf, sizeof buf);

      if (e == NULL)
        continue;
      if (*e == '\0' || strcmp(e, "default") == 0)
      {
        int k;

        n_ext = 0;
        for (k = 0; g_image_ext_default[k] != NULL && n_ext < 31; k++)
          snprintf(exts[n_ext++], sizeof exts[0], ".%s", g_image_ext_default[k]);
        break;
      }
      snprintf(exts[n_ext], sizeof exts[0], ".%s", e);
      n_ext++;
    }
  }

  /* Options: passed on to list_files as given, plus 'files' */
  {
    INT4_8 i;

    for (i = 0; i < opts_in.num; i++)
    {
      char const* o = EngElemText(&opts_in, i, buf, sizeof buf);

      if (o == NULL || *o == '\0')
        continue;
      if (opts[0] != '\0')
        strncat(opts, ",", sizeof opts - strlen(opts) - 1);
      strncat(opts, o, sizeof opts - strlen(opts) - 1);
    }
  }

  env = getenv("HALCONIMAGES");

  for (d = 0; d < dirs_in.num; d++)
  {
    char const* dir = EngElemText(&dirs_in, d, buf, sizeof buf);
    char        cand[4][4096];
    int         n_cand = 0;
    int         c;
    char const* found = NULL;

    if (dir == NULL || *dir == '\0')
      dir = ".";
    snprintf(cand[n_cand++], sizeof cand[0], "%s", dir);
    if (env != NULL)
    {
      char const* at = env;

      while (*at != '\0' && n_cand < 4)
      {
        char const* semi = strchr(at, ';');
        size_t      len  = semi != NULL ? (size_t)(semi - at) : strlen(at);

        if (len > 0)
        {
          snprintf(cand[n_cand], sizeof cand[0], "%.*s/%s", (int)len, at, dir);
          n_cand++;
        }
        if (semi == NULL)
          break;
        at = semi + 1;
      }
    }
    for (c = 0; c < n_cand; c++)
      if (EngPathIsDir(cand[c]))
      {
        found = cand[c];
        break;
      }
    if (found == NULL)
      continue;

    /* list_files (found, ['files', opts...], AllFiles) */
    {
      Htuple dir_t = (Htuple)HCTUPLE_INITIALIZER;
      Htuple opt_t = (Htuple)HCTUPLE_INITIALIZER;
      Htuple in[2];
      Htuple all = (Htuple)HCTUPLE_INITIALIZER;
      INT4_8 a;

      EngMakeString(&dir_t, found);
      (void)EngAppendString(eng, &opt_t, "files");
      if (opts[0] != '\0')
      {
        char* tok = opts;

        while (tok != NULL && *tok != '\0')
        {
          char* comma = strchr(tok, ',');

          if (comma != NULL)
            *comma = '\0';
          (void)EngAppendString(eng, &opt_t, tok);
          tok = comma != NULL ? comma + 1 : NULL;
        }
      }
      in[0] = dir_t;
      in[1] = opt_t;
      if (!EngCallByName(eng, "list_files", in, 2, &all))
      {
        F_destroy_tuple(&dir_t);
        F_destroy_tuple(&opt_t);
        ok = false;
        break;
      }
      F_destroy_tuple(&dir_t);
      F_destroy_tuple(&opt_t);

      for (a = 0; a < all.num; a++)
      {
        char const* name = EngElemText(&all, a, buf, sizeof buf);
        int         k;
        bool        keep = false;

        if (name == NULL)
          continue;
        for (k = 0; k < n_ext; k++)
          if (EngHasExtension(name, exts[k]))
          {
            keep = true;
            break;
          }
        if (!keep)
          continue;
        {
          /* normalise separators: '\' -> '/', and collapse "//" */
          char flat[4096];
          size_t w = 0;
          size_t r;

          for (r = 0; name[r] != '\0' && w + 1 < sizeof flat; r++)
          {
            char ch = name[r] == '\\' ? '/' : name[r];

            if (ch == '/' && w > 0 && flat[w - 1] == '/')
              continue;
            flat[w++] = ch;
          }
          flat[w] = '\0';
          if (!EngAppendString(eng, &result, flat))
          {
            ok = false;
            break;
          }
        }
      }
      F_destroy_tuple(&all);
    }
    if (!ok)
      break;
  }

  out = EngDefineVar(eng, st->args[3]->name);
  if (out != NULL)
    EngSetVarTuple(eng, out, &result);
  F_destroy_tuple(&result);
  F_destroy_tuple(&dirs_in);
  F_destroy_tuple(&exts_in);
  F_destroy_tuple(&opts_in);
  return ok;
}

/* --------------------------------------------------------- operator call */

/* A vector element as an operator argument: `V.at(i)` / `V.at(i).at(j)`.
   use_vector_variables.hdvp writes
       scale_image (Image, OutputObjectVector.at(I), ...)
   so an iconic output may address a vector leaf instead of a plain variable. */
static bool EngIsVecElem(EngExpr const* arg)
{
  return arg != NULL && arg->kind == EX_CALL_FN && arg->name != NULL &&
         strcmp(arg->name, "_vec_at") == 0;
}

static bool EngCallOperator(EngEngine* eng, EngStmt const* st);

/* par_start/par_join/convert_vector_to_tuple are HDevelop builtins the shipped
   engine resolves without an operator table entry: par_* are parallel execution
   constructs and convert_vector_to_tuple operates on HDevelop vectors.  The
   sequential stand-in runs the par_start procedure inline and hands out integer
   thread handles; par_join is then a no-op.  That is observably equivalent for
   programs whose threads meet through message queues (the only communication
   the acceptance suite uses): producers fill the queue and a later consumer
   drains it, in either order. */
static bool EngAssignVec(EngEngine* eng, EngStmt const* st, Htuple const* value);

static bool EngBuiltinParallelName(char const* name)
{
  if (name == NULL)
    return false;
  return strcmp(name, "par_start") == 0 || strcmp(name, "par_join") == 0 ||
         strcmp(name, "convert_vector_to_tuple") == 0;
}

static bool EngBuiltinParStart(EngEngine* eng, EngStmt const* st)
{
  EngProgram* owner = NULL;
  int         pi;
  Htuple      handle = (Htuple)HCTUPLE_INITIALIZER;
  EngVar*     v;

  if (st->par_proc == NULL || st->par_proc[0] == '\0')
    return true; /* a malformed par_start is dropped like an unresolvable call */
  pi = EngFindProc(eng, st->par_proc, &owner);
  if (pi < 0 && EngLoadProcedure(eng, st->par_proc) != NULL)
    pi = EngFindProc(eng, st->par_proc, &owner);
  if (pi < 0)
  {
    /* Not a procedure: par_start may launch an operator (including an
       extension package operator), which the shipped engine runs on its
       thread. Sequential stand-in: execute it inline, then still hand out
       the thread handle so the matching par_join sees the same shape. */
    EngStmt call = *st;
    call.name     = st->par_proc;
    call.par_proc = NULL;
    if (!EngCallOperator(eng, &call))
    {
      /* A par_start body failing is not catchable by the parent's try: the
         shipped engine reports it at the par_start line but names the operator
         inside the thread ("line: 3, read_image: File not found").  Mark the
         failure hard and take that operator name. */
      eng->exc_hard = true;
      if (st->par_proc != NULL)
        snprintf(eng->exc_op, sizeof(eng->exc_op), "%s", st->par_proc);
      snprintf(eng->exc_proc, sizeof(eng->exc_proc), "%s", eng->proc_name);
      return false;
    }
    goto hand_out_handle;
  }
  if (!EngCallProcedure(eng, owner, pi, st))
  {
    eng->exc_hard = true; /* see the operator branch above */
    return false;
  }
  if (st->par_target == NULL || st->par_target[0] == '\0')
    return true; /* par_start : proc (args) without a handle target */
hand_out_handle:
  F_create_tuple_i(&handle, (Hlong)(1000 + eng->thread_seq++));
  if (st->par_idx_len > 0)
  {
    /* par_start<V.at(i)> : the handle goes into the addressed vector leaf.
       EngAssignVec owns the create-or-replace walk for exactly this shape. */
    EngStmt at = *st;

    at.name         = st->par_target;
    at.vec_idx      = st->par_idx;
    at.vec_idx_len  = st->par_idx_len;
    if (!EngAssignVec(eng, &at, &handle))
    {
      F_destroy_tuple(&handle);
      return false;
    }
  }
  else
  {
    v = EngDefineVar(eng, st->par_target);
    if (v == NULL)
    {
      F_destroy_tuple(&handle);
      return false;
    }
    EngSetVarTuple(eng, v, &handle);
  }
  F_destroy_tuple(&handle);
  return true;
}

/* convert_vector_to_tuple (V_convert_vector_to_tuple in HALCON/C) concatenates
   the tuple leafs of a tuple vector into one tuple.  The engine keeps vectors
   in EngVec, so the concat walks the tree depth first instead of calling the
   C interface.  Element-wise copy through the F_set_* setters, which convert
   the result to a mixed tuple on the first kind change, the same way the
   tuple_concat operator builds its result. */
static Hlong EngVecCountTupleLeaves(EngVec* v)
{
  Hlong total = 0;
  int   i;

  if (v == NULL)
    return 0;
  if (v->dim <= 1)
  {
    for (i = 0; i < v->len; i++)
      total += v->kids[i].tup.num;
    return total;
  }
  for (i = 0; i < v->len; i++)
    total += EngVecCountTupleLeaves(&v->kids[i]);
  return total;
}

static void EngVecAppendTupleLeaves(EngVec* v, Htuple* acc, Hlong* at)
{
  int i;

  if (v == NULL || acc == NULL || at == NULL)
    return;
  if (v->dim <= 1)
  {
    for (i = 0; i < v->len; i++)
    {
      Htuple const* leaf = &v->kids[i].tup;
      INT4_8        k;

      for (k = 0; k < leaf->num; k++)
      {
        switch (EngElemKind(leaf, k))
        {
          case 1:
            F_set_i(acc, (Hlong)EngElemLong(leaf, k), *at);
            break;
          case 2:
            F_set_d(acc, EngElemDouble(leaf, k), *at);
            break;
          case 3:
          {
            char const* s = EngElemString(leaf, k);

            F_set_s(acc, s != NULL ? s : "", *at);
            break;
          }
          case 5:
            F_set_h(acc, EngElemHandle(leaf, k), *at);
            break;
          default:
            F_set_i(acc, (Hlong)EngElemLong(leaf, k), *at);
            break;
        }
        (*at)++;
      }
    }
    return;
  }
  for (i = 0; i < v->len; i++)
    EngVecAppendTupleLeaves(&v->kids[i], acc, at);
}

static bool EngBuiltinConvertVectorToTuple(EngEngine* eng, EngStmt const* st)
{
  EngVar* v;
  EngVar* out;
  Htuple  result = (Htuple)HCTUPLE_INITIALIZER;

  if (st->argc != 2 || st->args[0] == NULL || st->args[1] == NULL ||
      st->args[0]->kind != EX_VAR || st->args[1]->kind != EX_VAR)
    return true; /* the shipped engine skips calls it cannot resolve */
  v = EngFindVar(eng, st->args[0]->name);
  if (v == NULL || v->vec == NULL)
    goto skip; /* an undefined input reads as a skipped call */
  {
    Hlong total = EngVecCountTupleLeaves((EngVec*)v->vec);
    Hlong at    = 0;

    if (total > 0)
    {
      F_create_tuple_type(&result, total, INT_PAR);
      EngVecAppendTupleLeaves((EngVec*)v->vec, &result, &at);
    }
  }
  out = EngDefineVar(eng, st->args[1]->name);
  if (out == NULL)
  {
    F_destroy_tuple(&result);
    return false;
  }
  EngSetVarTuple(eng, out, &result);
  F_destroy_tuple(&result);
  return true;

skip:
  F_destroy_tuple(&result);
  return true;
}

static bool EngBuiltinParallel(EngEngine* eng, EngStmt const* st)
{
  if (strcmp(st->name, "par_start") == 0)
    return EngBuiltinParStart(eng, st);
  if (strcmp(st->name, "par_join") == 0)
    return true; /* the sequential model finished every "thread" at par_start */
  return EngBuiltinConvertVectorToTuple(eng, st);
}

static bool EngCallOperator(EngEngine* eng, EngStmt const* st)
{
  HOpSig const* sig = HOpSigFind(st->name);
  Hproc_handle  proc = NULL;
  Herror        err;
  int           i;
  /* object parameters are numbered from 1, control parameters from 0, and the
     input and output sequences are numbered independently. Confirmed against
     the shipped T_threshold / T_get_image_size / T_distance_pp. */
  int           in_obj   = 0;
  int           out_obj  = 0;
  int           in_ctrl  = 0;
  int           out_ctrl = 0;
  char          msg[192];
  /* input tuples are bound by reference (HcStoreICT), so they have to outlive
     the call; output tuples are bound by HcInitOCT and receive the result in
     place */
  Htuple        in_keep[ENG_MAX_CTRL];
  Htuple        out_keep[ENG_MAX_CTRL];
  int           in_used  = 0;
  int           out_used = 0;

  /* list_image_files is a HDevelop library procedure whose .hdvp does not run
     correctly through this engine yet; it is served natively instead. */
  if (eng != NULL && st != NULL && st->name != NULL &&
      strcmp(st->name, "list_image_files") == 0)
    return EngBuiltinListImageFiles(eng, st);

  /* par_start/par_join/convert_vector_to_tuple are HDevelop builtins, not
     operator calls (see EngBuiltinParallelName). */
  if (eng != NULL && st != NULL && EngBuiltinParallelName(st->name))
    return EngBuiltinParallel(eng, st);

  /* A user procedure shadows an operator of the same name, and an external
     procedure is only looked for when neither exists, so the common case (an
     operator call) never touches the file system. */
  {
    EngProgram* owner = NULL;
    int         local = EngFindProc(eng, st->name, &owner);

    if (local < 0 && HOpSigFind(st->name) == NULL &&
        EngLoadProcedure(eng, st->name) != NULL)
      local = EngFindProc(eng, st->name, &owner);
    if (local >= 0)
      return EngCallProcedure(eng, owner, local, st);
  }

  /* A dev_* name is neither an operator nor a procedure file: it is the hook
     the host's HDevOperatorImplCpp subclass implements (HANDOVER 16.18). */
  if (EngDevDispatch(eng, st))
    return true;

  for (i = 0; i < ENG_MAX_CTRL; i++)
  {
    in_keep[i]  = (Htuple)HCTUPLE_INITIALIZER;
    out_keep[i] = (Htuple)HCTUPLE_INITIALIZER;
  }

  /* Neither an unknown operator nor a wrong argument count is an error in the
     shipped engine: the whole call is skipped and the script continues
     (measured: count_obj with one extra argument, area_center with one missing
     and one extra, and a made up operator name all leave `after := 1`
     reachable and report nothing). */
  if (sig == NULL)
  {
    return true;
  }
  if (st->argc != sig->argc)
  {
    return true;
  }

  err = HcPreCall((int)sig->opid, &proc);
  if (err != H_MSG_OK || proc == NULL)
  {
    snprintf(msg, sizeof(msg), "cannot start a call for '%s'", st->name);
    EngFail(eng, err, msg);
    return false;
  }

  /* Control outputs are already registered by EngPreDeclare. An iconic output
     is registered only once the call really produced it, which is why a failed
     read_image leaves no Img behind (w2) while a successful one does. */

  /* pass 1: bind inputs, initialize outputs */
  for (i = 0; i < st->argc; i++)
  {
    char const kind = sig->kinds[i];
    EngExpr*   arg  = st->args[i];

    if (kind == 'I')
    {
      EngVar* v;
      in_obj++;
      if (arg->kind != EX_VAR)
      {
        EngFail(eng, H_MSG_FAIL, "an input object must be a variable");
        goto fail;
      }
      v = EngFindVar(eng, arg->name);
      /* A name that was never seen makes the shipped engine skip the call
         silently and leave the output variables unset, while a variable that
         exists because it was declared as an output but never received an
         object is reported with #21060. */
      if (v == NULL)
        goto skip;
      if (!v->defined)
      {
        snprintf(msg, sizeof(msg),
                 "Iconic variable '%s' is not instantiated (no value)",
                 arg->name);
        EngFail(eng, 21060, msg);
        goto fail;
      }
      if (!v->is_object)
        goto skip;
      err = HcStoreIO(proc, in_obj, v->obj);
      if (err != H_MSG_OK)
      {
        /* EngFailOperator keeps Exception[3] at the constant "LITE
           operator error"; a per-variable message here put "cannot bind
           the object 'R2'" where the shipped engine reports the
           constant (measured on tests/hdev/errors.hdev E3..E8). */
        EngFailOperator(eng, st->name, err);
        goto fail;
      }
    }
    else if (kind == 'O')
    {
      out_obj++;
      if (arg->kind != EX_VAR && !EngIsVecElem(arg))
      {
        EngFail(eng, H_MSG_FAIL, "an output object must be a variable");
        goto fail;
      }
    }
    else if (kind == 'i')
    {
      Htuple* keep = &in_keep[in_used];
      if (!EngEval(eng, arg, keep))
        goto fail;
      in_used++;
      err = HcStoreICT(proc, in_ctrl, keep);
      in_ctrl++;
      if (err != H_MSG_OK)
      {
        EngFail(eng, err, "cannot bind an input control parameter");
        goto fail;
      }
    }
    else /* 'o' */
    {
      if (arg->kind != EX_VAR)
      {
        EngFail(eng, H_MSG_FAIL, "an output tuple must be a variable");
        goto fail;
      }
      HcInitOCT(proc, out_ctrl, &out_keep[out_used]);
      out_used++;
      out_ctrl++;
    }
  }

  err = HcCall(proc);
  if (err != H_MSG_OK)
  {
    /* Read the package's own reason while the call context still exists (codes
       above 9999 are extension operators; HErrText consumes the slot). */
    char        ext_text[1024];
    char const* ext = NULL;

    ext_text[0] = 0;
    if (err > 9999)
    {
      /* A package states its reason in one of two records: the plain text slot
         (HSetErrText, mirrored per thread and read with HErrText) or the
         extended slot HSetExtendedErrorInfo fills -- the shape the extension
         packages in this tree use, since the plain one has no proc handle to
         hang the message on. The extended record belongs to the call context,
         so it is read before HcPostCall drops it. */
      char const* last = HtsExtLastErrText();

      if (last != NULL && last[0] != 0)
        snprintf(ext_text, sizeof ext_text, "%s", last);
      else if (HtsGetExtendedErrorInfo(proc, ext_text, sizeof ext_text) ==
               (INT4_8)err)
      {
        /* filled in place; an empty message stays empty */
      }
      else if (HErrText(err, ext_text) != H_MSG_OK)
        ext_text[0] = 0;
      if (ext_text[0] != 0)
        ext = ext_text;
    }
    HcPostCall(proc, H_MSG_OK);
    for (i = 0; i < in_used; i++)
      F_destroy_tuple(&in_keep[i]);
    for (i = 0; i < out_used; i++)
      F_destroy_tuple(&out_keep[i]);
    EngFailCall(eng, err, ext);
    return false;
  }

  /* pass 2: collect the outputs */
  {
    int in_index  = 0;
    int out_index = 0;
    int out_slot  = 0;

    for (i = 0; i < st->argc; i++)
    {
      char const kind = sig->kinds[i];
      EngExpr*   arg  = st->args[i];

      if (kind == 'I')
        in_index++;
      else if (kind == 'O')
      {
        Hobject value = 0;
        EngVar* v;
        out_index++;
        err = HcStoreOO(proc, out_index, &value, H_MSG_OK);
        if (err != H_MSG_OK)
        {
          snprintf(msg, sizeof(msg), "operator '%s' did not set its output (%d)",
                   st->name, (int)err);
          HcPostCall(proc, H_MSG_OK);
          for (i = 0; i < in_used; i++)
            F_destroy_tuple(&in_keep[i]);
          for (i = 0; i < out_used; i++)
            F_destroy_tuple(&out_keep[i]);
          EngFail(eng, err, msg);
          return false;
        }
        if (EngIsVecElem(arg))
        {
          /* The result goes into the addressed vector leaf, which the formal
             already shares with the caller. */
          EngVec* owned = NULL;
          EngVec* leaf  = EngVecResolve(eng, arg, &owned);

          if (leaf == NULL)
          {
            EngVecFree(owned);
            goto fail_after;
          }
          leaf->is_object = 1;
          leaf->obj       = value;
          EngVecFree(owned);
          continue;
        }
        v = EngDefineVar(eng, arg->name);
        if (v == NULL)
          goto fail_after;
        if (v->is_object)
        {
          if (v->obj != (Hobject)0 && !v->obj_borrowed &&
              eng->pending_obj_clear_n < 32)
            eng->pending_obj_clear[eng->pending_obj_clear_n++] = v->obj;
          v->is_object    = false;
          v->obj          = (Hobject)0;
          v->obj_borrowed = 0;
        }
        F_destroy_tuple(&v->tup);
        v->tup          = (Htuple)HCTUPLE_INITIALIZER;
        v->is_object    = true;
        v->obj          = value;
        v->defined      = true;
      }
      else if (kind == 'i')
      {
        /* nothing to collect */
      }
      else /* 'o' */
      {
        EngVar* v = EngDefineVar(eng, arg->name);
        if (v == NULL)
          goto fail_after;
        EngSetVarTuple(eng, v, &out_keep[out_slot]);
        out_slot++;
      }
    }
  }

  HcPostCall(proc, H_MSG_OK);
  {
    int pc;

    for (pc = 0; pc < eng->pending_obj_clear_n; pc++)
      (void)clear_obj(eng->pending_obj_clear[pc]);
    eng->pending_obj_clear_n = 0;
  }
  for (i = 0; i < in_used; i++)
    F_destroy_tuple(&in_keep[i]);
  for (i = 0; i < out_used; i++)
    F_destroy_tuple(&out_keep[i]);
  return true;

fail_after:
  HcPostCall(proc, H_MSG_OK);
  {
    int pc;

    for (pc = 0; pc < eng->pending_obj_clear_n; pc++)
      (void)clear_obj(eng->pending_obj_clear[pc]);
    eng->pending_obj_clear_n = 0;
  }
  for (i = 0; i < in_used; i++)
    F_destroy_tuple(&in_keep[i]);
  for (i = 0; i < out_used; i++)
    F_destroy_tuple(&out_keep[i]);
  return false;

skip:
  HcPostCall(proc, H_MSG_OK);
  {
    int pc;

    for (pc = 0; pc < eng->pending_obj_clear_n; pc++)
      (void)clear_obj(eng->pending_obj_clear[pc]);
    eng->pending_obj_clear_n = 0;
  }
  for (i = 0; i < in_used; i++)
    F_destroy_tuple(&in_keep[i]);
  for (i = 0; i < out_used; i++)
    F_destroy_tuple(&out_keep[i]);
  return true;

fail:
  HcPostCall(proc, H_MSG_OK);
  {
    int pc;

    for (pc = 0; pc < eng->pending_obj_clear_n; pc++)
      (void)clear_obj(eng->pending_obj_clear[pc]);
    eng->pending_obj_clear_n = 0;
  }
  for (i = 0; i < in_used; i++)
    F_destroy_tuple(&in_keep[i]);
  for (i = 0; i < out_used; i++)
    F_destroy_tuple(&out_keep[i]);
  return false;
}/* ----------------------------------------------------------- statements */

static bool EngExecRange(EngEngine* eng, int from, int to);

static int EngFindMatching(EngStmt const* stmts, int i, int to,
                           EngStmtKind open, EngStmtKind close)
{
  int depth = 0;
  int j;

  for (j = i + 1; j < to; j++)
  {
    if (stmts[j].kind == open)
      depth++;
    else if (stmts[j].kind == close)
    {
      if (depth == 0)
        return j;
      depth--;
    }
  }
  return -1;
}

/* Run `from..to` up to the first elseif/else at this nesting level. */
static int EngBranchEnd(EngStmt const* stmts, int from, int end_at)
{
  int k  = from;
  int dd = 0;

  while (k < end_at)
  {
    EngStmtKind sk = stmts[k].kind;
    if (sk == ST_IF)
      dd++;
    else if (sk == ST_ENDIF)
      dd--;
    else if (dd == 0 && (sk == ST_ELSE || sk == ST_ELSEIF))
      break;
    k++;
  }
  return k;
}

/* Every call name an expression may use: a built in function, an operator the
   shipped signature table knows, a procedure of this program, or an external
   procedure file. */
static bool EngNameResolves(EngEngine* eng, char const* name)
{
  EngProgram* owner = NULL;
  int         i;

  if (name == NULL || name[0] == '\0')
    return false;
  if (EngBuiltinOpName(name) != NULL)
    return true;
  /* par_start/par_join/convert_vector_to_tuple resolve without an operator
     table entry (see EngBuiltinParallelName) */
  if (EngBuiltinParallelName(name))
    return true;
  /* the names the parser synthesises: `dict{}`, `D.a`, and the vector member
     functions `X.length()` / `X.at(i)` */
  if (strcmp(name, "create_dict") == 0 || strcmp(name, "_dict_get") == 0)
    return true;
  if (strcmp(name, "_vec_length") == 0 || strcmp(name, "_vec_at") == 0)
    return true;
  /* `dev_*` is not an operator: it is the host hook EngDevDispatch handles */
  for (i = 0; g_dev_sigs[i].name != NULL; i++)
    if (strcmp(g_dev_sigs[i].name, name) == 0)
      return true;
  if (HOpSigFind(name) != NULL)
    return true;
  if (EngFindProc(eng, name, &owner) >= 0)
    return true;
  if (EngLoadProcedure(eng, name) != NULL)
    return true;
  return false;
}

static bool EngExprResolvable(EngEngine* eng, EngExpr const* e)
{
  int i;

  if (e == NULL)
    return true;
  switch (e->kind)
  {
    case EX_CALL_FN:
      if (!EngNameResolves(eng, e->name))
        return false;
      break;
    default:
      break;
  }
  if (!EngExprResolvable(eng, e->a))
    return false;
  if (!EngExprResolvable(eng, e->b))
    return false;
  if (!EngExprResolvable(eng, e->c))
    return false;
  for (i = 0; i < e->item_count; i++)
    if (!EngExprResolvable(eng, e->items[i]))
      return false;
  for (i = 0; i < e->argc; i++)
    if (!EngExprResolvable(eng, e->args[i]))
      return false;
  return true;
}

/* A statement the shipped engine cannot compile is not part of the program: it
   is dropped at load time, its targets are never declared, and nothing is
   reported.  Measured with bin/hrun.exe -- `v := no_such_xyz(2)` leaves v out
   of the dump, a later `w := v` is dropped in turn, yet `head` and `tail`
   around them still run.  Deciding this before the statement runs keeps a call
   from taking effect halfway. */
/* A constant expression is folded while the program is compiled, so a failure
   inside it drops the statement instead of ending the run.  Measured with the
   shipped engine: `V := 1 / 0`, `V := 1 % 0`, `V := 'a' / 0` and
   `V := [1,2][9]` all leave the run going and report nothing, while the same
   computations on variables answer 1301. */
static bool EngExprIsConst(EngExpr const* e)
{
  int i;

  if (e == NULL)
    return true;
  if (e->kind == EX_LIT)
    return true;
  if (e->kind == EX_VAR)
    return false;
  /* A range is not folded: the shipped engine lowers [a:b:c] to a gen_sequence
     call, so a bad step is a run time #1301 that a try can catch -- while the
     arithmetic folds (1/0, 2*'a', [1,2][9]) are dropped at compile time. */
  if (e->kind == EX_RANGE)
    return false;
  if (!EngExprIsConst(e->a))
    return false;
  if (!EngExprIsConst(e->b))
    return false;
  if (!EngExprIsConst(e->c))
    return false;
  for (i = 0; i < e->item_count; i++)
    if (!EngExprIsConst(e->items[i]))
      return false;
  for (i = 0; i < e->argc; i++)
    if (!EngExprIsConst(e->args[i]))
      return false;
  return true;
}

static bool EngConstFoldFails(EngEngine* eng, EngExpr const* e)
{
  Htuple value = (Htuple)HCTUPLE_INITIALIZER;
  int    status;
  Herror err;
  bool   exc_valid;

  if (e == NULL || !EngExprIsConst(e))
    return false;
  status    = eng->status;
  err       = eng->err;
  exc_valid = eng->exc_valid;
  if (EngEval(eng, e, &value))
  {
    F_destroy_tuple(&value);
    return false;
  }
  F_destroy_tuple(&value);
  eng->status    = status;
  eng->err       = err;
  eng->exc_valid = exc_valid;
  eng->message[0] = '\0';
  return true;
}


/* ---- what hrun -P reports -----------------------------------------------
 *
 * The shipped runtime finds the lines it cannot compile while LOADING, not
 * while running: `hrun -P <script>` prints its complaint and never executes a
 * single statement.  It also reports every offending line at once, and it
 * distinguishes two kinds, both measured:
 *
 *   no_such_operator_xyz (1, 2)        unresolved procedure call: 2: <name>
 *   read_image (Img)                   invalid program line: 2
 *   V := no_such_procedure_xyz (4)     invalid program line: 2
 *
 * i.e. only a statement that IS a call to an unknown name is "unresolved";
 * anything else (wrong arity, a call inside an expression) is merely invalid.
 * The numbers are statement numbers inside the procedure with comments not
 * counted, and the unresolved list is printed first, suppressing the other.
 *
 * These two walks collect that list on demand so hrun can report it before
 * running anything. */
typedef struct
{
  int         kind;   /* 0 unresolved, 1 invalid */
  int         index;  /* statement number inside its procedure */
  char const* name;   /* the unknown operator/procedure, kind 0 only */
} EngBadLine;

static int EngCollectBadLines(EngEngine* eng, EngBadLine* out, int cap)
{
  int          count = 0;
  int          p;

  if (eng == NULL || eng->prog == NULL)
    return 0;
  for (p = 0; p < eng->prog->proc_count; p++)
  {
    EngProc const* proc = &eng->prog->procs[p];
    int            seq = 0;
    int            i;

    if (proc->name == NULL || strcmp(proc->name, "main") != 0)
      continue;
    for (i = proc->stmt_begin; i < proc->stmt_end; i++)
    {
      EngStmt const* st = &eng->prog->stmts[i];

      if (st->kind == ST_COMMENT)
        continue;
      seq++;
      if (EngStmtResolvable(eng, st))
        continue;
      if (out != NULL && count < cap)
      {
        EngBadLine* b = &out[count];

        b->index = seq;
        b->name  = NULL;
        b->kind  = 1;
        /* A statement that is nothing but a call to an unknown name is the
           "unresolved procedure call" case. */
        if (st->name != NULL && st->expr == NULL && st->lhs_to == NULL &&
            st->argc > 0)
        {
          int                k;
          int                known = (HOpSigFind(st->name) != NULL) ||
                                     EngBuiltinParallelName(st->name);

          for (k = 0; !known && k < eng->prog->proc_count; k++)
            if (strcmp(eng->prog->procs[k].name, st->name) == 0)
              known = 1;
          if (!known)
          {
            b->kind = 0;
            b->name = st->name;
          }
        }
      }
      count++;
    }
  }
  return count;
}

int EngBadLineCount(EngEngine* eng)
{
  return EngCollectBadLines(eng, NULL, 0);
}

/* kind 0 unresolved, 1 invalid; index and name are filled when non-NULL. */
void EngBadLineAt(EngEngine* eng, int i, int* kind, int* index,
                  char const** name)
{
  EngBadLine* all;
  int         n = EngBadLineCount(eng);

  if (n <= 0 || i < 0 || i >= n)
    return;
  all = (EngBadLine*)calloc((size_t)n, sizeof(EngBadLine));
  if (all == NULL)
    return;
  EngCollectBadLines(eng, all, n);
  if (kind != NULL)
    *kind = all[i].kind;
  if (index != NULL)
    *index = all[i].index;
  if (name != NULL)
    *name = all[i].name;
  free(all);
}

static bool EngStmtResolvable(EngEngine* eng, EngStmt const* st)
{
  EngExpr*       parts[6] = {NULL, NULL, NULL, NULL, NULL, NULL};
  int            i;

  /* A statement that IS a call also has to name something that exists AND be
     called with the right number of arguments.  Only looking at the arguments
     let `no_such_operator_xyz (1, 2)` pass, while `v := no_such_operator_xyz (2)`
     was caught through the expression; and the arity matters too, because the
     shipped runtime calls `read_image (Img)` and `gen_rectangle1 (Reg,1,2,3,4,5)`
     invalid program lines rather than unresolved calls. */
  if (st->kind == ST_CALL && st->name != NULL)
  {
    HOpSig const* sig;

    if (!EngNameResolves(eng, st->name))
      return false;
    sig = HOpSigFind(st->name);
    if (sig != NULL && sig->argc >= 0 && st->argc != sig->argc)
      return false;
    /* HDevelop compiles a whole procedure against its declared names: a bare
       identifier in an input position must be a declared variable (assigned
       anywhere in the procedure, a formal parameter, or a registered output).
       An undeclared name makes the line invalid and the shipped engine drops
       it (measured: after the invalid `cv_estimate_affine_2d (:: ...)`
       experiment, `tuple_length (H2, L)` never runs and L stays unbound,
       while `q := never_seen + 1` still materializes the empty tuple because
       expressions auto-create unknown names at run time). Only control inputs
       can be checked here: object outputs intentionally are not predeclared. */
    if (sig != NULL && sig->argc >= 0 && st->argc == sig->argc)
    {
      int k;

      for (k = 0; k < st->argc; k++)
      {
        char kind = sig->kinds[k] != NULL ? sig->kinds[k] : 0;

        if (kind == 'i' && st->args[k] != NULL &&
            st->args[k]->kind == EX_VAR &&
            EngFindVar(eng, st->args[k]->name) == NULL)
          return false;
      }
    }
  }

  for (i = 0; i < 6; i++)
  {
    EngExpr* e = (i == 0) ? st->expr
                 : (i == 1) ? st->a
                 : (i == 2) ? st->b
                 : (i == 3) ? st->c
                 : (i == 4) ? st->lhs_index
                            : st->lhs_from;
    parts[i] = e;
    if (EngConstFoldFails(eng, e))
      return false;
    if (e != NULL && !EngExprResolvable(eng, e))
      return false;
  }
  if (EngConstFoldFails(eng, st->lhs_to))
    return false;
  if (st->lhs_to != NULL && !EngExprResolvable(eng, st->lhs_to))
    return false;
  for (i = 0; i < st->dict_path_len; i++)
    if (!EngExprResolvable(eng, st->dict_path[i].expr))
      return false;
  for (i = 0; i < st->argc; i++)
  {
    if (EngConstFoldFails(eng, st->args[i]))
      return false;
    if (!EngExprResolvable(eng, st->args[i]))
      return false;
  }
  return true;
}

/* X.at(i) := v and X.at(i).at(j) := v. The variable becomes a vector of the
   depth the index chain names, and the leaf takes the value. */
static bool EngAssignVec(EngEngine* eng, EngStmt const* st, Htuple const* value)
{
  EngVar* v;
  int     idx[ENG_MAX_CALL_PARAMS];
  int     n = 0;
  int     k;
  EngVec* leaf;

  v = EngDefineVar(eng, st->name);

  if (v == NULL || value == NULL)
    return false;
  for (k = 0; k < st->vec_idx_len && k < ENG_MAX_CALL_PARAMS; k++)
  {
    Htuple it = (Htuple)HCTUPLE_INITIALIZER;

    if (!EngEval(eng, st->vec_idx[k], &it))
      return false;
    idx[n++] = (int)EngElemLong(&it, 0);
    F_destroy_tuple(&it);
  }
  if (n == 0)
    return false;
  if (v->vec == NULL || v->vec_borrowed)
  {
    /* A borrowed tree is replaced by one this variable owns. */
    EngVec* fresh = EngVecNew(n, 0);

    if (fresh == NULL)
      return false;
    v->vec          = fresh;
    v->vec_borrowed = 0;
  }
  if (((EngVec*)v->vec)->dim < n)
  {
    /* The variable was built at a shallower depth by an earlier statement. */
    EngVec* deeper = EngVecNew(n, ((EngVec*)v->vec)->is_object);

    if (deeper == NULL)
      return false;
    EngVecFree((EngVec*)v->vec);
    v->vec = deeper;
  }
  leaf = EngVecWalk((EngVec*)v->vec, idx, n);
  if (leaf == NULL)
    return false;
  v->defined = true;
  EngVecSetTupleLeaf(leaf, value);
  return true;
}

/* EngExecOne: one statement, no block structure. */
static bool EngExecOne(EngEngine* eng, EngStmt const* st)
{
  switch (st->kind)
  {
    case ST_COMMENT:
    case ST_NOP:
    /* A `global ...` declaration only names a process wide variable; the values
       live in the engine, not in this frame, so running the statement has no
       effect here. The declaration is honoured where the C++ side asks for it. */
    case ST_GLOBAL:
      return true;
    case ST_ASSIGN:
    {
      Htuple value = (Htuple)HCTUPLE_INITIALIZER;
      EngVar* v;

      if (st->vec_idx != NULL)
      {
        bool done;
        Hobject obj;

        /* A vector element may hold an object: ObjectVector.at(i) :=
           GObjectVector.at(i) copies one, and Image := Vec.at(i) reads one. */
        if (EngEvalObjectExpr(eng, st->expr, &obj) && obj != (Hobject)0)
        {
          EngVar* t = EngDefineVar(eng, st->name);
          EngVec* leaf;
          int     idx[ENG_MAX_CALL_PARAMS];
          int     n = 0;
          int     k;

          if (t == NULL)
            return false;
          for (k = 0; k < st->vec_idx_len && k < ENG_MAX_CALL_PARAMS; k++)
          {
            Htuple it = (Htuple)HCTUPLE_INITIALIZER;

            if (!EngEval(eng, st->vec_idx[k], &it))
              return false;
            idx[n++] = (int)EngElemLong(&it, 0);
            F_destroy_tuple(&it);
          }
          if (n == 0)
            return false;
          if (t->vec == NULL)
            t->vec = EngVecNew(n, 1);
          leaf = EngVecWalk((EngVec*)t->vec, idx, n);
          if (leaf == NULL)
            return false;
          leaf->is_object = 1;
          leaf->obj       = obj;
          t->defined      = true;
          return true;
        }
        if (!EngEval(eng, st->expr, &value))
          return false;
        done = EngAssignVec(eng, st, &value);
        F_destroy_tuple(&value);
        return done;
      }
      if (st->lhs_index != NULL || st->lhs_from != NULL)
      {
        bool done;

        if (!EngEval(eng, st->expr, &value))
          return false;
        done = EngAssignAt(eng, st, &value);
        F_destroy_tuple(&value);
        return done;
      }
      if (st->dict_path_len > 0)
      {
        bool done;

        if (!EngEval(eng, st->expr, &value))
          return false;
        done = EngAssignDict(eng, st, &value);
        F_destroy_tuple(&value);
        return done;
      }

      if (st->expr != NULL && st->expr->kind == EX_CALL_FN &&
          st->expr->name != NULL && strcmp(st->expr->name, "_vec_at") == 0)
      {
        Hobject obj;

        if (EngEvalObjectExpr(eng, st->expr, &obj) && obj != (Hobject)0)
        {
          EngVar* t = EngDefineVar(eng, st->name);

          if (t == NULL)
            return false;
          t->is_object = true;
          t->obj       = obj;
          t->defined   = true;
          return true;
        }
      }
      /* `x := <never seen name>` does nothing at all in the shipped engine:
         neither side becomes instantiated. A declared but unset source is an
         error, which EngEval reports. */
      if (st->expr->kind == EX_VAR)
      {
        EngVar* src = EngFindVar(eng, st->expr->name);

        /* an unknown name leaves the target untouched in the shipped engine */
        if (src == NULL)
          return true;
        if (src->is_object)
        {
          /* `t := <iconic var>` makes t an iconic variable, which is why the
             name never shows up in a tuple dump (tests/hdev/semantics.hdev) */
          EngVar* dst = EngDefineVar(eng, st->name);

          if (dst == NULL)
            return false;
          F_destroy_tuple(&dst->tup);
          dst->tup       = (Htuple)HCTUPLE_INITIALIZER;
          dst->is_object = true;
          dst->obj       = src->obj;
          dst->defined   = src->defined;
          return true;
        }
      }
      if (!EngEval(eng, st->expr, &value))
        return false;
      if (eng->undefined)
      {
        F_destroy_tuple(&value);
        return true; /* the target stays undefined, like the shipped engine */
      }
      v = EngDefineVar(eng, st->name);
      if (v == NULL)
      {
        F_destroy_tuple(&value);
        return false;
      }
      EngSetVarTuple(eng, v, &value);
      F_destroy_tuple(&value);
      return true;
    }
    case ST_CALL:
      return EngCallOperator(eng, st);
    case ST_THROW:
    {
      /* `throw (x)` hands x to the enclosing catch verbatim: a string stays a
         string, a list stays a list, no 8 element wrapper is built. */
      Htuple value = (Htuple)HCTUPLE_INITIALIZER;

      if (st->expr != NULL && !EngEval(eng, st->expr, &value))
        return false;
      F_destroy_tuple(&eng->exc_value);
      F_copy_tuple(&value, &eng->exc_value);
      F_destroy_tuple(&value);
      eng->exc_valid = true;
      eng->exc_user  = true;
      eng->exc_code  = 21001;
      eng->exc_sub   = 21001;
      eng->exc_line  = st->line;
      snprintf(eng->exc_op, sizeof(eng->exc_op), "throw");
      snprintf(eng->exc_proc, sizeof(eng->exc_proc), "%s", eng->proc_name);
      {
        /* the uncaught form prints the value as a single quoted literal */
        char buf[512];
        char* at = buf;
        Hlong i;
        *at++ = '[';
        for (i = 0; i < eng->exc_value.num; i++)
        {
          if (i > 0)
          {
            *at++ = ',';
            *at++ = ' ';
          }
          if (eng->exc_value.val.type == STRING_PAR)
          {
            char const* t = eng->exc_value.elem.s[i];
            *at++ = '\'';
            while (t != NULL && *t != '\0' && at < buf + sizeof(buf) - 2)
              *at++ = *t++;
            *at++ = '\'';
          }
          else if (eng->exc_value.val.type == DOUBLE_PAR)
            at += snprintf(at, (size_t)(buf + sizeof(buf) - at), "%g",
                           eng->exc_value.elem.d[i]);
          else
            at += snprintf(at, (size_t)(buf + sizeof(buf) - at), "%lld",
                           (long long)eng->exc_value.elem.l[i]);
        }
        *at++ = ']';
        *at   = '\0';
        snprintf(eng->exc_detail, sizeof(eng->exc_detail), "%s", buf);
        snprintf(eng->message, sizeof(eng->message), "%s", buf);
      }
      eng->err    = 21001;
      eng->status = RUN_ERROR;
      return false;
    }
    case ST_BREAK:
      /* measured: a switch on anything but an integer runs every case block in
         source order and `break` does nothing, because the shipped engine drops
         the switch structure and keeps the statements (see EngExecSwitch) */
      if (eng->switch_seq == 0)
        eng->status = RUN_BREAK;
      return true;
    case ST_CONTINUE:
      eng->status = RUN_CONTINUE;
      return true;
    case ST_RETURN:
      eng->status = RUN_RETURN;
      return true;
    default:
      return true;
  }
}

/* switch (E) / case v: / default: / endswitch.
 *
 * Only an integer selector behaves like a switch: the first matching case wins,
 * execution then falls through every later case until `break` or `endswitch`
 * (measured: case 2 without break runs case 3 as well).  Any other selector --
 * a string, a tuple -- makes the shipped engine run *every* block in source
 * order with `break` inert (measured with 'x', 'zz', '' and [1,2]); that is
 * reproduced with the switch_seq counter. */
static bool EngExecSwitch(EngEngine* eng, int at, int to, int* next)
{
  EngProgram* prog = eng->prog;
  int         end_at;
  int         depth;
  int         k;
  int         start   = -1;
  int         def_at  = -1;
  Htuple      sel     = HCTUPLE_INITIALIZER;
  bool        integer;

  for (end_at = at, depth = 0; end_at < to; end_at++)
  {
    EngStmtKind kd = prog->stmts[end_at].kind;

    if (kd == ST_SWITCH)
      depth++;
    else if (kd == ST_ENDSWITCH)
    {
      depth--;
      if (depth == 0)
        break;
    }
  }
  if (end_at >= to)
    end_at = to - 1; /* unterminated: treat the rest of the range as the body */

  if (prog->stmts[at].expr == NULL)
  {
    EngFail(eng, H_MSG_FAIL, "switch without a selector");
    return false;
  }
  if (!EngEval(eng, prog->stmts[at].expr, &sel))
    return false;
  integer = (sel.num == 1 && EngElemKind(&sel, 0) == 1);

  if (integer)
  {
    INT4_8 v = EngElemLong(&sel, 0);

    for (k = at + 1; k < end_at; k++)
    {
      if (prog->stmts[k].kind == ST_DEFAULT)
        def_at = k;
      else if (prog->stmts[k].kind == ST_CASE && start < 0)
      {
        Htuple cv = HCTUPLE_INITIALIZER;

        if (prog->stmts[k].expr == NULL)
          continue;
        if (!EngEval(eng, prog->stmts[k].expr, &cv))
        {
          F_destroy_tuple(&sel);
          return false;
        }
        if (cv.num == 1 && EngElemKind(&cv, 0) == 1 &&
            EngElemLong(&cv, 0) == v)
          start = k;
        F_destroy_tuple(&cv);
      }
    }
    if (start < 0)
      start = (def_at >= 0) ? def_at : end_at;
  }
  F_destroy_tuple(&sel);

  if (!integer)
  {
    eng->switch_seq++;
    if (!EngExecRange(eng, at + 1, end_at))
    {
      eng->switch_seq--;
      return false;
    }
    eng->switch_seq--;
    if (eng->status == RUN_BREAK)
      eng->status = RUN_NORMAL;
    *next = end_at + 1;
    return true;
  }

  if (start >= end_at)
  {
    *next = end_at + 1;
    return true;
  }
  if (!EngExecRange(eng, start + 1, end_at))
    return false;
  if (eng->status == RUN_BREAK)
    eng->status = RUN_NORMAL;
  *next = end_at + 1;
  return true;
}

static bool EngExecIf(EngEngine* eng, int i, int to, int* next)
{
  EngProgram* prog   = eng->prog;
  int         depth  = 0;
  int         end_at = -1;
  int         j;

  for (j = i + 1; j < to; j++)
  {
    EngStmtKind k = prog->stmts[j].kind;
    if (k == ST_IF)
      depth++;
    else if (k == ST_ENDIF)
    {
      if (depth == 0)
      {
        end_at = j;
        break;
      }
      depth--;
    }
  }
  if (end_at < 0)
  {
    EngFail(eng, H_MSG_FAIL, "if without endif");
    return false;
  }

  /* walk the if/elseif chain until one condition holds */
  {
    int     body = i + 1;
    EngStmt* cond_st = &prog->stmts[i];

    for (;;)
    {
      Htuple cond = (Htuple)HCTUPLE_INITIALIZER;
      bool   taken;

      if (!EngEval(eng, cond_st->expr, &cond))
        return false;
      if (!EngCondOk(eng, &cond))
    {
      F_destroy_tuple(&cond);
      return false;
    }
    taken = EngTruth(&cond);
      F_destroy_tuple(&cond);

      if (taken)
      {
        if (!EngExecRange(eng, body, EngBranchEnd(prog->stmts, body, end_at)))
          return false;
        break;
      }

      /* advance to the next elseif, or the else branch */
      {
        int k  = body;
        int dd = 0;
        int found = -1;
        while (k < end_at)
        {
          EngStmtKind kk = prog->stmts[k].kind;
          if (kk == ST_IF)
            dd++;
          else if (kk == ST_ENDIF)
            dd--;
          else if (dd == 0 && kk == ST_ELSEIF)
          {
            found = k;
            break;
          }
          else if (dd == 0 && kk == ST_ELSE)
          {
            found = -2;
            break;
          }
          k++;
        }
        if (found == -1)
          break; /* no branch taken */
        if (found == -2)
        {
          if (!EngExecRange(eng, k + 1, end_at))
            return false;
          break;
        }
        body    = found + 1;
        cond_st = &prog->stmts[found];
      }
    }
  }
  *next = end_at + 1;
  return true;
}

static bool EngExecFor(EngEngine* eng, int i, int to, int* next)
{
  EngProgram* prog = eng->prog;
  int         end_at = EngFindMatching(prog->stmts, i, to, ST_FOR, ST_ENDFOR);
  EngStmt*    st     = &prog->stmts[i];
  Htuple      from   = (Htuple)HCTUPLE_INITIALIZER;
  Htuple      upto   = (Htuple)HCTUPLE_INITIALIZER;
  Htuple      step   = (Htuple)HCTUPLE_INITIALIZER;
  double      v;
  double      last;
  double      by = 1.0;
  EngVar*     loop;

  if (end_at < 0)
  {
    EngFail(eng, H_MSG_FAIL, "for without endfor");
    return false;
  }
  if (!EngEval(eng, st->a, &from))
    return false;
  if (!EngEval(eng, st->b, &upto))
  {
    F_destroy_tuple(&from);
    return false;
  }
  if (st->c != NULL)
  {
    if (!EngEval(eng, st->c, &step))
    {
      F_destroy_tuple(&from);
      F_destroy_tuple(&upto);
      return false;
    }
    by = EngFirstDouble(&step);
    F_destroy_tuple(&step);
  }
  v    = EngFirstDouble(&from);
  last = EngFirstDouble(&upto);
  F_destroy_tuple(&from);
  F_destroy_tuple(&upto);

  loop = EngDefineVar(eng, st->loop_var);
  if (loop == NULL)
    return false;

  while ((by > 0.0 && v <= last) || (by < 0.0 && v >= last))
  {
    Htuple iv = (Htuple)HCTUPLE_INITIALIZER;
    if (v == (double)(INT4_8)v)
      EngMakeLong(&iv, (INT4_8)v);
    else
      EngMakeDouble(&iv, v);
    EngSetVarTuple(eng, loop, &iv);
    F_destroy_tuple(&iv);

    if (!EngExecRange(eng, i + 1, end_at))
      return false;
    if (eng->status == RUN_BREAK)
    {
      eng->status = RUN_NORMAL;
      break;
    }
    if (eng->status == RUN_RETURN)
      return true;
    if (eng->status == RUN_CONTINUE)
      eng->status = RUN_NORMAL;
    v += by;
  }

  /* the shipped runtime leaves the loop variable at the first value that fails
     the loop test (for i := 1 to 3 ends with i = 4) */
  {
    Htuple iv = (Htuple)HCTUPLE_INITIALIZER;
    if (v == (double)(INT4_8)v)
      EngMakeLong(&iv, (INT4_8)v);
    else
      EngMakeDouble(&iv, v);
    EngSetVarTuple(eng, loop, &iv);
    F_destroy_tuple(&iv);
  }

  *next = end_at + 1;
  return true;
}

static bool EngExecWhile(EngEngine* eng, int i, int to, int* next)
{
  EngProgram* prog = eng->prog;
  int end_at = EngFindMatching(prog->stmts, i, to, ST_WHILE, ST_ENDWHILE);

  if (end_at < 0)
  {
    EngFail(eng, H_MSG_FAIL, "while without endwhile");
    return false;
  }
  for (;;)
  {
    Htuple cond = (Htuple)HCTUPLE_INITIALIZER;
    bool   go;
    if (!EngEval(eng, prog->stmts[i].expr, &cond))
      return false;
    if (!EngCondOk(eng, &cond))
    {
      F_destroy_tuple(&cond);
      return false;
    }
    go = EngTruth(&cond);
    F_destroy_tuple(&cond);
    if (!go)
      break;
    if (!EngExecRange(eng, i + 1, end_at))
      return false;
    if (eng->status == RUN_BREAK)
    {
      eng->status = RUN_NORMAL;
      break;
    }
    if (eng->status == RUN_RETURN)
      return true;
    if (eng->status == RUN_CONTINUE)
      eng->status = RUN_NORMAL;
  }
  *next = end_at + 1;
  return true;
}

static bool EngExecRepeat(EngEngine* eng, int i, int to, int* next)
{
  EngProgram* prog = eng->prog;
  int end_at = EngFindMatching(prog->stmts, i, to, ST_REPEAT, ST_UNTIL);

  if (end_at < 0)
  {
    EngFail(eng, H_MSG_FAIL, "repeat without until");
    return false;
  }
  for (;;)
  {
    Htuple cond = (Htuple)HCTUPLE_INITIALIZER;
    bool   stop;
    if (!EngExecRange(eng, i + 1, end_at))
      return false;
    if (eng->status == RUN_BREAK)
    {
      eng->status = RUN_NORMAL;
      break;
    }
    if (eng->status == RUN_RETURN)
      return true;
    if (eng->status == RUN_CONTINUE)
      eng->status = RUN_NORMAL;
    if (!EngEval(eng, prog->stmts[end_at].expr, &cond))
      return false;
    if (!EngCondOk(eng, &cond))
    {
      F_destroy_tuple(&cond);
      return false;
    }
    stop = EngTruth(&cond);
    F_destroy_tuple(&cond);
    if (stop)
      break;
  }
  *next = end_at + 1;
  return true;
}

/* try / catch / endtry.
 *
 * The catch variable is declared but left unset when the try block is entered,
 * so a try that never throws still leaves the name in a dump as [] while
 * reading it reports #21061 (measured: w1, w13). The value that a catch
 * receives is either the 8 element HALCON exception tuple or, for `throw`,
 * whatever the thrown expression evaluated to.
 */
static bool EngExecTry(EngEngine* eng, int i, int to, int* next)
{
  EngProgram* prog     = eng->prog;
  int         catch_at = -1;
  int         end_at   = -1;
  int         depth    = 0;
  int         j;
  bool        ok;
  char const* var;

  for (j = i + 1; j < to; j++)
  {
    EngStmtKind k = prog->stmts[j].kind;
    if (k == ST_TRY)
      depth++;
    else if (k == ST_ENDTRY)
    {
      if (depth == 0)
      {
        end_at = j;
        break;
      }
      depth--;
    }
    else if (k == ST_CATCH && depth == 0 && catch_at < 0)
      catch_at = j;
  }
  if (end_at < 0)
  {
    EngFail(eng, H_MSG_FAIL, "try without endtry");
    return false;
  }
  *next = end_at + 1;

  var = catch_at >= 0 ? prog->stmts[catch_at].exc_var : NULL;
  if (var != NULL && EngFindVar(eng, var) == NULL)
    if (EngDefineVar(eng, var) == NULL)
      return false;

  ok = EngExecRange(eng, i + 1, catch_at >= 0 ? catch_at : end_at);
  if (ok && eng->status != RUN_ERROR)
    return true;
  /* break / continue / return are control flow, not exceptions */
  if (eng->status == RUN_BREAK || eng->status == RUN_CONTINUE ||
      eng->status == RUN_RETURN)
    return true;
  if (eng->exc_hard)
    return false; /* a par_start thread body failed: not catchable */
  if (catch_at < 0 || var == NULL)
    return false; /* no handler: keep unwinding */

  {
    Htuple exc = (Htuple)HCTUPLE_INITIALIZER;
    EngVar* v;

    if (eng->exc_user)
      F_copy_tuple(&eng->exc_value, &exc);
    else
    {
      /* [code, sub, text, detail, line, operator, 1, procedure] */
      EngElem parts[8];
      int     k;

      memset(parts, 0, sizeof(parts));
      for (k = 0; k < 8; k++)
        parts[k].kind = 1;
      parts[0].l    = (Hlong)eng->exc_code;
      parts[1].l    = (Hlong)eng->exc_sub;
      parts[2].kind = 3;
      parts[2].s    = EngErrorText(eng->exc_code) != NULL
                        ? EngErrorText(eng->exc_code)
                        : (eng->message[0] != '\0' ? eng->message : "");
      parts[3].kind = 3;
      parts[3].s    = eng->exc_detail;
      parts[4].l    = (Hlong)eng->exc_line;
      parts[5].kind = 3;
      parts[5].s    = eng->exc_op;
      parts[6].l    = 1;
      parts[7].kind = 3;
      parts[7].s    = eng->exc_proc;
      EngBuildFromElems(eng, parts, 8, &exc);
    }
    v = EngFindVar(eng, var);
    if (v == NULL)
    {
      F_destroy_tuple(&exc);
      return false;
    }
    EngSetVarTuple(eng, v, &exc);
    F_destroy_tuple(&exc);

    eng->err        = H_MSG_OK;
    eng->message[0] = '\0';
    eng->status     = RUN_NORMAL;
    eng->exc_valid  = false;
    eng->exc_user   = false;
  }
  return EngExecRange(eng, catch_at + 1, end_at);
}

static bool EngExecRange(EngEngine* eng, int from, int to)
{
  EngProgram* prog = eng->prog;
  int         i    = from;

  while (i < to)
  {
    int next = i + 1;
    bool ok  = true;

    if (eng->stop_requested)
      return false;
    while (eng->pause_requested && !eng->stop_requested)
      Sleep(1);
    eng->cur_stmt = &prog->stmts[i];
    switch (prog->stmts[i].kind)
    {
      case ST_IF:
        ok = EngExecIf(eng, i, to, &next);
        break;
      case ST_FOR:
        ok = EngExecFor(eng, i, to, &next);
        break;
      case ST_WHILE:
        ok = EngExecWhile(eng, i, to, &next);
        break;
      case ST_REPEAT:
        ok = EngExecRepeat(eng, i, to, &next);
        break;
      case ST_TRY:
        ok = EngExecTry(eng, i, to, &next);
        break;
      case ST_SWITCH:
        ok = EngExecSwitch(eng, i, to, &next);
        break;
      case ST_CASE:
      case ST_DEFAULT:
      case ST_ENDSWITCH:
      case ST_ENDIF:
      case ST_ENDFOR:
      case ST_ENDWHILE:
      case ST_ELSE:
      case ST_ELSEIF:
      case ST_UNTIL:
      case ST_CATCH:
      case ST_ENDTRY:
        next = i + 1; /* only reachable through a malformed program */
        break;
      default:
        /* a statement the shipped engine cannot compile simply is not there,
           unless -P asked for it to be an error */
        if (!EngStmtResolvable(eng, &prog->stmts[i]))
        {
          if (eng->pedantic)
          {
            char pmsg[192];

            snprintf(pmsg, sizeof(pmsg),
                     "there is an unresolved procedure call: %d: %s",
                     prog->stmts[i].line,
                     prog->stmts[i].name != NULL ? prog->stmts[i].name : "?");
            EngFail(eng, H_MSG_FAIL, pmsg);
            return false;
          }
          next = i + 1;
          break;
        }
        ok = EngExecOne(eng, &prog->stmts[i]);
        if (ok && (eng->status == RUN_BREAK || eng->status == RUN_CONTINUE ||
                   eng->status == RUN_RETURN))
          return true;
        break;
    }
    if (!ok)
      return false;
    /* break / continue / return inside a nested block must unwind every
       enclosing range of this procedure */
    if (eng->status == RUN_BREAK || eng->status == RUN_CONTINUE ||
        eng->status == RUN_RETURN)
      return true;
    i = next;
  }
  return true;
}
/* -------------------------------------------------------------- public */

EngEngine* EngCreate(EngProgram* prog, char* err, int err_size)
{
  EngEngine* eng;

  if (prog == NULL)
  {
    EngSetErr(err, err_size, "no program");
    return NULL;
  }
  eng = (EngEngine*)calloc(1, sizeof(EngEngine));
  if (eng == NULL)
  {
    EngSetErr(err, err_size, "out of memory");
    return NULL;
  }
  eng->prog   = prog;
  eng->status = RUN_NORMAL;
  eng->err    = H_MSG_OK;
  return eng;
}

void EngDestroy(EngEngine* eng)
{
  EngVar* v;

  if (eng == NULL)
    return;
  {
    int pc;

    for (pc = 0; pc < eng->pending_obj_clear_n; pc++)
      (void)clear_obj(eng->pending_obj_clear[pc]);
    eng->pending_obj_clear_n = 0;
  }
  v = eng->vars;
  while (v != NULL)
  {
    EngVar* next = v->next;

    if (v->is_object && v->obj != (Hobject)0)
      (void)clear_obj(v->obj);
    F_destroy_tuple(&v->tup);
    free(v->name);
    free(v);
    v = next;
  }
  F_destroy_tuple(&eng->exc_value);
  {
    int i;

    for (i = 0; i < eng->ext_count; i++)
      EngFreeProgram(eng->ext[i]);
  }
  free(eng);
}

bool EngHasProcedure(EngProgram const* prog, char const* proc_name)
{
  int i;

  if (prog == NULL || proc_name == NULL)
    return false;
  for (i = 0; i < prog->proc_count; i++)
    if (prog->procs[i].name != NULL &&
        strcmp(prog->procs[i].name, proc_name) == 0)
      return true;
  return false;
}

Herror EngRun(EngEngine* eng, char const* proc_name)
{
  EngProgram* owner = NULL;
  int         index = -1;

  if (eng == NULL || eng->prog == NULL)
    return H_MSG_FAIL;
  index = EngFindProc(eng, proc_name, &owner);
  if (index < 0 && EngLoadProcedure(eng, proc_name) != NULL)
    index = EngFindProc(eng, proc_name, &owner);
  if (index < 0)
  {
    EngFail(eng, H_MSG_FAIL, "procedure not found");
    return eng->err;
  }

  snprintf(eng->proc_name, sizeof(eng->proc_name), "%s",
           owner->procs[index].name != NULL ? owner->procs[index].name : "");
  eng->status = RUN_NORMAL;
  eng->err    = H_MSG_OK;
  /* EngRun is what HDevProcedureCall::Execute calls, and it does not go through
     EngCallProcedure, so the vector formals have to be bound here. An input
     vector comes from SetInput*ParamVector (the named vector table); an output
     vector gets a writable tree of its declared depth, because the procedure
     writes into it and the caller reads it back afterwards. */
  {
    EngProc* pr = &owner->procs[index];
    int      k;

    for (k = 0; k < pr->param_count; k++)
    {
      EngParam const* p  = &pr->params[k];
      EngVar*         dv;
      EngVec*         named;

      if (p->dim <= 0 || p->name == NULL)
        continue;
      dv = EngDefineVar(eng, p->name);
      if (dv == NULL)
        continue;
      named = EngNamedVecGet(p->name);
      if (named != NULL)
      {
        dv->vec          = named;
        dv->vec_borrowed = 1;
      }
      else if (dv->vec == NULL)
      {
        int is_object = (p->kind == 'I' || p->kind == 'O') ? 1 : 0;

        dv->vec          = EngVecNew(p->dim, is_object);
        dv->vec_borrowed = 0;
      }
      dv->defined = dv->vec != NULL;
    }
  }
  InterlockedExchange(&eng->stop_requested, 0);
  InterlockedExchange(&eng->pause_requested, 0);
  EngPreDeclare(eng, owner->procs[index].stmt_begin, owner->procs[index].stmt_end);
  if (!EngExecRange(eng, owner->procs[index].stmt_begin,
                    owner->procs[index].stmt_end))
    return eng->err != H_MSG_OK ? eng->err : H_MSG_FAIL;
  if (eng->status == RUN_ERROR)
    return eng->err != H_MSG_OK ? eng->err : H_MSG_FAIL;
  eng->status = RUN_NORMAL;
  EngPrintProfile();
  return H_MSG_OK;
}

void EngRequestStop(EngEngine* eng)
{
  if (eng == NULL)
    return;
  InterlockedExchange(&eng->pause_requested, 0);
  InterlockedExchange(&eng->stop_requested, 1);
}

void EngSetPaused(EngEngine* eng, bool paused)
{
  if (eng == NULL)
    return;
  InterlockedExchange(&eng->pause_requested, paused ? 1 : 0);
}

bool EngStopRequested(EngEngine const* eng)
{
  return eng != NULL && eng->stop_requested != 0;
}

bool EngSetTuple(EngEngine* eng, char const* name, Htuple const* value)
{
  EngVar* v;

  if (eng == NULL || name == NULL || value == NULL)
    return false;
  v = EngDefineVar(eng, name);
  if (v == NULL)
    return false;
  EngSetVarTuple(eng, v, value);
  return true;
}

bool EngSetObject(EngEngine* eng, char const* name, Hobject object)
{
  EngVar* v;

  if (eng == NULL || name == NULL)
    return false;
  v = EngDefineVar(eng, name);
  if (v == NULL)
    return false;
  F_destroy_tuple(&v->tup);
  v->tup       = (Htuple)HCTUPLE_INITIALIZER;
  v->is_object = true;
  v->obj       = object;
  v->defined   = true;
  return true;
}

void EngClearVars(EngEngine* eng)
{
  EngVar* v;

  if (eng == NULL)
    return;
  v = eng->vars;
  while (v != NULL)
  {
    EngVar* next = v->next;

    F_destroy_tuple(&v->tup);
    free(v->name);
    free(v);
    v = next;
  }
  eng->vars     = NULL;
  eng->var_seq  = 0;
  eng->frame    = 0;
  eng->proc_name[0] = '\0';
  eng->cur_stmt = NULL;
  eng->status   = RUN_NORMAL;
  eng->err      = H_MSG_OK;
  eng->exc_valid = false;
  eng->exc_user  = false;
}

bool EngGetTuple(EngEngine* eng, char const* name, Htuple* value)
{
  EngVar* v;

  if (eng == NULL || name == NULL || value == NULL)
    return false;
  v = EngFindVar(eng, name);
  if (v == NULL || !v->defined || v->is_object)
    return false;
  *value = (Htuple)HCTUPLE_INITIALIZER;
  F_copy_tuple(&v->tup, value);
  return true;
}

bool EngGetObject(EngEngine* eng, char const* name, Hobject* object)
{
  EngVar* v;

  if (eng == NULL || name == NULL || object == NULL)
    return false;
  v = EngFindVar(eng, name);
  if (v == NULL || !v->defined || !v->is_object)
    return false;
  *object = v->obj;
  return true;
}

void EngPredeclareProgram(EngEngine* eng)
{
  int i;

  if (eng == NULL || eng->prog == NULL)
    return;
  for (i = 0; i < eng->prog->proc_count; i++)
    if (eng->prog->procs[i].name != NULL &&
        strcmp(eng->prog->procs[i].name, "main") == 0)
    {
      EngPreDeclare(eng, eng->prog->procs[i].stmt_begin,
                    eng->prog->procs[i].stmt_end);
      return;
    }
}

int EngVarState(EngEngine* eng, char const* name)
{
  EngVar* v;

  if (eng == NULL || name == NULL)
    return 0;
  v = EngFindVar(eng, name);
  if (v == NULL)
    return 0;
  return v->defined ? 2 : 1;
}

bool EngInNestedProcedure(EngEngine const* eng)
{
  return eng != NULL && eng->nested;
}

char const* EngLastProcedure(EngEngine const* eng)
{
  return eng != NULL ? eng->proc_name : "";
}

int EngLastLine(EngEngine const* eng)
{
  return (eng != NULL && eng->cur_stmt != NULL) ? eng->cur_stmt->line : -1;
}

/* The name the shipped engine prints after the line: the operator for a call,
   `assign` / `assign_at` for an assignment, the keyword for control flow. */
char const* EngLastOperator(EngEngine const* eng)
{
  if (eng == NULL || eng->cur_stmt == NULL)
    return "";
  /* A failure inside a par_start body is reported at the par_start line but
     names the operator the thread was running -- that is what the shipped
     engine prints ("line: 3, read_image: File not found"). */
  if (eng->exc_hard && eng->exc_valid && eng->exc_op[0] != 0)
    return eng->exc_op;
  return EngStmtOperatorName(eng->cur_stmt);
}

int EngCurrentLine(EngEngine const* eng)
{
  return eng != NULL ? eng->current_line : -1;
}

void EngSetTrace(EngEngine* eng, bool enable)
{
  if (eng != NULL)
    eng->trace = enable;
}



void EngSetPedantic(EngEngine* eng, bool enable)
{
  if (eng != NULL)
    eng->pedantic = enable;
}

char const* EngLastError(EngEngine const* eng)
{
  return eng != NULL ? eng->message : "";
}

char const* EngLastDetail(EngEngine const* eng)
{
  return eng != NULL ? eng->exc_detail : "";
}

Herror EngLastCode(EngEngine const* eng)
{
  return eng != NULL ? eng->exc_code : H_MSG_VOID;
}

Herror EngLastSubCode(EngEngine const* eng)
{
  return eng != NULL ? eng->exc_sub : H_MSG_VOID;
}

char const* EngLastShortError(EngEngine const* eng)
{
  return eng != NULL ? eng->short_msg : "";
}
int EngVarCount(EngEngine const* eng)
{
  return eng != NULL ? eng->var_seq : 0;
}

/* A variable can exist without ever receiving a value; the shipped hrun dumps
   those as an empty tuple while reading them is an error. */
bool EngVarIsDefined(EngEngine const* eng, int index)
{
  EngVar const* v;

  if (eng == NULL || index < 0)
    return false;
  for (v = eng->vars; v != NULL; v = v->next)
    if (v->seq == index)
      return v->defined;
  return false;
}

char const* EngVarName(EngEngine const* eng, int index)
{
  EngVar const* v;

  if (eng == NULL || index < 0)
    return NULL;
  for (v = eng->vars; v != NULL; v = v->next)
    if (v->seq == index)
      return v->name;
  return NULL;
}

bool EngVarIsObject(EngEngine const* eng, int index)
{
  EngVar const* v;

  if (eng == NULL || index < 0)
    return false;
  for (v = eng->vars; v != NULL; v = v->next)
    if (v->seq == index)
      return v->is_object;
  return false;
}



/* Borrow the tuple of a control variable.  The caller must not free it; the
 * pointer stays valid until the variable is reassigned or the engine is
 * destroyed. */
Htuple const* EngPeekTuple(EngEngine* eng, char const* name)
{
  EngVar* v;

  if (eng == NULL || name == NULL)
    return NULL;
  v = EngFindVar(eng, name);
  if (v == NULL || !v->defined || v->is_object)
    return NULL;
  return &v->tup;
}
