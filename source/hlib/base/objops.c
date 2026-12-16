/*****************************************************************************
 * objops.c -- object handle operators: count_obj / gen_empty_obj / concat_obj
 *             / copy_obj / clear_obj
 *****************************************************************************
 *
 * Reference behaviour was taken from the shipped runtime, not from the manual:
 *
 *   CCountObj          @0x2e70b80   read the object parameter, count it, write
 *                                   output control parameter 0
 *   T_count_obj        @0x18003f800 halconc pre-initialises the output tuple
 *                                   slot (ctx+0x668, type UNDEF, num 0) before
 *                                   CCallHProc and finishes with
 *                                   HcStoreOCT(proc, 0, out, err)
 *   CConcatObj         @0x2e723c0   append every component of parameter 1 and
 *                                   then of parameter 2 to output parameter 1
 *   CCopyObj           @0x2e71b40   Index is 1-based; NumObj < 0 means "to the
 *                                   end", 0 is an error; the two tuples must
 *                                   have the same length
 *   CClear             @0x767a00
 *   CEmptyObject       @0x17e3c0    literally `mov eax,2; ret` -- gen_empty_obj
 *                                   is a no-op on the halcon side
 *
 * Black box results from the shipped halconc.dll (build/probe_obj.exe), which
 * pins the contract these operators have to satisfy:
 *
 *   gen_empty_obj(E)        -> 2, E a real handle, count_obj(E) == 0
 *   gen_rectangle1(R,...)   -> count_obj(R) == 1
 *   concat_obj(R,R,T)       -> 2, count_obj(T) == 2
 *   concat_obj(E,R,One)     -> 2, count_obj(One) == 1
 *   copy_obj(T,C,1,2)       -> 2, count_obj(C) == 2      (Index is 1-based)
 *   copy_obj(T,C,[1,2],2)   -> 1301                      (Index must be scalar?
 *                                                        see the note below)
 *   clear_obj(T)            -> 2, then count_obj(T) == 4051
 *                                                        "object has been
 *                                                        deleted already"
 *
 * The object handle is a DBObject for a single object and a DBObjectTuple once
 * the count differs from one; DBObjectCount/DBObjectRetain in db.c dispatch on
 * the magic word exactly like the shipped 0x76f500 helper.
 *
 *****************************************************************************/

#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "Halcon.h"
#include "hlib/DBNew.h"

#include "tuple_op.h"
#include "opdispatch.h"
#include "objparam.h"
#include "imgbase.h"

/* Control parameter errors the shipped object operators answer. Values read
   straight out of the decompiled bodies. */
#define HTS_ERR_TYPE_INDEX   1201 /* 0x4b1: Index is not a long              */
#define HTS_ERR_TYPE_NUMOBJ  1202 /* 0x4b2: NumObj is not a long             */
#define HTS_ERR_VALUE_INDEX  1301 /* 0x515: Index out of range               */
#define HTS_ERR_VALUE_NUMOBJ 1302 /* 0x516: NumObj is zero / Index is zero   */
#define HTS_ERR_COUNT_NUMOBJ 1402 /* 0x57a: Index and NumObj lengths differ  */

/* True when element i of the tuple slot is a long. */
static bool HtsElemIsLong(HProcParam const* p, INT4_8 i)
{
  Hcpar const* e;

  if (p == NULL || i < 0 || i >= p->num)
    return false;
  if (p->type == HPROC_PARAM_TYPE_LONG)
    return true;
  if (p->type == 8)
  {
    e = ((Hcpar const*)p->elem.p) + i;
    return e->type == HPROC_PARAM_TYPE_LONG;
  }
  return false;
}

static Hkey HtsInObject(Hproc_handle proc_handle, int par)
{
  HProcInstance* inst = (HProcInstance*)proc_handle;

  if (inst == NULL || inst->ctx == NULL)
    return NULL;
  return HProcInObjHandle(inst->ctx, par);
}

