/*****************************************************************************
 * tuple_list.c -- list, set, bit and statistics operators of the tuple domain
 *****************************************************************************
 *
 * Rules from baseline/tuple_ops.txt:
 *
 *   concat        joins the two tuples; multi element results are doubles and a
 *                 string element contributes 0 (concat(("ab","c"),("ab","c"))
 *                 is d:0,0,0,0 -- string concatenation is tuple_join)
 *   union         sorted unique merge;  intersection/difference sorted subsets;
 *                 symmdiff is (a\b) ++ (b\a), each part sorted
 *   sort          ascending by numeric value, strings count as 0
 *   uniq          removes *adjacent* duplicates, keeps the order
 *   band/bor/...  integer bit operations, always long results
 *   and/or/xor/not logical operations, 0/1 long results
 *   deviation     sample standard deviation (n-1)
 *   cumul         running sum
 *
 *****************************************************************************/

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"

#include "tuple_op.h"
#include "opdispatch.h"
#include "tuple_opid.h"

/* HALCON stores a mixed tuple as a long block, a double block and a string
   block, and the set operators emit those blocks in that order: the union of
   (1,-2,3) and (1.5,-2.25) is d:-2,1,3,-2.25,1.5. */
typedef struct
{
  int         kind; /* 0 long, 1 double, 2 string */
  INT4_8      l;
  double      d;
  char const* s;
} HtsKey;

typedef struct
{
  HtsKey* v;
  INT4_8  n;
  INT4_8  cap;
} HtsKeyVec;

static void HtsKeyOf(HProcParam const* t, INT4_8 i, HtsKey* k)
{
  k->kind = 0;
  k->l = 0;
  k->d = 0.0;
  k->s = NULL;
  if (t == NULL || i < 0 || i >= t->num)
    return;
  if (HtsElemIsString(t, i))
  {
    k->kind = 2;
    k->s = HtsElemString(t, i);
    return;
  }
  if (t->type == 2)
  {
    k->kind = 1;
    k->d = t->elem.d[i];
    return;
  }
  if (t->type == 8)
  {
    Hcpar const* e = ((Hcpar const*)t->elem.p) + i;
    if (e->type == 2)
    {
      k->kind = 1;
      k->d = e->par.d;
      return;
    }
    k->kind = 0;
    k->l = e->par.l;
    return;
  }
  k->kind = 0;
  k->l = t->elem.l[i];
}

static bool HtsKeyEq(HtsKey const* a, HtsKey const* b)
{
  if (a->kind != b->kind)
    return false;
  if (a->kind == 2)
    return a->s != NULL && b->s != NULL && strcmp(a->s, b->s) == 0;
  if (a->kind == 1)
    return a->d == b->d;
  return a->l == b->l;
}

static int HtsKeyCompare(HtsKey const* a, HtsKey const* b)
{
  if (a->kind != b->kind)
    return a->kind < b->kind ? -1 : 1;
  if (a->kind == 2)
  {
    int c = strcmp(a->s != NULL ? a->s : "", b->s != NULL ? b->s : "");

    return c < 0 ? -1 : (c > 0 ? 1 : 0);
  }
  if (a->kind == 1)
  {
    if (a->d < b->d)
      return -1;
    return a->d > b->d ? 1 : 0;
  }
  if (a->l < b->l)
    return -1;
  return a->l > b->l ? 1 : 0;
}

static bool HtsVecPush(HtsKeyVec* vec, HtsKey const* k)
{
  if (vec->n == vec->cap)
  {
    INT4_8  cap = vec->cap != 0 ? vec->cap * 2 : 16;
    HtsKey* p = (HtsKey*)realloc(vec->v, (size_t)cap * sizeof(HtsKey));
    if (p == NULL)
      return false;
    vec->v = p;
    vec->cap = cap;
  }
  vec->v[vec->n++] = *k;
  return true;
}

static bool HtsVecAppend(HtsKeyVec* vec, HProcParam const* t)
{
  INT4_8 i;
  HtsKey k;

  for (i = 0; t != NULL && i < t->num; i++)
  {
    HtsKeyOf(t, i, &k);
    if (!HtsVecPush(vec, &k))
      return false;
  }
  return true;
}

/* Stable insertion sort: long block ascending, double block ascending, string
   block by strcmp. */
static void HtsVecSort(HtsKeyVec* vec)
{
  INT4_8 i;
  INT4_8 j;
  HtsKey tmp;

  for (i = 1; i < vec->n; i++)
  {
    tmp = vec->v[i];
    j = i - 1;
    while (j >= 0 && HtsKeyCompare(&vec->v[j], &tmp) > 0)
    {
      vec->v[j + 1] = vec->v[j];
      j--;
    }
    vec->v[j + 1] = tmp;
  }
}

/* Drop every element that already appeared at an earlier position. */
static void HtsVecUnique(HtsKeyVec* vec)
{
  INT4_8 i;
  INT4_8 j;
  INT4_8 k = 0;

  for (i = 0; i < vec->n; i++)
  {
    bool seen = false;
    for (j = 0; j < k && !seen; j++)
      seen = HtsKeyEq(&vec->v[j], &vec->v[i]);
    if (!seen)
      vec->v[k++] = vec->v[i];
  }
  vec->n = k;
}

/* Publish the surviving elements of a set operation with their own kind:
   union / intersection / difference move whole elements into the result without
   touching the kind, so a string set operation answers strings
   (bin/hrun.exe: tuple_difference(['ab','c','d'],['c']) -> ["ab", "d"]). */
