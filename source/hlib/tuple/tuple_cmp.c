/*****************************************************************************
 * tuple_cmp.c -- comparison and type inspection of the tuple domain
 *****************************************************************************
 *
 * Rules taken from baseline/tuple_ops.txt:
 *
 *   tuple_equal(a,b)   1 when both tuples have the same length and every
 *                      element matches, else 0                     -> long
 *   tuple_greater(a,b) lexicographic; a prefix match makes the shorter tuple
 *                      smaller and the empty tuple is smallest      -> long
 *   *_elem(a,b)        element wise; mismatched lengths give an empty tuple
 *   tuple_is_int(())   is 1: an empty tuple counts as integer
 *
 *****************************************************************************/

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"

#include "tuple_op.h"
#include "opdispatch.h"
#include "tuple_opid.h"

/* ---- element predicates ------------------------------------------------- */

static bool HtsIsStr(HProcParam const* t, INT4_8 i)
{
  return HtsElemIsString(t, i);
}

static bool HtsIsReal(HProcParam const* t, INT4_8 i)
{
  if (t == NULL || i < 0 || i >= t->num)
    return false;
  if (t->type == 2)
    return true;
  if (t->type == 8)
    return ((Hcpar const*)t->elem.p)[i].type == 2;
  return false;
}

static bool HtsIsNum(HProcParam const* t, INT4_8 i)
{
  if (t == NULL || i < 0 || i >= t->num)
    return false;
  if (t->type == 1 || t->type == 2)
    return true;
  if (t->type == 8)
  {
    int ty = ((Hcpar const*)t->elem.p)[i].type;
    return ty == 1 || ty == 2;
  }
  return false;
}

/* ---- whole tuple comparison --------------------------------------------- */

/* Compare two tuples lexicographically, HALCON style. */
static int HtsCompare(HProcParam const* a, HProcParam const* b)
{
  INT4_8 n = a->num < b->num ? a->num : b->num;
  INT4_8 i;

  for (i = 0; i < n; i++)
  {
    if (HtsIsStr(a, i) || HtsIsStr(b, i))
    {
      char const* sa = HtsElemString(a, i);
      char const* sb = HtsElemString(b, i);
      int         c = strcmp(sa != NULL ? sa : "", sb != NULL ? sb : "");
      if (c != 0)
        return c < 0 ? -1 : 1;
    }
    else
    {
      double va = HtsElemDouble(a, i);
      double vb = HtsElemDouble(b, i);
      if (va < vb)
        return -1;
      if (va > vb)
        return 1;
    }
  }
  if (a->num < b->num)
    return -1;
  if (a->num > b->num)
    return 1;
  return 0;
}

static void HtsWholeCompare(Hproc_handle proc_handle, int mode)
{
  HProcParam* a = HtsInCtrl(proc_handle, 0);
  HProcParam* b = HtsInCtrl(proc_handle, 1);
  int         c;
  INT4_8      r;

  if (a == NULL || b == NULL)
    return;
  if (a->num == 0 && b->num == 0)
    c = 0;
  else
    c = HtsCompare(a, b);

  switch (mode)
  {
    case 1: r = (c == 0); break;              /* equal          */
    case 2: r = (c != 0); break;              /* not_equal      */
    case 3: r = (c > 0); break;               /* greater        */
    case 4: r = (c < 0); break;               /* less           */
    case 5: r = (c >= 0); break;              /* greater_equal  */
    default: r = (c <= 0); break;             /* less_equal     */
  }
  HtsOutLongs(proc_handle, 0, &r, 1);
}

void HtsOpTupleEqual(Hproc_handle p) { HtsWholeCompare(p, 1); }
void HtsOpTupleNotEqual(Hproc_handle p) { HtsWholeCompare(p, 2); }
void HtsOpTupleGreater(Hproc_handle p) { HtsWholeCompare(p, 3); }
void HtsOpTupleLess(Hproc_handle p) { HtsWholeCompare(p, 4); }
void HtsOpTupleGreaterEqual(Hproc_handle p) { HtsWholeCompare(p, 5); }
void HtsOpTupleLessEqual(Hproc_handle p) { HtsWholeCompare(p, 6); }

/* ---- element wise comparison -------------------------------------------- */