/* ---- count_obj(Objects, Number) ----------------------------------------- */

static Herror HtsCountObj(Hproc_handle ph)
{
  INT4_8 n = 0;
  HCkP(HPGetObjNum(ph, 1, &n));
  HtsOutLongs(ph, 0, &n, 1);
  return H_MSG_OK;
}

void HtsOpCountObj(Hproc_handle ph) { HProcFail(ph, HtsCountObj(ph)); }

/* ---- gen_empty_obj(EmptyObject) ----------------------------------------- */

/* The shipped body is a no-op, so the empty object has to come from the
   wrapper; halconc hands out whatever the output slot holds, and clearing the
   slot leaves the caller with a handle whose count is 0. HalconLite models
   that as an object tuple with no elements (DBStoreTuple with num == 0). */
void HtsOpGenEmptyObj(Hproc_handle proc_handle)
{
  Hkey   node = NULL;
  Herror err;

  err = DBStoreTuple(proc_handle, NULL, 0, &node);
  if (err != H_MSG_OK || node == NULL)
  {
    HProcFail(proc_handle, err != H_MSG_OK ? err : H_MSG_FAIL);
    return;
  }
  if (HProcSetOutObjHandle(proc_handle, 1, node) != H_MSG_OK)
    DBDelTuple(proc_handle, node);
}

/* ---- clear_obj(Objects) ------------------------------------------------- */

static Herror HtsClearObj(Hproc_handle ph)
{
  return DBObjectRelease(ph, HtsInObject(ph, 1));
}

void HtsOpClearObj(Hproc_handle ph) { HProcFail(ph, HtsClearObj(ph)); }

/* ---- concat_obj(Objects1, Objects2, ObjectsConcat) ---------------------- */

static Herror HtsConcatObj(Hproc_handle ph)
{
  Hkey* parts = NULL;
  INT4_8 na = 0;
  INT4_8 nb = 0;
  INT4_8 i;
  INT4_8 pos = 0;
  Hkey out = NULL;
  Herror err;

  HCkP(HPGetObjNum(ph, 1, &na));
  HCkP(HPGetObjNum(ph, 2, &nb));
  if (na + nb > 0)
  {
    parts = (Hkey*)calloc((size_t)(na + nb), sizeof(Hkey));
    if (parts == NULL)
      return H_MSG_FAIL;
  }
  for (i = 0; i < na; i++, pos++)
  {
    Hkey comp = NULL;
    err = HPGetObj(ph, 1, i + 1, &comp);
    if (err == H_MSG_OK)
      err = DBObjectRetain(ph, comp, &parts[pos]);
    if (err != H_MSG_OK)
      goto fail;
  }
  for (i = 0; i < nb; i++, pos++)
  {
    Hkey comp = NULL;
    err = HPGetObj(ph, 2, i + 1, &comp);
    if (err == H_MSG_OK)
      err = DBObjectRetain(ph, comp, &parts[pos]);
    if (err != H_MSG_OK)
      goto fail;
  }
  err = DBStoreTuple(ph, parts, pos, &out);
  if (err != H_MSG_OK)
    goto fail;
  free(parts);
  err = HProcSetOutObjHandle(ph, 1, out);
  if (err != H_MSG_OK)
  {
    DBObjectRelease(ph, out);
    return err;
  }
  return H_MSG_OK;

fail:
  if (parts != NULL)
  {
    INT4_8 k;
    for (k = 0; k < pos; k++)
      if (parts[k] != NULL)
        DBDelObject(ph, parts[k]);
    free(parts);
  }
  return err;
}

void HtsOpConcatObj(Hproc_handle ph) { HProcFail(ph, HtsConcatObj(ph)); }

/* ---- copy_obj(Objects, ObjectsSelected, Index, NumObj) ------------------ */