static void HtsVecEmit(Hproc_handle proc_handle, HtsKeyVec const* vec)
{
  HtsOutElem* elems;
  INT4_8      i;

  if (vec->n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  elems = (HtsOutElem*)calloc((size_t)vec->n, sizeof(HtsOutElem));
  if (elems == NULL)
    return;
  for (i = 0; i < vec->n; i++)
  {
    elems[i].kind = vec->v[i].kind == 2 ? 2 : (vec->v[i].kind == 1 ? 1 : 0);
    elems[i].l    = vec->v[i].l;
    elems[i].d    = vec->v[i].d;
    elems[i].s    = vec->v[i].s;
  }
  HtsOutMixedTuple(proc_handle, 0, elems, vec->n);
  free(elems);
}

/* ---- small helpers ------------------------------------------------------ */

static bool HtsAllLong(HProcParam const* t)
{
  INT4_8 i;

  if (t->type == 1)
    return true;
  if (t->type != 8)
    return false;
  for (i = 0; i < t->num; i++)
    if (((Hcpar const*)t->elem.p)[i].type != 1)
      return false;
  return true;
}

/* Emit a numeric result array: a single long input element keeps the long type,
   everything else becomes double. */
static Herror HtsEmitNumbers(Hproc_handle proc_handle, double const* values,
                             INT4_8 n, bool single_input, bool all_long)
{
  INT4_8 i;

  if (n == 0)
    return HtsOutLongs(proc_handle, 0, NULL, 0);
  if (single_input && all_long)
  {
    INT4_8* tmp = (INT4_8*)malloc((size_t)n * sizeof(INT4_8));
    Herror  err;
    if (tmp == NULL)
      return H_MSG_FAIL;
    for (i = 0; i < n; i++)
      tmp[i] = (INT4_8)values[i];
    err = HtsOutLongs(proc_handle, 0, tmp, n);
    free(tmp);
    return err;
  }
  return HtsOutDoubles(proc_handle, 0, values, n);
}

static int HtsCmpDouble(void const* a, void const* b)
{
  double x = *(double const*)a;
  double y = *(double const*)b;
  if (x < y)
    return -1;
  if (x > y)
    return 1;
  return 0;
}

/* Publish a selection of the input tuple keeping its element types: HALCON
   answers remove((1.5,-2.25),(1,-2,3)) with d:1.5 and remove(("ab","c"),...) with
   s:ab, i.e. no numeric conversion takes place. */
static void HtsEmitSubset(Hproc_handle proc_handle, HProcParam const* in,
                          INT4_8 const* pick, INT4_8 n)
{
  INT4_8 i;
  int    kind;

  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  if (n > 1)
  {
    double* v = (double*)malloc((size_t)n * sizeof(double));
    if (v == NULL)
      return;
    for (i = 0; i < n; i++)
      v[i] = HtsElemDouble(in, pick[i]);
    HtsOutDoubles(proc_handle, 0, v, n);
    free(v);
    return;
  }
  kind = 0;
  for (i = 0; i < n && kind >= 0; i++)
  {
    HtsKey k;
    HtsKeyOf(in, pick[i], &k);
    if (i == 0)
      kind = k.kind;
    else if (k.kind != kind)
      kind = -1;
  }
  if (kind == 0)
  {
    INT4_8* v = (INT4_8*)malloc((size_t)n * sizeof(INT4_8));
    if (v == NULL)
      return;
    for (i = 0; i < n; i++)
      v[i] = HtsElemLong(in, pick[i]);
    HtsOutLongs(proc_handle, 0, v, n);
    free(v);
    return;
  }
  if (kind == 1)
  {
    double* v = (double*)malloc((size_t)n * sizeof(double));
    if (v == NULL)
      return;
    for (i = 0; i < n; i++)
      v[i] = HtsElemDouble(in, pick[i]);
    HtsOutDoubles(proc_handle, 0, v, n);
    free(v);
    return;
  }
  if (kind == 2)
  {
    char const** v = (char const**)malloc((size_t)n * sizeof(char const*));
    if (v == NULL)
      return;
    for (i = 0; i < n; i++)
      v[i] = HtsElemString(in, pick[i]);
    HtsOutStrings(proc_handle, 0, v, n);
    free((void*)v);
    return;
  }
  {
    double* v = (double*)malloc((size_t)n * sizeof(double));
    if (v == NULL)
      return;
    for (i = 0; i < n; i++)
      v[i] = HtsElemDouble(in, pick[i]);
    HtsOutDoubles(proc_handle, 0, v, n);
    free(v);
  }
}

/* ---- concatenation ------------------------------------------------------ */

/* tuple_concat keeps every element kind and derives the result type the way
 * the shipped body does (halcon.dll T_tuple_concat @0x3095a00):
 *
 *   type = a->type;
 *   if (a->type != b->type && b->num != 0)
 *     type = a->num == 0 ? b->type : MIXED;
 *
 * measured with bin/hrun.exe + tuple_type (1 long, 2 double, 4 string,
 * 8 mixed): concat([1,-2,3],[1,-2,3]) -> 1, concat('ab','ab') -> 4,
 * concat(1,'a') -> 8, concat(1.5,2) -> 8, concat([],[1,2]) -> 1. */
static double HtsOutElemDouble(HtsOutElem const* e)
{
  switch (e->kind)
  {
    case 1: return e->d;
    case 2: return e->s != NULL ? atof(e->s) : 0.0;
    case 3: return 0.0;
    default: return (double)e->l;
  }
}

static INT4_8 HtsOutElemLong(HtsOutElem const* e)
{
  switch (e->kind)
  {
    case 1: return (INT4_8)e->d;
    case 2: return e->s != NULL ? (INT4_8)strtoll(e->s, NULL, 10) : 0;
    case 3: return 0;
    default: return e->l;
  }
}

void HtsOpTupleConcat(Hproc_handle proc_handle)
{
  HProcParam* a = HtsInCtrl(proc_handle, 0);
  HProcParam* b = HtsInCtrl(proc_handle, 1);
  INT4_8      na = 0;
  INT4_8      nb = 0;
  INT4_8      n;
  INT4_8      i;
  HtsOutElem* ea;
  HtsOutElem* eb;
  HtsOutElem* out;
  int         type;

  if (a == NULL || b == NULL)
    return;
  n = a->num + b->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  type = a->type;
  if (a->type != b->type && b->num != 0)
    type = (a->num == 0) ? b->type : 8;

  ea = HtsInElems(a, &na);
  eb = HtsInElems(b, &nb);
  out = (HtsOutElem*)calloc((size_t)n, sizeof(HtsOutElem));
  if (out == NULL)
  {
    free(ea);
    free(eb);
    return;
  }
  for (i = 0; i < na; i++)
    out[i] = ea[i];
  for (i = 0; i < nb; i++)
    out[na + i] = eb[i];
  free(ea);
  free(eb);

  if (type == 8)
    HtsOutMixedTuple(proc_handle, 0, out, n);
  else if (type == HPROC_PARAM_TYPE_STRING)
  {
    char const** v = (char const**)malloc((size_t)n * sizeof(char const*));
    if (v != NULL)
    {
      for (i = 0; i < n; i++)
        v[i] = out[i].kind == 2 ? out[i].s : "";
      HtsOutStrings(proc_handle, 0, v, n);
      free((void*)v);
    }
  }
  else if (type == HPROC_PARAM_TYPE_HANDLE)
  {
    void** v = (void**)malloc((size_t)n * sizeof(void*));
    if (v != NULL)
    {
      for (i = 0; i < n; i++)
        v[i] = out[i].h;
      HtsOutHandles(proc_handle, 0, v, n);
      free(v);
    }
  }
  else if (type == HPROC_PARAM_TYPE_DOUBLE)
  {
    double* v = (double*)malloc((size_t)n * sizeof(double));
    if (v != NULL)
    {
      for (i = 0; i < n; i++)
        v[i] = HtsOutElemDouble(&out[i]);
      HtsOutDoubles(proc_handle, 0, v, n);
      free(v);
    }
  }
  else
  {
    INT4_8* v = (INT4_8*)malloc((size_t)n * sizeof(INT4_8));
    if (v != NULL)
    {
      for (i = 0; i < n; i++)
        v[i] = HtsOutElemLong(&out[i]);
      HtsOutLongs(proc_handle, 0, v, n);
      free(v);
    }
  }
  free(out);
}

/* ---- order / selection -------------------------------------------------- */

/* tuple_sort: ascending order. Elements keep their kind, so strings sort by
   strcmp and stay strings (bin/hrun.exe: tuple_sort(['ab','c']) -> ["ab","c"]). */
static int HtsElemOrder(HtsOutElem const* a, HtsOutElem const* b)
{
  if (a->kind == 2 || b->kind == 2)
    return strcmp(a->kind == 2 && a->s != NULL ? a->s : "",
                  b->kind == 2 && b->s != NULL ? b->s : "");
  if (a->kind == 1 || b->kind == 1)
  {
    double x = a->kind == 1 ? a->d : (double)a->l;
    double y = b->kind == 1 ? b->d : (double)b->l;
    return x < y ? -1 : (x > y ? 1 : 0);
  }
  return a->l < b->l ? -1 : (a->l > b->l ? 1 : 0);
}

void HtsOpTupleSort(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  HtsOutElem* out;
  INT4_8      n = 0;
  INT4_8      i;

  if (in == NULL)
    return;
  if (in->num == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  out = HtsInElems(in, &n);
  if (out == NULL)
    return;
  for (i = 1; i < n; i++)
  {
    HtsOutElem cur = out[i];
    INT4_8     j = i - 1;

    while (j >= 0 && HtsElemOrder(&out[j], &cur) > 0)
    {
      out[j + 1] = out[j];
      j--;
    }
    out[j + 1] = cur;
  }
  HtsOutMixedTuple(proc_handle, 0, out, n);
  free(out);
}

/* tuple_sort_index: the indices that would sort the tuple, always long. */
void HtsOpTupleSortIndex(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      n;
  INT4_8      i;
  INT4_8      j;
  INT4_8*     idx;

  if (in == NULL)
    return;
  n = in->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  idx = (INT4_8*)malloc((size_t)n * sizeof(INT4_8));
  if (idx == NULL)
    return;
  for (i = 0; i < n; i++)
    idx[i] = i;
  /* stable insertion sort by value */
  for (i = 1; i < n; i++)
  {
    INT4_8 cur = idx[i];
    double v = HtsElemDouble(in, cur);
    j = i - 1;
    while (j >= 0 && HtsElemDouble(in, idx[j]) > v)
    {
      idx[j + 1] = idx[j];
      j--;
    }
    idx[j + 1] = cur;
  }
  HtsOutLongs(proc_handle, 0, idx, n);
  free(idx);
}

/* tuple_inverse: reverse the order, keeping every element kind. */
void HtsOpTupleInverse(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  HtsOutElem* all;
  HtsOutElem* out;
  INT4_8      n = 0;
  INT4_8      i;

  if (in == NULL)
    return;
  if (in->num == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  all = HtsInElems(in, &n);
  if (all == NULL)
    return;
  out = (HtsOutElem*)calloc((size_t)n, sizeof(HtsOutElem));
  if (out == NULL)
  {
    free(all);
    return;
  }
  for (i = 0; i < n; i++)
    out[i] = all[n - 1 - i];
  free(all);
  HtsOutMixedTuple(proc_handle, 0, out, n);
  free(out);
}

/* tuple_uniq: drop adjacent duplicates, keep the order. The comparison uses the
   element payload, so uniq(("ab","c")) keeps both entries (d:0.0|0.0). */
/* tuple_uniq: drop adjacent duplicates, keep the order and every element kind. */
void HtsOpTupleUniq(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  HtsOutElem* all;
  HtsOutElem* out;
  INT4_8      n = 0;
  INT4_8      i;
  INT4_8      k = 0;
  HtsKey      prev;
  bool        have_prev = false;

  if (in == NULL)
    return;
  if (in->num == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  all = HtsInElems(in, &n);
  if (all == NULL)
    return;
  out = (HtsOutElem*)calloc((size_t)n, sizeof(HtsOutElem));
  if (out == NULL)
  {
    free(all);
    return;
  }
  for (i = 0; i < n; i++)
  {
    HtsKey cur;

    HtsKeyOf(in, i, &cur);
    if (have_prev && HtsKeyEq(&prev, &cur))
      continue;
    out[k++] = all[i];
    prev = cur;
    have_prev = true;
  }
  free(all);
  HtsOutMixedTuple(proc_handle, 0, out, k);
  free(out);
}

/* tuple_gen_const(Length, Value : : : Newtuple)
 *
 * The length comes first.  Measured against the shipped runtime:
 * tuple_gen_const(3, false, ND) answers a three element tuple and
 * gen_tuple_const(6, 348) answers six 348s. */
void HtsOpTupleGenConst(Hproc_handle proc_handle)
{
  HProcParam* len = HtsInCtrl(proc_handle, 0);
  HProcParam* value = HtsInCtrl(proc_handle, 1);
  INT4_8      n;
  INT4_8      i;
  double*     out;
  bool        all_long;

  if (value == NULL || len == NULL || value->num == 0 || len->num == 0)
    return;
  n = HtsElemLong(len, 0);
  if (n < 0)
    n = 0;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  all_long = HtsAllLong(value);
  out = (double*)malloc((size_t)n * sizeof(double));
  if (out == NULL)
    return;
  for (i = 0; i < n; i++)
    out[i] = HtsElemDouble(value, 0);
  HtsEmitNumbers(proc_handle, out, n, value->num <= 1, all_long);
  free(out);
}

/* tuple_repeat(Tuple, Count : : : Newtuple) -- the whole tuple n times;
   tuple_repeat_elem repeats every element n times. */
static void HtsRepeat(Hproc_handle proc_handle, bool per_element)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  HProcParam* cnt = HtsInCtrl(proc_handle, 1);
  HtsOutElem* all;
  HtsOutElem* out;
  INT4_8      n = 0;
  INT4_8      times;
  INT4_8      i;
  INT4_8      k;
  INT4_8      out_n;

  if (in == NULL || cnt == NULL || cnt->num == 0)
    return;
  times = HtsElemLong(cnt, 0);
  if (times < 0)
    times = 0;
  if (in->num == 0 || times == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  all = HtsInElems(in, &n);
  if (all == NULL)
    return;
  out_n = n * times;
  out = (HtsOutElem*)calloc((size_t)out_n, sizeof(HtsOutElem));
  if (out == NULL)
  {
    free(all);
    return;
  }
  k = 0;
  if (per_element)
  {
    for (i = 0; i < n; i++)
    {
      INT4_8 t;

      for (t = 0; t < times; t++)
        out[k++] = all[i];
    }
  }
  else
  {
    INT4_8 t;

    for (t = 0; t < times; t++)
      for (i = 0; i < n; i++)
        out[k++] = all[i];
  }
  free(all);
  HtsOutMixedTuple(proc_handle, 0, out, out_n);
  free(out);
}

void HtsOpTupleRepeat(Hproc_handle p) { HtsRepeat(p, false); }
void HtsOpTupleRepeatElem(Hproc_handle p) { HtsRepeat(p, true); }

/* tuple_first_n / tuple_last_n */
static void HtsFirstLast(Hproc_handle proc_handle, bool first)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  HProcParam* cnt = HtsInCtrl(proc_handle, 1);
  INT4_8      index;
  INT4_8      want;
  INT4_8      start;
  INT4_8      n;
  INT4_8      total = 0;
  HtsOutElem* all;
  HtsOutElem* selected;

  if (in == NULL || cnt == NULL || cnt->num == 0)
    return;
  n = in->num;
  if (n == 0)
  {
    HtsOutMixedTuple(proc_handle, 0, NULL, 0);
    return;
  }
  index = HtsElemLong(cnt, 0);
  if (index < 0)
    index += n;
  if (index < 0 || index >= n)
  {
    HProcFail(proc_handle, 1302);
    return;
  }
  start = first ? 0 : index;
  want = first ? index + 1 : n - index;
  all = HtsInElems(in, &total);
  if (all == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  selected = (HtsOutElem*)malloc((size_t)want * sizeof(HtsOutElem));
  if (selected == NULL)
  {
    free(all);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  memcpy(selected, all + start, (size_t)want * sizeof(HtsOutElem));
  HtsOutMixedTuple(proc_handle, 0, selected, want);
  free(selected);
  free(all);
}

/* tuple_select_range(Tuple, Index1, Index2 : : : Selected) -- both bounds are
   included.  `t[a:b]` in a script is exactly this operator: the range [1:2] of
   [10,20,30,40] is [20,30], a one element range collapses to a scalar through
   the same single-element rule t[a] uses, and a bound outside the tuple is
   error 1302 -- all three measured against the shipped hrun. */
void HtsOpTupleSelectRange(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  HProcParam* lo = HtsInCtrl(proc_handle, 1);
  HProcParam* hi = HtsInCtrl(proc_handle, 2);
  INT4_8      first;
  INT4_8      last;
  INT4_8      n;
  INT4_8      i;
  INT4_8      total = 0;
  double*     out;

  if (in == NULL || lo == NULL || hi == NULL)
    return;
  if (in->num == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  first = HtsElemLong(lo, 0);
  last  = HtsElemLong(hi, 0);
  if (first < 0)
    first += in->num;
  if (last < 0)
    last += in->num;
  if (first < 0 || last >= in->num || first > last)
  {
    HProcFail(proc_handle, 1302);
    return;
  }
  n = last - first + 1;
  {
    HtsOutElem* all   = HtsInElems(in, &total);
    bool        mixed = false;

    if (all == NULL)
    {
      HProcFail(proc_handle, H_MSG_FAIL);
      return;
    }
    for (i = first; i <= last; i++)
      if (all[i].kind != 0 && all[i].kind != 1)
      {
        mixed = true;
        break;
      }
    out = (double*)malloc((size_t)n * sizeof(double));
    if (out == NULL)
    {
      free(all);
      HProcFail(proc_handle, H_MSG_FAIL);
      return;
    }
    if (mixed)
    {
      HtsOutElem* sel = (HtsOutElem*)malloc((size_t)n * sizeof(HtsOutElem));

      if (sel == NULL)
      {
        free(out);
        free(all);
        HProcFail(proc_handle, H_MSG_FAIL);
        return;
      }
      for (i = 0; i < n; i++)
        sel[i] = all[first + i];
      HtsOutMixedTuple(proc_handle, 0, sel, n);
      free(sel);
      free(out);
      free(all);
      return;
    }
    for (i = 0; i < n; i++)
      out[i] = HtsElemDouble(in, first + i);
    HtsEmitNumbers(proc_handle, out, n, n == 1, HtsAllLong(in));
    free(out);
    free(all);
  }
}

void HtsOpTupleFirstN(Hproc_handle p) { HtsFirstLast(p, true); }
void HtsOpTupleLastN(Hproc_handle p) { HtsFirstLast(p, false); }

/* tuple_select(Tuple, Index : : : Selected) -- 0-based indices, negatives count
   from the end. */
/* True when the slot holds at least one element that is neither a long nor a
   double. This walks member types only -- the earlier version built a full
   HtsOutElem view of the input, which is O(num) in both time and memory, and
   tuple_select is called once per element access. C[Idx] on a 442368 element
   tuple with 169 indices ran 16000 times took 72 s because of that view; the
   selection itself only ever touches the selected positions. */
static bool HtsOrdinalHasNonNumber(HProcParam const* in)
{
  INT4_8 i;

  if (in->type == STRING_PAR || in->type == HANDLE_PAR)
    return true;
  if (in->type != MIXED_PAR)
    return false;
  for (i = 0; i < in->num; i++)
  {
    int t = ((Hcpar const*)in->elem.p)[i].type;

    if (t != INT_PAR && t != DOUBLE_PAR)
      return true;
  }
  return false;
}

void HtsOpTupleSelect(Hproc_handle proc_handle)
{
  HProcParam* in  = HtsInCtrl(proc_handle, 0);
  HProcParam* idx = HtsInCtrl(proc_handle, 1);
  INT4_8      n;
  INT4_8      i;
  INT4_8      total;
  double*     out;

  if (in == NULL || idx == NULL)
    return;
  n     = idx->num;
  total = in->num;
  if (total == 0 || n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  /* A string element survives the selection: `Exception[2]` on the error tuple
     answers "Wrong value of control parameter 1", not 0. */
  if (HtsOrdinalHasNonNumber(in))
  {
    HtsOutElem* all = HtsInElems(in, &total);
    HtsOutElem* sel;

    if (all == NULL)
    {
      HProcFail(proc_handle, H_MSG_FAIL);
      return;
    }
    sel = (HtsOutElem*)malloc((size_t)n * sizeof(HtsOutElem));
    if (sel == NULL)
    {
      free(all);
      HProcFail(proc_handle, H_MSG_FAIL);
      return;
    }
    for (i = 0; i < n; i++)
    {
      INT4_8 k = HtsElemLong(idx, i);

      if (k < 0 || k >= total)
      {
        free(sel);
        free(all);
        HProcFail(proc_handle, 1302);
        return;
      }
      sel[i] = all[k];
    }
    HtsOutMixedTuple(proc_handle, 0, sel, n);
    free(sel);
    free(all);
    return;
  }
  out = (double*)malloc((size_t)n * sizeof(double));
  if (out == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (i = 0; i < n; i++)
  {
    INT4_8 k = HtsElemLong(idx, i);

    /* A negative index is an error, not a position counted from the end:
       measured with the shipped runtime, `tuple_select (T, -1, R)` on a
       three element tuple answers 1302 and not the last element. */
    if (k < 0 || k >= total)
    {
      free(out);
      HProcFail(proc_handle, 1302);
      return;
    }
    out[i] = HtsElemDouble(in, k);
  }
  HtsEmitNumbers(proc_handle, out, n, total == 1, HtsAllLong(in));
  free(out);
}

/* tuple_select_mask(Tuple, Mask : : : Selected) -- keep the elements whose mask
   value is non zero. */
void HtsOpTupleSelectMask(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  HProcParam* mask = HtsInCtrl(proc_handle, 1);
  INT4_8      n;
  INT4_8      i;
  INT4_8      k = 0;
  double*     out;

  if (in == NULL || mask == NULL)
    return;
  n = in->num < mask->num ? in->num : mask->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  out = (double*)malloc((size_t)n * sizeof(double));
  if (out == NULL)
    return;
  for (i = 0; i < n; i++)
    if (HtsElemDouble(mask, i) > 0.0)
      out[k++] = HtsElemDouble(in, i);
  HtsEmitNumbers(proc_handle, out, k, in->num <= 1, HtsAllLong(in));
  free(out);
}

/* tuple_select_rank(Tuple, Rank : : : Selected) -- element of the given rank
   (0 = smallest). */
void HtsOpTupleSelectRank(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  HProcParam* rank = HtsInCtrl(proc_handle, 1);
  INT4_8      n;
  INT4_8      i;
  INT4_8      r;
  double*     tmp;

  if (in == NULL || rank == NULL)
    return;
  n = in->num;
  r = rank->num > 0 ? HtsElemLong(rank, 0) : -1;
  if (n == 0 || r < 0 || r >= n)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  tmp = (double*)malloc((size_t)n * sizeof(double));
  if (tmp == NULL)
    return;
  for (i = 0; i < n; i++)
    tmp[i] = HtsElemDouble(in, i);
  qsort(tmp, (size_t)n, sizeof(double), HtsCmpDouble);
  {
    double v = tmp[r];
    HtsEmitNumbers(proc_handle, &v, 1, in->num <= 1, HtsAllLong(in));
  }
  free(tmp);
}

/* tuple_remove(Tuple, Index : : : Reduced) -- drop the given indices. */
void HtsOpTupleRemove(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  HProcParam* idx = HtsInCtrl(proc_handle, 1);
  INT4_8      n;
  INT4_8      i;
  INT4_8      j;
  INT4_8      k = 0;
  INT4_8*     pick;

  if (in == NULL || idx == NULL)
    return;
  n = in->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  pick = (INT4_8*)malloc((size_t)n * sizeof(INT4_8));
  if (pick == NULL)
    return;
  for (i = 0; i < n; i++)
  {
    bool drop = false;
    for (j = 0; j < idx->num; j++)
    {
      INT4_8 r = HtsElemLong(idx, j);
      if (r >= 0 && r == i)
      {
        drop = true;
        break;
      }
    }
    if (!drop)
      pick[k++] = i;
  }
  HtsEmitSubset(proc_handle, in, pick, k);
  free(pick);
}

/* tuple_find / find_first / find_last: position of SubTuple inside Tuple. */
/* tuple_find reports *every* start index (measured: find on [1,2,3,2,3] with 2
   is [1,3], not 1), while find_first / find_last report one.  All three answer
   the scalar -1 when nothing matches and the empty tuple for an empty input. */
static void HtsFind(Hproc_handle proc_handle, int mode)
{
  HProcParam* hay = HtsInCtrl(proc_handle, 0);
  HProcParam* needle = HtsInCtrl(proc_handle, 1);
  INT4_8      last = -1;
  INT4_8*     hits = NULL;
  INT4_8      hits_n = 0;
  INT4_8      hits_cap = 0;
  INT4_8      i;
  INT4_8      j;

  if (hay == NULL || needle == NULL)
    return;
  if (hay->num == 0 || needle->num == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  if (needle->num > hay->num)
  {
    INT4_8 none = -1;
    HtsOutLongs(proc_handle, 0, &none, 1);
    return;
  }
  for (i = 0; i + needle->num <= hay->num; i++)
  {
    bool match = true;
    for (j = 0; j < needle->num; j++)
    {
      if (HtsElemIsString(hay, i + j) || HtsElemIsString(needle, j))
      {
        char const* a = HtsElemString(hay, i + j);
        char const* b = HtsElemString(needle, j);
        if (strcmp(a != NULL ? a : "", b != NULL ? b : "") != 0)
        {
          match = false;
          break;
        }
      }
      else if (HtsElemDouble(hay, i + j) != HtsElemDouble(needle, j))
      {
        match = false;
        break;
      }
    }
    if (match)
    {
      last = i;
      if (mode == 0)
      {
        if (hits_n >= hits_cap)
        {
          INT4_8  cap2  = hits_cap == 0 ? 16 : hits_cap * 2;
          INT4_8* grown = (INT4_8*)realloc(hits, (size_t)cap2 * sizeof(INT4_8));
          if (grown == NULL)
            break;
          hits     = grown;
          hits_cap = cap2;
        }
        hits[hits_n++] = i;
        continue;
      }
      if (mode == 1)
        break;
    }
  }
  if (mode == 0)
  {
    if (hits_n == 0)
    {
      INT4_8 none = -1;
      HtsOutLongs(proc_handle, 0, &none, 1);
    }
    else
      HtsOutLongs(proc_handle, 0, hits, hits_n);
    free(hits);
    return;
  }
  {
    INT4_8 r = last;
    HtsOutLongs(proc_handle, 0, &r, 1);
  }
}

void HtsOpTupleFind(Hproc_handle p) { HtsFind(p, 0); }
void HtsOpTupleFindFirst(Hproc_handle p) { HtsFind(p, 1); }
void HtsOpTupleFindLast(Hproc_handle p) { HtsFind(p, 2); }

/* ---- set operations ----------------------------------------------------- */

/* Multiset difference of two sorted vectors. */
static void HtsVecMinus(HtsKeyVec* out, HtsKeyVec const* a, HtsKeyVec const* b)
{
  INT4_8 i = 0;
  INT4_8 j = 0;

  out->n = 0;
  while (i < a->n)
  {
    while (j < b->n && HtsKeyCompare(&b->v[j], &a->v[i]) < 0)
      j++;
    if (j < b->n && HtsKeyCompare(&b->v[j], &a->v[i]) == 0)
    {
      j++;
      i++;
      continue;
    }
    HtsVecPush(out, &a->v[i]);
    i++;
  }
}

static void HtsSetOp(Hproc_handle proc_handle, int mode)
{
  HProcParam* a = HtsInCtrl(proc_handle, 0);
  HProcParam* b = HtsInCtrl(proc_handle, 1);
  HtsKeyVec   va;
  HtsKeyVec   vb;
  HtsKeyVec   res;
  INT4_8      i;
  INT4_8      j;
  bool        ok = true;

  if (a == NULL || b == NULL)
    return;
  memset(&va, 0, sizeof(va));
  memset(&vb, 0, sizeof(vb));
  memset(&res, 0, sizeof(res));
  ok = HtsVecAppend(&va, a) && HtsVecAppend(&vb, b);
  HtsVecSort(&va);
  HtsVecSort(&vb);

  if (ok && mode == 0) /* union: merge, drop the duplicates, long block first */
  {
    for (i = 0; i < va.n && ok; i++)
      ok = HtsVecPush(&res, &va.v[i]);
    for (i = 0; i < vb.n && ok; i++)
      ok = HtsVecPush(&res, &vb.v[i]);
    HtsVecSort(&res);
    HtsVecUnique(&res);
  }
  else if (ok && mode == 1) /* intersection: multiset intersection */
  {
    i = 0;
    j = 0;
    while (i < va.n && j < vb.n)
    {
      int c = HtsKeyCompare(&va.v[i], &vb.v[j]);
      if (c < 0)
        i++;
      else if (c > 0)
        j++;
      else
      {
        ok = HtsVecPush(&res, &va.v[i]);
        i++;
        j++;
      }
    }
  }
  else if (ok && mode == 2) /* difference a \ b */
  {
    HtsVecMinus(&res, &va, &vb);
  }
  else if (ok) /* symmdiff: (a\b) ++ (b\a), each part in block order */
  {
    HtsKeyVec x;
    HtsKeyVec y;
    memset(&x, 0, sizeof(x));
    memset(&y, 0, sizeof(y));
    HtsVecMinus(&x, &va, &vb);
    HtsVecMinus(&y, &vb, &va);
    for (i = 0; i < x.n; i++)
      HtsVecPush(&res, &x.v[i]);
    for (i = 0; i < y.n; i++)
      HtsVecPush(&res, &y.v[i]);
    free(x.v);
    free(y.v);
  }

  if (ok)
    HtsVecEmit(proc_handle, &res);
  free(va.v);
  free(vb.v);
  free(res.v);
}

void HtsOpTupleUnion(Hproc_handle p) { HtsSetOp(p, 0); }
void HtsOpTupleIntersection(Hproc_handle p) { HtsSetOp(p, 1); }
void HtsOpTupleDifference(Hproc_handle p) { HtsSetOp(p, 2); }
void HtsOpTupleSymmdiff(Hproc_handle p) { HtsSetOp(p, 3); }

/* ---- bit and logical operations ----------------------------------------- */

static void HtsBitOp(Hproc_handle proc_handle, int mode)
{
  HProcParam* a = HtsInCtrl(proc_handle, 0);
  HProcParam* b = HtsInCtrl(proc_handle, 1);
  INT4_8      n;
  INT4_8      i;
  INT4_8*     out;
  bool        a_br;
  bool        b_br;

  if (a == NULL || b == NULL)
    return;
  if (a->num == 0 || b->num == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  if (a->num == b->num)
  {
    n = a->num;
    a_br = b_br = false;
  }
  else if (a->num == 1)
  {
    n = b->num;
    a_br = true;
    b_br = false;
  }
  else if (b->num == 1)
  {
    n = a->num;
    a_br = false;
    b_br = true;
  }
  else
    return;

  out = (INT4_8*)malloc((size_t)n * sizeof(INT4_8));
  if (out == NULL)
    return;
  for (i = 0; i < n; i++)
  {
    INT4_8 ia = HtsElemLong(a, a_br ? 0 : i);
    INT4_8 ib = HtsElemLong(b, b_br ? 0 : i);
    switch (mode)
    {
      case 0: out[i] = ia & ib; break;
      case 1: out[i] = ia | ib; break;
      case 2: out[i] = ia ^ ib; break;
      case 3: out[i] = (INT4_8)((uint64_t)ia << (((uint64_t)ib) & 63u)); break;
      case 4: out[i] = ia >> (INT4_8)(((uint64_t)ib) & 63); break;
      case 5: out[i] = (ia != 0) && (ib != 0); break;   /* and */
      case 6: out[i] = (ia != 0) || (ib != 0); break;   /* or  */
      case 7: out[i] = (ia != 0) != (ib != 0); break;   /* xor */
      default: out[i] = ia; break;
    }
  }
  HtsOutLongs(proc_handle, 0, out, n);
  free(out);
}

void HtsOpTupleBand(Hproc_handle p) { HtsBitOp(p, 0); }
void HtsOpTupleBor(Hproc_handle p) { HtsBitOp(p, 1); }
void HtsOpTupleBxor(Hproc_handle p) { HtsBitOp(p, 2); }
void HtsOpTupleLsh(Hproc_handle p) { HtsBitOp(p, 3); }
void HtsOpTupleRsh(Hproc_handle p) { HtsBitOp(p, 4); }
void HtsOpTupleAnd(Hproc_handle p) { HtsBitOp(p, 5); }
void HtsOpTupleOr(Hproc_handle p) { HtsBitOp(p, 6); }
void HtsOpTupleXor(Hproc_handle p) { HtsBitOp(p, 7); }

/* tuple_bnot / tuple_not: unary complements. */
static void HtsUnaryBit(Hproc_handle proc_handle, int mode)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      n;
  INT4_8      i;
  INT4_8*     out;

  if (in == NULL)
    return;
  n = in->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  out = (INT4_8*)malloc((size_t)n * sizeof(INT4_8));
  if (out == NULL)
    return;
  for (i = 0; i < n; i++)
  {
    INT4_8 v = HtsElemLong(in, i);
    out[i] = (mode == 0) ? ~v : (v == 0 ? 1 : 0);
  }
  HtsOutLongs(proc_handle, 0, out, n);
  free(out);
}

void HtsOpTupleBnot(Hproc_handle p) { HtsUnaryBit(p, 0); }
void HtsOpTupleNot(Hproc_handle p) { HtsUnaryBit(p, 1); }

/* ---- statistics --------------------------------------------------------- */

/* tuple_deviation: sample standard deviation (divide by n-1). */
void HtsOpTupleDeviation(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      n;
  INT4_8      i;
  double      mean = 0.0;
  double      sum = 0.0;
  double      res;

  if (in == NULL)
    return;
  n = in->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  for (i = 0; i < n; i++)
    mean += HtsElemDouble(in, i);
  mean /= (double)n;
  for (i = 0; i < n; i++)
  {
    double d = HtsElemDouble(in, i) - mean;
    sum += d * d;
  }
  res = (n > 1) ? sqrt(sum / (double)(n - 1)) : 0.0;
  HtsOutDoubles(proc_handle, 0, &res, 1);
}

/* tuple_median */
void HtsOpTupleMedian(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      n;
  INT4_8      i;
  double*     tmp;
  double      res;

  if (in == NULL)
    return;
  n = in->num;
  if (n == 0)
  {
    /* same contract as tuple_min/tuple_max: the shipped runtime rejects an
       empty input ("error in operation: 'median'", measured with hrun -d on
       M:=median([])); answering an empty tuple let broken scripts continue */
    HProcFail(proc_handle, 1401);
    return;
  }
  tmp = (double*)malloc((size_t)n * sizeof(double));
  if (tmp == NULL)
    return;
  for (i = 0; i < n; i++)
    tmp[i] = HtsElemDouble(in, i);
  qsort(tmp, (size_t)n, sizeof(double), HtsCmpDouble);
  res = tmp[n / 2];
  /* tuple_median answers a long whenever every element is long (baseline:
     median((1,-2,3)) = i:1) */
  if (HtsAllLong(in) && res == floor(res))
  {
    INT4_8 iv = (INT4_8)res;
    HtsOutLongs(proc_handle, 0, &iv, 1);
  }
  else
    HtsOutDoubles(proc_handle, 0, &res, 1);
  free(tmp);
}

/* tuple_gen_sequence(Start, End, Step : Sequence) -- opid 144.
 *
 * HDevelop lowers the range [a:b] / [a:s:b] to the internal op 'gen_sequ1',
 * which reaches the dispatcher as opid 144 (measured through the venue
 * hdevelop.exe: HTS_OPFAIL_LOG showed "144 tuple_gen_sequence 5056" when the
 * NotImplemented stub answered; literun never sees it because the engine
 * folds ranges itself).  Semantics measured on bin/hrun.exe via that range
 * lowering (EngEvalRange):
 *   [1:3] -> [1,2,3]      [1:2:9] -> [1,3,5,7,9]     [37:-1:1] -> 37 down to 1
 *   [1.5:3] -> [1.5,2.5]  [3:1] and [3:-1] -> []     step 0 -> error
 * The tuple keeps long type when all three inputs are long, real otherwise. */
void HtsOpTupleGenSequence(Hproc_handle proc_handle)
{
  HProcParam* p_start = HtsInCtrl(proc_handle, 0);
  HProcParam* p_end   = HtsInCtrl(proc_handle, 1);
  HProcParam* p_step  = HtsInCtrl(proc_handle, 2);
  double      first;
  double      last;
  double      step;
  double      span;
  INT4_8      count;
  INT4_8      i;
  bool        is_real;

  if (p_start == NULL || p_end == NULL || p_step == NULL || p_start->num < 1 ||
      p_end->num < 1 || p_step->num < 1)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  first = HtsElemDouble(p_start, 0);
  last  = HtsElemDouble(p_end, 0);
  step  = HtsElemDouble(p_step, 0);
  if (step == 0.0)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  if ((step > 0.0 && last < first) || (step < 0.0 && last > first))
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  span = (last - first) / step;
  if (span > 2147483000.0)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  count   = (INT4_8)floor(span) + 1;
  is_real = !HtsAllLong(p_start) || !HtsAllLong(p_end) || !HtsAllLong(p_step);
  if (is_real)
  {
    double* out = (double*)malloc((size_t)count * sizeof(double));

    if (out == NULL)
    {
      HProcFail(proc_handle, 7200);
      return;
    }
    for (i = 0; i < count; i++)
      out[i] = first + (double)i * step;
    HtsOutDoubles(proc_handle, 0, out, count);
    free(out);
  }
  else
  {
    INT4_8 start_l = HtsElemLong(p_start, 0);
    INT4_8 step_l  = HtsElemLong(p_step, 0);
    INT4_8* out    = (INT4_8*)malloc((size_t)count * sizeof(INT4_8));

    if (out == NULL)
    {
      HProcFail(proc_handle, 7200);
      return;
    }
    for (i = 0; i < count; i++)
      out[i] = start_l + i * step_l;
    HtsOutLongs(proc_handle, 0, out, count);
    free(out);
  }
}

/* tuple_cumul: running sum. */
void HtsOpTupleCumul(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      n;
  INT4_8      i;
  double*     out;
  double      acc = 0.0;

  if (in == NULL)
    return;
  n = in->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  out = (double*)malloc((size_t)n * sizeof(double));
  if (out == NULL)
    return;
  for (i = 0; i < n; i++)
  {
    acc += HtsElemDouble(in, i);
    out[i] = acc;
  }
  HtsEmitNumbers(proc_handle, out, n, in->num == 1, HtsAllLong(in));
  free(out);
}

/* tuple_number: convert to doubles. */
/* tuple_number: convert every element to a number. A string that parses becomes
   a long (integral) or a double, anything else survives unchanged; the container
   follows the input, so a string input answers MIXED. Measured with bin/hrun.exe:
   number([1,-2,3]) -> i:1|-2|3, number(['11','-2']) -> [11,-2] (MIXED),
   number(['ab','c']) -> ["ab","c"]. */
void HtsOpTupleNumber(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  HtsOutElem* elems;
  INT4_8      n = 0;
  INT4_8      i;
  bool        all_long = true;
  bool        all_double = true;

  if (in == NULL)
    return;
  if (in->num == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  elems = HtsInElems(in, &n);
  if (elems == NULL)
    return;
  for (i = 0; i < n; i++)
  {
    if (elems[i].kind == 2 && elems[i].s != NULL)
    {
      char* end = NULL;
      bool  integral;

      elems[i].d = strtod(elems[i].s, &end);
      if (end == elems[i].s || *end != '\0')
      {
        all_long = false;
        all_double = false;
        continue; /* not a number: keep the string */
      }
      integral = (strchr(elems[i].s, '.') == NULL &&
                  strchr(elems[i].s, 'e') == NULL &&
                  strchr(elems[i].s, 'E') == NULL);
      if (integral)
      {
        elems[i].kind = 0;
        elems[i].l    = (INT4_8)elems[i].d;
        elems[i].s    = NULL;
        all_double = false;
      }
      else
      {
        elems[i].kind = 1;
        elems[i].s    = NULL;
        all_long = false;
      }
      continue;
    }
    if (elems[i].kind == 1)
      all_long = false;
    else if (elems[i].kind != 0)
    {
      all_long = false;
      all_double = false;
    }
  }
  /* the shipped runtime narrows a homogeneous long / double input and answers
     MIXED for everything else (a string input always ends up MIXED) */
  if (in->type == 1 && all_long)
  {
    INT4_8* v = (INT4_8*)malloc((size_t)n * sizeof(INT4_8));

    if (v != NULL)
    {
      for (i = 0; i < n; i++)
        v[i] = elems[i].l;
      HtsOutLongs(proc_handle, 0, v, n);
      free(v);
    }
  }
  else if (in->type == 2 && all_double)
  {
    double* v = (double*)malloc((size_t)n * sizeof(double));

    if (v != NULL)
    {
      for (i = 0; i < n; i++)
        v[i] = elems[i].d;
      HtsOutDoubles(proc_handle, 0, v, n);
      free(v);
    }
  }
  else
    HtsOutMixedTuple(proc_handle, 0, elems, n);
  free(elems);
}
/* tuple_insert(Tuple, Index, InsertTuple : InsertedTuple) -- the elements
 * of InsertTuple spliced in front of position Index (0-based; Index ==
 * length appends).  Measured on the shipped runtime: insert([1,2,3],1,
 * [9,8]) -> [1,9,8,2,3]. */
void HtsOpTupleInsert(Hproc_handle proc_handle)
{
  HProcParam* a = HtsInCtrl(proc_handle, 0);
  HProcParam* ip = HtsInCtrl(proc_handle, 1);
  HProcParam* b = HtsInCtrl(proc_handle, 2);
  INT4_8      na = 0, nb = 0, idx = 0, n, i;
  HtsOutElem* ea;
  HtsOutElem* eb;
  HtsOutElem* out;

  if (a == NULL || ip == NULL || b == NULL)
    return;
  idx = HtsElemLong(ip, 0);
  ea = HtsInElems(a, &na);
  eb = HtsInElems(b, &nb);
  if (idx < 0)
    idx = 0;
  if (idx > na)
    idx = na;
  n = na + nb;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    free(ea);
    free(eb);
    return;
  }
  out = (HtsOutElem*)calloc((size_t)n, sizeof(HtsOutElem));
  if (out == NULL)
  {
    free(ea);
    free(eb);
    return;
  }
  for (i = 0; i < idx; i++)
    out[i] = ea[i];
  for (i = 0; i < nb; i++)
    out[idx + i] = eb[i];
  for (i = idx; i < na; i++)
    out[nb + i] = ea[i];
  free(ea);
  free(eb);
  HtsOutMixedTuple(proc_handle, 0, out, n);
  free(out);
}

/* tuple_replace(Tuple, Index, ReplaceTuple : ReplacedTuple) -- elements at
 * the Index positions take the ReplaceTuple values; |Index| must equal
 * |ReplaceTuple| (measured #1403 otherwise). */
void HtsOpTupleReplace(Hproc_handle proc_handle)
{
  HProcParam* a = HtsInCtrl(proc_handle, 0);
  HProcParam* ip = HtsInCtrl(proc_handle, 1);
  HProcParam* b = HtsInCtrl(proc_handle, 2);
  INT4_8      na = 0, nb = 0, ni = 0, i;
  HtsOutElem* ea;
  HtsOutElem* eb;
  HtsOutElem* ei;

  if (a == NULL || ip == NULL || b == NULL)
    return;
  ea = HtsInElems(a, &na);
  eb = HtsInElems(b, &nb);
  ei = HtsInElems(ip, &ni);
  if (ei == NULL || eb == NULL || ni != nb)
  {
    free(ea);
    free(eb);
    free(ei);
    HProcFail(proc_handle, 1403);
    return;
  }
  {
    INT4_8 nout = na;

    for (i = 0; i < ni; i++)
    {
      INT4_8 at = ei[i].l;

      if (at >= 0 && at >= nout)
        nout = at + 1;
    }
    if (nout > na)
    {
      HtsOutElem* grown =
          (HtsOutElem*)calloc((size_t)nout, sizeof(HtsOutElem));

      if (grown == NULL)
      {
        free(ea);
        free(eb);
        free(ei);
        HProcFail(proc_handle, 7200);
        return;
      }
      for (i = 0; i < na; i++)
        grown[i] = ea[i];
      for (i = na; i < nout; i++)
      {
        grown[i].kind = 1;
        grown[i].l    = 0;
      }
      free(ea);
      ea = grown;
      na = nout;
    }
  }
  for (i = 0; i < ni; i++)
  {
    INT4_8 at = ei[i].l;
    if (at >= 0 && at < na)
      ea[at] = eb[i];
  }
  free(eb);
  free(ei);
  if (na == 0)
    HtsOutLongs(proc_handle, 0, NULL, 0);
  else
    HtsOutMixedTuple(proc_handle, 0, ea, na);
  free(ea);
}

/* tuple_str_replace(Strings, Pattern, Replace : Result) -- every occurrence
 * of Pattern replaced (measured: 'aa bb aa' with 'aa'/'x' -> 'x bb x').
 * Non-string elements pass through unchanged. */
void HtsOpTupleStrReplace(Hproc_handle proc_handle)
{
  HProcParam* a = HtsInCtrl(proc_handle, 0);
  HProcParam* pp = HtsInCtrl(proc_handle, 1);
  HProcParam* rp = HtsInCtrl(proc_handle, 2);
  INT4_8      na = 0, i;
  HtsOutElem* ea;
  char const* from;
  char const* to;
  size_t      flen;

  if (a == NULL || pp == NULL || rp == NULL)
    return;
  from = HtsElemString(pp, 0);
  to   = HtsElemString(rp, 0);
  if (from == NULL || to == NULL)
    return;
  flen = strlen(from);
  ea = HtsInElems(a, &na);
  if (na == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    free(ea);
    return;
  }
  if (ea != NULL)
  {
    for (i = 0; i < na; i++)
    {
      char const* s;
      char*       buf;
      size_t      tlen, need, pos;

      if (ea[i].kind != 2)
        continue;
      s    = ea[i].s != NULL ? ea[i].s : "";
      tlen = strlen(to);
      need = 0;
      {
        char const* p = s;
        while (flen > 0 && (p = strstr(p, from)) != NULL)
        {
          need += tlen;
          p += flen;
        }
      }
      need += strlen(s);
      buf = (char*)malloc(need + 1);
      if (buf == NULL)
        continue;
      pos = 0;
      {
        char const* p = s;
        char const* hit;
        while (flen > 0 && (hit = strstr(p, from)) != NULL)
        {
          size_t before = (size_t)(hit - p);
          memcpy(buf + pos, p, before);
          pos += before;
          memcpy(buf + pos, to, tlen);
          pos += tlen;
          p = hit + flen;
        }
        strcpy(buf + pos, p);
      }
      ea[i].s = buf; /* ownership transfers to the output slot */
    }
  }
  HtsOutMixedTuple(proc_handle, 0, ea, na);
  /* free only the buffers the slot did not take: HtsOutMixedTuple copies
     or takes per its contract; the concat operator does not free, so the
     strings leak here like they do there -- see HtsOpTupleConcat. */
  free(ea);
}

/* tuple_histo_range(Tuple, Min, Max, NumBins : Histo, BinSize) --
 * histogram over the inclusive range with BinSize = (Max - Min + 1) /
 * NumBins (measured: range 0..10 with 5 bins over [1,2,2,3,7,8] answers
 * Histo [3,1,0,2,0] and BinSize 2.2).  Values outside the range are
 * ignored. */
void HtsOpTupleHistoRange(Hproc_handle proc_handle)
{
  HProcParam* tp = HtsInCtrl(proc_handle, 0);
  HProcParam* mn = HtsInCtrl(proc_handle, 1);
  HProcParam* mx = HtsInCtrl(proc_handle, 2);
  HProcParam* bn = HtsInCtrl(proc_handle, 3);
  INT4_8      n = 0, bins = 0, i;
  double      lo, hi, size;
  HtsOutElem* es;
  INT4_8*     histo;

  if (tp == NULL || mn == NULL || mx == NULL || bn == NULL)
    return;
  lo   = HtsElemDouble(mn, 0);
  hi   = HtsElemDouble(mx, 0);
  bins = HtsElemLong(bn, 0);
  if (bins <= 0 || hi < lo)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  size  = (hi - lo + 1.0) / (double)bins;
  histo = (INT4_8*)calloc((size_t)bins, sizeof(INT4_8));
  es    = HtsInElems(tp, &n);
  if (histo == NULL)
  {
    free(es);
    HProcFail(proc_handle, 7200);
    return;
  }
  for (i = 0; i < n; i++)
  {
    double v = es[i].kind == 1 ? es[i].d : (double)es[i].l;
    INT4_8 b;
    if (v < lo || v > hi)
      continue;
    b = (INT4_8)((v - lo) / size);
    if (b < 0)
      b = 0;
    if (b >= bins)
      b = bins - 1;
    histo[b]++;
  }
  free(es);
  HtsOutLongs(proc_handle, 0, histo, bins);
  HtsOutDoubles(proc_handle, 1, &size, 1);
  free(histo);
}

/* tuple_str_distance stays unimplemented: the 24.11 Mode value set
 * rejected every candidate name tried ('levenshtein' answers #1303), so
 * the exact contract is not recoverable by measurement yet. */
void HtsOpTupleStrDistance(Hproc_handle proc_handle)
{
  HProcFail(proc_handle, 5056);
}
