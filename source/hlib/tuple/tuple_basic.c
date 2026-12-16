/*****************************************************************************
 * tuple_basic.c -- length / type / abs / min / max / sum / mean
 *****************************************************************************
 *
 * Every rule below was corrected against baseline/tuple_ops.txt, the answers of
 * the shipped runtime (tools/dump_tuple_ops.py):
 *
 *   tuple_sum(("ab","c"))  -> "abc"     strings are concatenated
 *   tuple_min(("ab","c"))  -> "ab"      strings compare lexicographically
 *   tuple_sum(())          -> ()        an empty input gives an empty tuple
 *   tuple_sum((1,-2,3))    -> 2         all-long input keeps the long type even
 *                                       though the container is MIXED
 *
 * The container type alone is not enough: the baseline builds multi element
 * tuples as MIXED containers, so the element types have to be inspected.
 *
 *****************************************************************************/

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"

#include "tuple_op.h"
#include "opdispatch.h"

/* True when every element is a long (also for MIXED containers). */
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

static bool HtsAllString(HProcParam const* t)
{
  INT4_8 i;

  if (t->type == 4)
    return true;
  if (t->type != 8)
    return false;
  for (i = 0; i < t->num; i++)
    if (((Hcpar const*)t->elem.p)[i].type != 4)
      return false;
  return true;
}

/* tuple_length(InputTuple : : : Length) */
static Herror HtsTupleLength(Hproc_handle ph)
{
  INT4_8 n = 0;
  HCkP(HPGetCParNum(ph, 1, &n));
  HtsOutLongs(ph, 0, &n, 1);
  return H_MSG_OK;
}

void HtsOpTupleLength(Hproc_handle ph) { HProcFail(ph, HtsTupleLength(ph)); }

/* tuple_rand(: : Length : Rand)
 *
 * `rand (n)` in HDevelop. Every element is a double in [0,1). The shipped
 * runtime seeds from the process, so the values are not reproducible; only the
 * shape and the range are contractual, which is what `sort_index (rand (n))`
 * style code relies on. */
void HtsOpTupleRand(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      n;
  INT4_8      i;
  double      buf[256];
  double*     values = buf;
  Herror      err    = H_MSG_OK;

  if (in == NULL)
    return;
  n = (in->num > 0) ? (INT4_8)((Hcpar const*)in->elem.p)[0].par.l : 0;
  if (n <= 0)
  {
    HtsOutDoubles(proc_handle, 0, NULL, 0);
    return;
  }
  if (n > (INT4_8)(sizeof(buf) / sizeof(buf[0])))
  {
    values = (double*)malloc((size_t)n * sizeof(double));
    if (values == NULL)
      return;
  }
  for (i = 0; i < n; i++)
    values[i] = (double)rand() / ((double)RAND_MAX + 1.0);
  err = HtsOutDoubles(proc_handle, 0, values, n);
  if (values != buf)
    free(values);
  (void)err;
}

/* tuple_type(InputTuple : : : Types)
 *
 * The shipped runtime answers with the container type: 1 long, 2 double,
 * 4 string, 8 mixed and 31 (all bits) for an empty tuple. */
static Herror HtsTupleType(Hproc_handle ph)
{
  HProcParam* in = HtsInCtrl(ph, 0);
  INT4_8 n = 0;
  INT4_8 type;
  if (in == NULL)
    return H_MSG_FAIL;
  HCkP(HPGetCParNum(ph, 1, &n));
  type = n == 0 ? 31 : (INT4_8)in->type;
  HtsOutLongs(ph, 0, &type, 1);
  return H_MSG_OK;
}

void HtsOpTupleType(Hproc_handle ph) { HProcFail(ph, HtsTupleType(ph)); }

/* tuple_abs(Abs : : : Abs) */
void HtsOpTupleAbs(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      n;
  INT4_8      i;

  if (in == NULL)
    return;
  n = in->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }

  /* Unlike sum/min/max, abs widens *any* multi element tuple to double; only a
     single long element keeps the long type (baseline: tuple_abs((1,-2,3)) is
     d:1.0|2.0|3.0 while tuple_sum((1,-2,3)) stays i:2). */
  for (i = 0; i < n; i++)
  {
    /* abs is numeric only: `abs ('1.5')` reports #1201 (measured) */
    if (HtsElemIsString(in, i))
    {
      HProcFail(proc_handle, 1201);
      return;
    }
  }
  if (n == 1 && HtsAllLong(in))
  {
    INT4_8* out = (INT4_8*)malloc((size_t)n * sizeof(INT4_8));
    if (out == NULL)
      return;
    for (i = 0; i < n; i++)
    {
      INT4_8 v = HtsElemLong(in, i);
      out[i] = v < 0 ? -v : v;
    }
    HtsOutLongs(proc_handle, 0, out, n);
    free(out);
    return;
  }
  {
    double* out = (double*)malloc((size_t)n * sizeof(double));
    if (out == NULL)
      return;
    for (i = 0; i < n; i++)
    {
      double v = HtsElemDouble(in, i);
      out[i] = v < 0.0 ? -v : v;
    }
    HtsOutDoubles(proc_handle, 0, out, n);
    free(out);
  }
}