void HtsOpCopyObj(Hproc_handle proc_handle)
{
  Hkey           src = HtsInObject(proc_handle, 1);
  /* control parameters are numbered from 0 and counted on the input side
     only, so Index is 0 and NumObj is 1 (objects start at 1 on their own
     side -- see HANDOVER section 17) */
  HProcParam*    index_par = HtsInCtrl(proc_handle, 0);
  HProcParam*    num_par   = HtsInCtrl(proc_handle, 1);
  INT4_8         total = 0;
  INT4_8         nidx;
  INT4_8         k;
  Hkey*          parts = NULL;
  INT4_8         pos = 0;
  Hkey           out = NULL;
  Herror         err;

  err = DBObjectCount(proc_handle, src, &total);
  if (err != H_MSG_OK)
  {
    HProcFail(proc_handle, err);
    return;
  }

  nidx = (index_par != NULL) ? index_par->num : 0;
  if (nidx <= 0)
  {
    HProcFail(proc_handle, HTS_ERR_VALUE_INDEX);
    return;
  }
  /* every Index entry has to be a long, the shipped body tests type & 1 */
  for (k = 0; k < nidx; k++)
  {
    if (!HtsElemIsLong(index_par, k))
    {
      HProcFail(proc_handle, HTS_ERR_TYPE_INDEX);
      return;
    }
  }
  if (num_par == NULL || num_par->num != nidx)
  {
    HProcFail(proc_handle, HTS_ERR_COUNT_NUMOBJ);
    return;
  }
  for (k = 0; k < nidx; k++)
  {
    if (!HtsElemIsLong(num_par, k))
    {
      HProcFail(proc_handle, HTS_ERR_TYPE_NUMOBJ);
      return;
    }
  }

  parts = (Hkey*)calloc((size_t)nidx * (size_t)(total > 0 ? total : 1),
                        sizeof(Hkey));
  if (parts == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }

  for (k = 0; k < nidx; k++)
  {
    INT4_8 first = HtsElemLong(index_par, k);
    INT4_8 count = HtsElemLong(num_par, k);
    INT4_8 last;

    if (first == 0)
    {
      err = HTS_ERR_VALUE_NUMOBJ;
      goto fail;
    }
    if (first < 1 || first > total)
    {
      err = HTS_ERR_VALUE_INDEX;
      goto fail;
    }
    if (count < 0)
      last = total;
    else if (count == 0)
    {
      err = HTS_ERR_VALUE_NUMOBJ;
      goto fail;
    }
    else
    {
      last = first - 1 + count;
      if (last > total)
        last = total;
    }
    for (; first <= last; first++, pos++)
    {
      Hkey comp = NULL;
      err = DBObjectElement(proc_handle, src, first - 1, &comp);
      if (err == H_MSG_OK)
        err = DBObjectRetain(proc_handle, comp, &parts[pos]);
      if (err != H_MSG_OK)
        goto fail;
    }
  }

  err = DBStoreTuple(proc_handle, parts, pos, &out);
  if (err != H_MSG_OK)
    goto fail;
  free(parts);
  if (HProcSetOutObjHandle(proc_handle, 1, out) != H_MSG_OK)
  {
    DBObjectRelease(proc_handle, out);
    HProcFail(proc_handle, H_MSG_FAIL);
  }
  return;

fail:
  if (parts != NULL)
  {
    INT4_8 m;
    for (m = 0; m < pos; m++)
      if (parts[m] != NULL)
        DBDelObject(proc_handle, parts[m]);
    free(parts);
  }
  HProcFail(proc_handle, err);
}

/* ---- get_obj_class(Objects : : : Classes) ------------------------------- */

/* Measured with the shipped runtime (tools probe through hrun.exe): the
   operator answers one class name per component and leaves the output
   unassigned for an empty object, i.e.

     read_image                -> image
     threshold / connection    -> region (one per component)
     gen_region_line           -> region
     gen_contour_region_xld    -> xld_cont
     gen_polygons_xld          -> xld_poly
     gen_empty_obj             -> empty tuple
     concat_obj(Image,Region)  -> image, region

   An XLD rides in the region slot of the object node, so the component has to
   be probed with HProcInObjXld before the region/image split: DBFetchObject
   would report the XLD as a region. */