static void HtsElemCompare(Hproc_handle proc_handle, int mode)
{
  HProcParam* a = HtsInCtrl(proc_handle, 0);
  HProcParam* b = HtsInCtrl(proc_handle, 1);
  INT4_8      n;
  INT4_8      i;
  INT4_8*     out;

  if (a == NULL || b == NULL)
    return;
  if (a->num == 0 || b->num == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  /* a single element operand is broadcast, exactly like the arithmetic ops */
  if (a->num == b->num)
    n = a->num;
  else if (a->num == 1)
    n = b->num;
  else if (b->num == 1)
    n = a->num;
  else
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  out = (INT4_8*)malloc((size_t)n * sizeof(INT4_8));
  if (out == NULL)
    return;
  for (i = 0; i < n; i++)
  {
    INT4_8      ia = (a->num == 1) ? 0 : i;
    INT4_8      ib = (b->num == 1) ? 0 : i;
    int         c;
    if (HtsIsStr(a, ia) || HtsIsStr(b, ib))
    {
      char const* sa = HtsElemString(a, ia);
      char const* sb = HtsElemString(b, ib);
      int         d = strcmp(sa != NULL ? sa : "", sb != NULL ? sb : "");
      c = (d < 0) ? -1 : (d > 0 ? 1 : 0);
    }
    else
    {
      double va = HtsElemDouble(a, ia);
      double vb = HtsElemDouble(b, ib);
      c = (va < vb) ? -1 : (va > vb ? 1 : 0);
    }
    switch (mode)
    {
      case 1: out[i] = (c == 0); break;
      case 2: out[i] = (c != 0); break;
      case 3: out[i] = (c > 0); break;
      case 4: out[i] = (c < 0); break;
      case 5: out[i] = (c >= 0); break;
      default: out[i] = (c <= 0); break;
    }
  }
  HtsOutLongs(proc_handle, 0, out, n);
  free(out);
}

void HtsOpTupleEqualElem(Hproc_handle p) { HtsElemCompare(p, 1); }
void HtsOpTupleNotEqualElem(Hproc_handle p) { HtsElemCompare(p, 2); }
void HtsOpTupleGreaterElem(Hproc_handle p) { HtsElemCompare(p, 3); }
void HtsOpTupleLessElem(Hproc_handle p) { HtsElemCompare(p, 4); }
void HtsOpTupleGreaterEqualElem(Hproc_handle p) { HtsElemCompare(p, 5); }
void HtsOpTupleLessEqualElem(Hproc_handle p) { HtsElemCompare(p, 6); }

/* ---- type inspection ---------------------------------------------------- */

static void HtsIsTypeElem(Hproc_handle proc_handle, int what);

/* tuple_is_int / is_real / is_string / is_mixed inspect the *container* type,
   not the elements: tuple_is_string(("ab","c")) is 0 because a multi element
   tuple has the MIXED container type 8. An empty tuple answers 1 for all four
   (baseline). */
static void HtsIsType(Hproc_handle proc_handle, int what)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      r;

  if (in == NULL)
    return;
  if (in->num == 0)
    r = 1;
  else
    r = (in->type == what) ? 1 : 0;
  HtsOutLongs(proc_handle, 0, &r, 1);
}

void HtsOpTupleIsInt(Hproc_handle p) { HtsIsType(p, 1); }
void HtsOpTupleIsReal(Hproc_handle p) { HtsIsType(p, 2); }
void HtsOpTupleIsString(Hproc_handle p) { HtsIsType(p, 4); }
/* tuple_is_number is element wise (baseline: ("ab","c") -> 0|0). */
void HtsOpTupleIsNumber(Hproc_handle p) { HtsIsTypeElem(p, 4); }

/* tuple_is_mixed: container type 8, and 1 for an empty tuple (baseline). */
void HtsOpTupleIsMixed(Hproc_handle proc_handle) { HtsIsType(proc_handle, 8); }

/* Element wise predicates. */
static void HtsIsTypeElem(Hproc_handle proc_handle, int what)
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
    switch (what)
    {
      case 1: out[i] = !HtsIsStr(in, i) && !HtsIsReal(in, i) && HtsIsNum(in, i); break;
      case 2: out[i] = HtsIsReal(in, i); break;
      case 3: out[i] = HtsIsStr(in, i); break;
      default: out[i] = HtsIsNum(in, i); break;
    }
  }
  HtsOutLongs(proc_handle, 0, out, n);
  free(out);
}

void HtsOpTupleIsIntElem(Hproc_handle p) { HtsIsTypeElem(p, 1); }
void HtsOpTupleIsRealElem(Hproc_handle p) { HtsIsTypeElem(p, 2); }
void HtsOpTupleIsStringElem(Hproc_handle p) { HtsIsTypeElem(p, 3); }

/* tuple_type_elem: per element type code 1 / 2 / 4. */
static Herror HtsTupleTypeElem(Hproc_handle ph)
{
  INT4_8 n = 0;
  INT4_8 i;
  INT4_8* out = NULL;
  void const* raw = NULL;
  int container_type = 0;
  Herror err;

  HCkP(HPGetCParNum(ph, 1, &n));
  if (n == 0)
  {
    HtsOutLongs(ph, 0, NULL, 0);
    return H_MSG_OK;
  }
  HPGetPElem(ph, 1, &raw, &n, &container_type);
  err = HAlloc(ph, (size_t)n * sizeof(INT4_8), &out);
  if (err != H_MSG_OK)
    return err;
  for (i = 0; i < n; i++)
  {
    int type = container_type == HPROC_PARAM_TYPE_MIXED
                   ? ((Hcpar const*)raw)[i].type
                   : container_type;
    out[i] = type == STRING_PAR ? 4 : type == DOUBLE_PAR ? 2 : 1;
  }
  err = HtsOutLongs(ph, 0, out, n);
  HFree(ph, out);
  return err;
}

void HtsOpTupleTypeElem(Hproc_handle ph) { HProcFail(ph, HtsTupleTypeElem(ph)); }