/* Shared body of tuple_min / tuple_max. Strings compare lexicographically and
   keep the string type. */
static void HtsMinMax(Hproc_handle proc_handle, bool want_max)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      n;
  INT4_8      i;

  if (in == NULL)
    return;
  n = in->num;
  if (n == 0)
  {
    /* The shipped runtime rejects an empty input with #1401 "wrong number of
       values of control parameter 1" (measured: max([]) and min([]) both fail
       while sum([]) answers an empty tuple). Answering an empty tuple instead
       silently skipped the guards scripts put around max()/min() -- EL.hdev
       builds a five element quality tuple from max(area) and a region without
       pixels then produced three elements, and the caller's Value[3] died with
       #1302 before the remaining defect classes were reported. */
    HProcFail(proc_handle, 1401);
    return;
  }

  if (HtsAllString(in))
  {
    char const* best = HtsElemString(in, 0);
    for (i = 1; i < n; i++)
    {
      char const* v = HtsElemString(in, i);
      if (v == NULL)
        continue;
      if (want_max ? (strcmp(v, best) > 0) : (strcmp(v, best) < 0))
        best = v;
    }
    HtsOutStrings(proc_handle, 0, &best, 1);
    return;
  }
  if (HtsAllLong(in))
  {
    INT4_8 best = HtsElemLong(in, 0);
    for (i = 1; i < n; i++)
    {
      INT4_8 v = HtsElemLong(in, i);
      if (want_max ? (v > best) : (v < best))
        best = v;
    }
    HtsOutLongs(proc_handle, 0, &best, 1);
    return;
  }
  {
    double best = HtsElemDouble(in, 0);
    for (i = 1; i < n; i++)
    {
      double v = HtsElemDouble(in, i);
      if (want_max ? (v > best) : (v < best))
        best = v;
    }
    HtsOutDoubles(proc_handle, 0, &best, 1);
  }
}

void HtsOpTupleMin(Hproc_handle proc_handle) { HtsMinMax(proc_handle, false); }
void HtsOpTupleMax(Hproc_handle proc_handle) { HtsMinMax(proc_handle, true); }

/* tuple_sum(Tuple : : : Sum) -- strings are concatenated, an empty input gives
   an empty output. */
void HtsOpTupleSum(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      n;
  INT4_8      i;

  if (in == NULL)
    return;
  n = in->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }

  if (HtsAllString(in))
  {
    size_t total = 0;
    char*  joined;
    size_t pos = 0;

    for (i = 0; i < n; i++)
    {
      char const* s = HtsElemString(in, i);
      if (s != NULL)
        total += strlen(s);
    }
    joined = (char*)malloc(total + 1);
    if (joined == NULL)
      return;
    for (i = 0; i < n; i++)
    {
      char const* s = HtsElemString(in, i);
      if (s != NULL)
      {
        size_t len = strlen(s);
        memcpy(joined + pos, s, len);
        pos += len;
      }
    }
    joined[pos] = '\0';
    {
      char const* cell = joined;
      HtsOutStrings(proc_handle, 0, &cell, 1);
    }
    /* the joined string is copied around, so it stays alive for the caller */
    return;
  }
  if (HtsAllLong(in))
  {
    INT4_8 sum = 0;
    for (i = 0; i < n; i++)
      sum += HtsElemLong(in, i);
    HtsOutLongs(proc_handle, 0, &sum, 1);
    return;
  }
  {
    double sum = 0.0;
    for (i = 0; i < n; i++)
      sum += HtsElemDouble(in, i);
    HtsOutDoubles(proc_handle, 0, &sum, 1);
  }
}

/* tuple_mean(Tuple : : : Mean) -- always a double. */
void HtsOpTupleMean(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      n;
  INT4_8      i;
  double      sum = 0.0;

  if (in == NULL)
    return;
  n = in->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  for (i = 0; i < n; i++)
    sum += HtsElemDouble(in, i);
  sum /= (double)n;
  HtsOutDoubles(proc_handle, 0, &sum, 1);
}