void HtsOpGetObjClass(Hproc_handle proc_handle)
{
  Hkey          obj = HtsInObject(proc_handle, 1);
  INT4_8        n   = 0;
  INT4_8        i;
  char const**  names;
  Herror        err;

  err = DBObjectCount(proc_handle, obj, &n);
  if (err != H_MSG_OK)
  {
    HProcFail(proc_handle, err);
    return;
  }
  if (n == 0)
  {
    (void)HtsOutStrings(proc_handle, 0, NULL, 0);
    return;
  }
  names = (char const**)calloc((size_t)n, sizeof *names);
  if (names == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (i = 0; i < n; i++)
  {
    Hkey    comp  = NULL;
    Hkey    iconic = NULL;
    Hkey*   images = NULL;
    int     nimages = 0;
    int     kind  = 0;
    Hkey*   uses  = NULL;
    int32_t nuses = 0;

    if (DBObjectElement(proc_handle, obj, i, &comp) != H_MSG_OK ||
        DBFetchObject(proc_handle, comp, &iconic, &images, &nimages) != H_MSG_OK)
    {
      free(names);
      HProcFail(proc_handle, H_MSG_FAIL);
      return;
    }
    if (HProcInObjXld(proc_handle, 1, i, &kind, &uses, &nuses) != NULL)
    {
      switch (kind)
      {
      case XLD_POLYGON_ID:  names[i] = "xld_poly";     break;
      case XLD_PARALLEL_ID: names[i] = "xld_parallel"; break;
      default:              names[i] = "xld_cont";     break;
      }
    }
    else
      names[i] = (nimages > 0) ? "image" : "region";
  }
  err = HtsOutStrings(proc_handle, 0, names, n);
  free(names);
  if (err != H_MSG_OK)
    HProcFail(proc_handle, err);
}

/* ---- obj_to_integer(Objects : : Index, Number : SurrogateTuple) ---------- */

/* The operator hands out one surrogate integer per selected object component.
   HDevelop uses it to label the objects it shows in the variable window, so it
   runs right after the object producing operator.  HalconLite has no surrogate
   table: the database key of the component is unique for the lifetime of the
   object and is what the shipped runtime effectively exposes as well. */
void HtsOpObjToInteger(Hproc_handle proc_handle)
{
  Hkey        src       = HtsInObject(proc_handle, 1);
  HProcParam* index_par = HtsInCtrl(proc_handle, 0);
  HProcParam* num_par   = HtsInCtrl(proc_handle, 1);
  INT4_8      total     = 0;
  INT4_8      nidx;
  INT4_8      k;
  INT4_8      pos = 0;
  INT4_8*     out = NULL;
  Herror      err;

  err = DBObjectCount(proc_handle, src, &total);
  if (err != H_MSG_OK)
  {
    HProcFail(proc_handle, err);
    return;
  }
  nidx = (index_par != NULL) ? index_par->num : 0;
  if (nidx <= 0 || num_par == NULL || num_par->num != nidx)
  {
    HProcFail(proc_handle, HTS_ERR_COUNT_NUMOBJ);
    return;
  }
  out = (INT4_8*)calloc((size_t)(nidx * (total > 0 ? total : 1)), sizeof *out);
  if (out == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (k = 0; k < nidx; k++)
  {
    INT4_8 first = HtsElemLong(index_par, k);
    INT4_8 count = HtsElemLong(num_par, k);
    INT4_8 last  = (count < 0) ? total : first - 1 + count;
    INT4_8 i;

    if (first < 1 || first > total)
    {
      free(out);
      HProcFail(proc_handle, HTS_ERR_VALUE_INDEX);
      return;
    }
    if (last > total)
      last = total;
    for (i = first; i <= last; i++)
    {
      Hkey comp = NULL;

      if (DBObjectElement(proc_handle, src, i - 1, &comp) != H_MSG_OK)
      {
        free(out);
        HProcFail(proc_handle, H_MSG_FAIL);
        return;
      }
      out[pos++] = (INT4_8)(uintptr_t)comp;
    }
  }
  err = HtsOutLongs(proc_handle, 0, out, pos);
  free(out);
  if (err != H_MSG_OK)
    HProcFail(proc_handle, err);
}

/* compare_obj(Objects1, Objects2 : : Epsilon : IsEqual) -- long 1 when
 * both tuples hold the same number of objects and every pair matches:
 * regions with a symmetric difference of at most Epsilon pixels, images
 * pixel-identical within Epsilon.  Measured on the shipped runtime:
 * equal rectangles answer 1, a one-column difference answers 0. */
static Herror HtsCompareObj(Hproc_handle ph)
{
  HProcInstance* p = (HProcInstance*)ph;
  Hkey a = HProcInObjHandle(p->ctx, 1);
  Hkey b = HProcInObjHandle(p->ctx, 2);
  HProcParam*    ep = HtsInCtrlSlotOf(p->ctx, 0);
  INT4_8 na = 0, nb = 0, i;
  double eps = ep != NULL && ep->num > 0 ? HtsElemDouble(ep, 0) : 0.0;
  INT4_8 equal = 1;

  if (a == NULL || b == NULL)
    return H_MSG_FAIL;
  if (DBObjectCount(ph, a, &na) != H_MSG_OK ||
      DBObjectCount(ph, b, &nb) != H_MSG_OK)
    return H_MSG_FAIL;
  if (na != nb)
    equal = 0;
  for (i = 0; equal && i < na; i++)
  {
    Hkey ka = NULL, kb = NULL;

    if (HPGetObj(ph, 1, i + 1, &ka) != H_MSG_OK ||
        HPGetObj(ph, 2, i + 1, &kb) != H_MSG_OK)
      return H_MSG_FAIL;
    {
      Hkey  ra_key = NULL, rb_key = NULL;
      Hkey* ia_keys = NULL;
      Hkey* ib_keys = NULL;
      int   nia = 0, nib = 0;

      if (DBFetchObject(ph, ka, &ra_key, &ia_keys, &nia) != H_MSG_OK ||
          DBFetchObject(ph, kb, &rb_key, &ib_keys, &nib) != H_MSG_OK)
        return H_MSG_FAIL;
      if (ra_key != NULL && rb_key != NULL)
      {
        /* measured: regions compare by exact run equality -- Epsilon does
           not relax a region pair (a one-column difference answers 0 even
           with Epsilon 2) */
        Hrlregion* ra = NULL;
        Hrlregion* rb = NULL;
        INT4_8     k;

        if (DBFetchRegion(ph, ra_key, &ra) != H_MSG_OK ||
            DBFetchRegion(ph, rb_key, &rb) != H_MSG_OK)
          return H_MSG_FAIL;
        if (ra->num != rb->num)
          equal = 0;
        else
          for (k = 0; k < (INT4_8)ra->num; k++)
            if (ra->rl[k].l != rb->rl[k].l || ra->rl[k].cb != rb->rl[k].cb ||
                ra->rl[k].ce != rb->rl[k].ce)
            {
              equal = 0;
              break;
            }
      }
      else if (nia > 0 && nib > 0)
      {
        Himage* ia = NULL;
        Himage* ib = NULL;
        INT4_8  px, k;

        if (DBFetchImage(ph, ia_keys[0], &ia) != H_MSG_OK ||
            DBFetchImage(ph, ib_keys[0], &ib) != H_MSG_OK)
          return H_MSG_FAIL;
        px = (INT4_8)ia->width * (INT4_8)ia->height;
        if (ia->width != ib->width || ia->height != ib->height ||
            ia->kind != ib->kind)
          equal = 0;
        else
        {
          unsigned char const* pa = ia->pixel.b;
          unsigned char const* pb = ib->pixel.b;

          for (k = 0; k < px; k++)
            if (fabs((double)pa[k] - (double)pb[k]) > eps)
            {
              equal = 0;
              break;
            }
        }
      }
      else if ((ra_key == NULL) != (rb_key == NULL))
        equal = 0;
    }
  }
  {
    INT4_8 v = equal;
    return HtsOutLongs(ph, 0, &v, 1) != H_MSG_OK ? H_MSG_FAIL : H_MSG_OK;
  }
}

void HtsOpCompareObj(Hproc_handle ph) { HProcFail(ph, HtsCompareObj(ph)); }

/* insert_obj(Objects, ObjectsInsert : ObjectsExtended : Index) --
 * 1-based, measured: index 0 fails with #1301, index length+1 appends,
 * index 1 puts the new objects in front. */
static Herror HtsInsertObj(Hproc_handle ph)
{
  HProcInstance* p = (HProcInstance*)ph;
  INT4_8 na = 0, nb = 0, idx = 0, n, i, pos = 0;
  HProcParam* ip = HtsInCtrlSlotOf(p->ctx, 0);
  Hkey* parts = NULL;
  Hkey  out = NULL;
  Herror err;

  if (ip == NULL || ip->num < 1)
    return 1301;
  idx = HtsElemLong(ip, 0);
  HPGetObjNum(ph, 1, &na);
  HPGetObjNum(ph, 2, &nb);
  if (idx < 1 || idx > na + 1)
    return 1301;
  n = na + nb;
  if (n > 0)
  {
    parts = (Hkey*)calloc((size_t)n, sizeof(Hkey));
    if (parts == NULL)
      return H_MSG_FAIL;
  }
  for (i = 0; i < idx - 1; i++, pos++)
  {
    Hkey comp = NULL;
    if (HPGetObj(ph, 1, i + 1, &comp) != H_MSG_OK ||
        DBObjectRetain(ph, comp, &parts[pos]) != H_MSG_OK)
      goto fail;
  }
  for (i = 0; i < nb; i++, pos++)
  {
    Hkey comp = NULL;
    if (HPGetObj(ph, 2, i + 1, &comp) != H_MSG_OK ||
        DBObjectRetain(ph, comp, &parts[pos]) != H_MSG_OK)
      goto fail;
  }
  for (i = idx - 1; i < na; i++, pos++)
  {
    Hkey comp = NULL;
    if (HPGetObj(ph, 1, i + 1, &comp) != H_MSG_OK ||
        DBObjectRetain(ph, comp, &parts[pos]) != H_MSG_OK)
      goto fail;
  }
  err = DBStoreTuple(ph, parts, pos, &out);
  if (err != H_MSG_OK)
    goto fail;
  free(parts);
  err = HProcSetOutObjHandle(ph, 1, out);
  if (err != H_MSG_OK)
  {
    DBObjectRelease(ph, out);
    return err;
  }
  return H_MSG_OK;

fail:
  free(parts);
  return H_MSG_FAIL;
}

void HtsOpInsertObj(Hproc_handle ph) { HProcFail(ph, HtsInsertObj(ph)); }

/* remove_obj(Objects : ObjectsReduced : Index) -- 1-based; measured:
 * out-of-range indices are silently ignored (remove_obj(Both, Rem, 0) and
 * index 5 on a 2-tuple answer the tuple unchanged), [1,2] empties it. */
static Herror HtsRemoveObj(Hproc_handle ph)
{
  HProcInstance* p = (HProcInstance*)ph;
  INT4_8 total = 0, nidx = 0, i, pos = 0;
  HProcParam* ip = HtsInCtrlSlotOf(p->ctx, 0);
  Hcpar*      indices = NULL;
  char*       drop = NULL;
  Hkey*       parts = NULL;
  Hkey        out = NULL;
  Herror      err;

  HPGetObjNum(ph, 1, &total);
  if (ip == NULL || ip->num < 1)
    return 1301;
  nidx = ip->num;
  err = HAlloc(ph, (size_t)nidx * sizeof(Hcpar), &indices);
  if (err != H_MSG_OK)
    return err;
  err = HPGetCPar(ph, 1, LONG_PAR, indices, nidx, nidx, NULL);
  if (err != H_MSG_OK)
  {
    HFree(ph, indices);
    return 1201;
  }
  drop = (char*)calloc((size_t)total + 1, 1);
  if (drop == NULL)
  {
    HFree(ph, indices);
    return H_MSG_FAIL;
  }
  for (i = 0; i < nidx; i++)
  {
    INT4_8 at = indices[i].par.l;
    if (at >= 1 && at <= total)
      drop[at] = 1;
  }
  HFree(ph, indices);
  parts = (Hkey*)calloc((size_t)total + 1, sizeof(Hkey));
  if (parts == NULL)
  {
    free(drop);
    return H_MSG_FAIL;
  }
  for (i = 1; i <= total; i++)
  {
    Hkey comp = NULL;
    if (drop[i])
      continue;
    if (HPGetObj(ph, 1, i, &comp) != H_MSG_OK ||
        DBObjectRetain(ph, comp, &parts[pos]) != H_MSG_OK)
    {
      free(drop);
      free(parts);
      return H_MSG_FAIL;
    }
    pos++;
  }
  free(drop);
  err = DBStoreTuple(ph, parts, pos, &out);
  free(parts);
  if (err != H_MSG_OK)
    return err;
  err = HProcSetOutObjHandle(ph, 1, out);
  if (err != H_MSG_OK)
  {
    DBObjectRelease(ph, out);
    return err;
  }
  return H_MSG_OK;
}

void HtsOpRemoveObj(Hproc_handle ph) { HProcFail(ph, HtsRemoveObj(ph)); }

/* replace_obj(Objects, ObjectsReplace : Replaced : Index) -- 1-based, the
 * objects at the Index positions (one per Replace element) take the new
 * values; measured index 1 replacing the second element of a 2-tuple. */
static Herror HtsReplaceObj(Hproc_handle ph)
{
  HProcInstance* p = (HProcInstance*)ph;
  INT4_8 na = 0, nb = 0, idx = 0, n, i;
  HProcParam* ip = HtsInCtrlSlotOf(p->ctx, 0);
  Hkey* parts = NULL;
  Hkey  out = NULL;
  Herror err;

  if (ip == NULL || ip->num < 1)
    return 1301;
  idx = HtsElemLong(ip, 0);
  HPGetObjNum(ph, 1, &na);
  HPGetObjNum(ph, 2, &nb);
  if (idx < 1 || idx > na)
    return 1301;
  if (idx + nb - 1 > na)
    return 1301;
  n = na;
  parts = (Hkey*)calloc((size_t)n + 1, sizeof(Hkey));
  if (parts == NULL)
    return H_MSG_FAIL;
  for (i = 1; i <= n; i++)
  {
    Hkey comp = NULL;
    if (i >= idx && i < idx + nb)
    {
      if (HPGetObj(ph, 2, i - idx + 1, &comp) != H_MSG_OK)
      {
        free(parts);
        return H_MSG_FAIL;
      }
    }
    else if (HPGetObj(ph, 1, i, &comp) != H_MSG_OK)
    {
      free(parts);
      return H_MSG_FAIL;
    }
    if (DBObjectRetain(ph, comp, &parts[i - 1]) != H_MSG_OK)
    {
      free(parts);
      return H_MSG_FAIL;
    }
  }
  err = DBStoreTuple(ph, parts, n, &out);
  free(parts);
  if (err != H_MSG_OK)
    return err;
  err = HProcSetOutObjHandle(ph, 1, out);
  if (err != H_MSG_OK)
  {
    DBObjectRelease(ph, out);
    return err;
  }
  return H_MSG_OK;
}

void HtsOpReplaceObj(Hproc_handle ph) { HProcFail(ph, HtsReplaceObj(ph)); }
