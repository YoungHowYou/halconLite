/*****************************************************************************
 * tuple_op.c -- element access for the tuple_* operators
 *****************************************************************************
 *
 * The slot layout is the Hctuple layout (see cproc_params.h):
 *   value@0x00, type@0x08, num@0x10, capacity@0x18, flags@0x20, elem@0x28
 *
 *****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"

#include "hproc_internal.h"
#include "tuple_op.h"
#include "tuple_outtype_data.h"

HProcParam* HtsInCtrl(Hproc_handle proc_handle, int par)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam**   arr;

  if (p == NULL || p->ctx == NULL || par < 0 || par >= HPROC_MAX_CTRL_PAR)
    return NULL;
  arr = (HProcParam**)*(void**)(void*)((unsigned char*)p->ctx +
                                       HPROC_CTX_IN_CTRL_BASE);
  return arr != NULL ? arr[par] : NULL;
}

HProcParam* HtsOutCtrl(Hproc_handle proc_handle, int par)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam**   arr;

  if (p == NULL || p->ctx == NULL || par < 0 || par >= HPROC_MAX_CTRL_PAR)
    return NULL;
  arr = (HProcParam**)*(void**)(void*)((unsigned char*)p->ctx +
                                       HPROC_CTX_OUT_CTRL_BASE);
  if (arr == NULL)
    return NULL;
  if (arr[par] == NULL)
  {
    /* The HDevelop host initialises every output control slot with
       HLIInitOCT before it calls the operator; the C++ binding
       (HalconAPI::PreCall) does not, which left the pointer table entry
       NULL and every tuple_* operator without an output. Publish the
       slot the HLI layout reserves for this parameter instead. */
    HProcParam* slot = (HProcParam*)(void*)((unsigned char*)p->ctx +
                                          HPROC_CTX_OUT_PARAM +
                                          (size_t)par * HPROC_PARAM_SIZE);

    slot->value.p  = NULL;
    slot->type     = 0;
    slot->num      = 0;
    slot->capacity = 0;
    slot->flags    = 0;
    slot->elem.p   = slot;
    arr[par]       = slot;
  }
  return arr[par];
}

/* Per element view of a MIXED tuple. Hcpar is {union par; int type;} which is
   exactly what the elem pointer refers to; HProcParam declares that pointer
   through the union member `p`, so cast it explicitly. */
static Hcpar const* HtsMixed(HProcParam const* t, INT4_8 i)
{
  return ((Hcpar const*)t->elem.p) + i;
}

bool HtsElemIsString(HProcParam const* t, INT4_8 i)
{
  if (t == NULL || i < 0 || i >= t->num)
    return false;
  if (t->type == 4)
  {
    /* A scalar keeps its value in the value slot. Reading it from there instead
       of through `elem` matters because a caller may hand us a tuple whose
       `elem` was copied verbatim from another tuple: hdevengine does exactly
       that when it stages an input control parameter, and `elem[0]` then names
       the source tuple rather than this one. Measured with dyn_threshold, whose
       Offset arrived as 1.43e+06 instead of 10 for that reason. */
    if (t->capacity == 0)
      return t->value.s != NULL;
    return t->elem.s != NULL && t->elem.s[i] != NULL;
  }
  if (t->type == 8)
    return HtsMixed(t, i)->type == 4;
  return false;
}

int HtsElemType(HProcParam const* t, INT4_8 i)
{
  if (t == NULL || i < 0 || i >= t->num)
    return 0;
  if (t->type == 8)
    return HtsMixed(t, i)->type;
  return t->type;
}

char const* HtsElemString(HProcParam const* t, INT4_8 i)
{
  if (!HtsElemIsString(t, i))
    return NULL;
  if (t->type == 4)
    return (t->capacity == 0) ? t->value.s : t->elem.s[i];
  return HtsMixed(t, i)->par.s;
}

double HtsElemDouble(HProcParam const* t, INT4_8 i)
{
  if (t == NULL || i < 0 || i >= t->num)
    return 0.0;
  if (t->type == 1)
    return (t->capacity == 0) ? (double)t->value.l : (double)t->elem.l[i];
  if (t->type == 2)
    return (t->capacity == 0) ? t->value.d : t->elem.d[i];
  if (t->type == 4)
    return 0.0;
  if (t->type == 8)
  {
    Hcpar const* e = HtsMixed(t, i);
    if (e->type == 1)
      return (double)e->par.l;
    if (e->type == 2)
      return e->par.d;
    return 0.0;
  }
  return 0.0;
}

INT4_8 HtsElemLong(HProcParam const* t, INT4_8 i)
{
  if (t == NULL || i < 0 || i >= t->num)
    return 0;
  if (t->type == 1)
    return (t->capacity == 0) ? t->value.l : t->elem.l[i];
  if (t->type == 2)
    return (t->capacity == 0) ? (INT4_8)t->value.d : (INT4_8)t->elem.d[i];
  if (t->type == 8)
  {
    Hcpar const* e = HtsMixed(t, i);
    if (e->type == 1)
      return e->par.l;
    if (e->type == 2)
      return (INT4_8)e->par.d;
  }
  return 0;
}

/* Element blocks use the host Hct layout: a memory marker at elem-0x20,
   a reference count at elem-0x10, then the element payload. Every string
   element has its own allocation. */
typedef struct
{
  size_t marker;
  size_t reserved0;
  size_t refcount;
  size_t reserved1;
} HtsTupHeader;

/* The block has to come from the HX layer: halconc.dll releases operator
   output through halcon's HctFreeArray, which frees every element and the
   block itself with HXFreeGeneral. A block from the C runtime cannot be handed
   to that code (measured: STATUS_HEAP_CORRUPTION 0xC0000374 on the first
   array-valued operator result). */
static void* HtsOutBlockAlloc(size_t bytes)
{
  HtsTupHeader* h = NULL;

  if (HXAlloc(HTSProcHandle(), sizeof(HtsTupHeader) + bytes, (void*)&h) !=
          H_MSG_OK ||
      h == NULL)
    return NULL;
  h->marker = 0;
  h->reserved0 = 0;
  h->refcount = 1;
  h->reserved1 = 0;
  return (void*)(h + 1);
}

static void HtsOutBlockFree(void* payload)
{
  if (payload != NULL)
    HXFreeGeneral(HTSProcHandle(), (void*)(((HtsTupHeader*)payload) - 1));
}

static char* HtsDupString(char const* s)
{
  size_t n = s != NULL ? strlen(s) + 1 : 1;
  char*  p = NULL;

  if (HXAlloc(HTSProcHandle(), n, (void*)&p) != H_MSG_OK || p == NULL)
    return NULL;
  if (s != NULL)
    memcpy(p, s, n);
  else
    p[0] = '\0';
  return p;
}

static void HtsFreeString(char* s)
{
  if (s != NULL)
    HXFreeGeneral(HTSProcHandle(), s);
}

static HProcParam* HtsPrepareOut(Hproc_handle proc_handle, int par, int type,
                                 INT4_8 num)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam*    slot = HtsOutCtrl(proc_handle, par);

  if (p == NULL || slot == NULL || num < 0)
    return NULL;
  *((uint32_t*)(void*)((unsigned char*)p->ctx + HPROC_CTX_INIT_OC_BITS)) |=
      1u << par;
  slot->type = type;
  slot->num  = num;
  return slot;
}

static Herror HtsEmitLongs(Hproc_handle proc_handle, int par,
                           INT4_8 const* values, INT4_8 num)
{
  HProcParam* slot = HtsPrepareOut(proc_handle, par, 1, num);
  INT4_8      i;

  if (slot == NULL)
    return H_MSG_FAIL;
  if (num == 0)
  {
    slot->value.p  = NULL;
    slot->capacity = 0;
    slot->flags    = 0;
    /* An EMPTY tuple still points `elem` at itself. The shipped reset does the
       same (`elem = tuple`), and a caller reads `*(elem)` without checking the
       count first -- hdevelop did exactly that on a get_system result this tree
       answered as empty, and `elem = NULL` turned it into
       STATUS_ACCESS_VIOLATION at hdevelop.exe + 0xA94204. */
    slot->elem.p   = slot;
    return H_MSG_OK;
  }
  if (num == 1)
  {
    slot->value.l  = values[0];
    slot->capacity = 0;
    slot->flags    = 0;
    slot->elem.l   = &slot->value.l;
    return H_MSG_OK;
  }
  {
    INT4_8* block =
        (INT4_8*)HtsOutBlockAlloc((size_t)num * sizeof(INT4_8));
    if (block == NULL)
      return H_MSG_FAIL;
    for (i = 0; i < num; i++)
      block[i] = values[i];
    slot->value.p  = NULL;
    slot->capacity = num;
    slot->flags    = HPROC_PARAM_FLAG_HTS_BLOCK;
    slot->elem.l   = block;
  }
  return H_MSG_OK;
}

static Herror HtsEmitDoubles(Hproc_handle proc_handle, int par,
                             double const* values, INT4_8 num)
{
  HProcParam* slot = HtsPrepareOut(proc_handle, par, 2, num);
  INT4_8      i;

  if (slot == NULL)
    return H_MSG_FAIL;
  if (num == 0)
  {
    slot->value.p  = NULL;
    slot->capacity = 0;
    slot->flags    = 0;
    /* An EMPTY tuple still points `elem` at itself. The shipped reset does the
       same (`elem = tuple`), and a caller reads `*(elem)` without checking the
       count first -- hdevelop did exactly that on a get_system result this tree
       answered as empty, and `elem = NULL` turned it into
       STATUS_ACCESS_VIOLATION at hdevelop.exe + 0xA94204. */
    slot->elem.p   = slot;
    return H_MSG_OK;
  }
  if (num == 1)
  {
    slot->value.d  = values[0];
    slot->capacity = 0;
    slot->flags    = 0;
    slot->elem.d   = &slot->value.d;
    return H_MSG_OK;
  }
  {
    double* block = (double*)HtsOutBlockAlloc((size_t)num * sizeof(double));
    if (block == NULL)
      return H_MSG_FAIL;
    for (i = 0; i < num; i++)
      block[i] = values[i];
    slot->value.p  = NULL;
    slot->capacity = num;
    slot->flags    = HPROC_PARAM_FLAG_HTS_BLOCK;
    slot->elem.d   = block;
  }
  return H_MSG_OK;
}

extern Herror HctCreateArray(Hproc_handle proc, HProcParam* t,
                             int elem_type, INT4_8 capacity, int memtype);
extern Herror HctFreeArray(Hproc_handle proc, HProcParam* t);
extern Herror HctFreeArrayElementsRange(Hproc_handle proc, HProcParam* t,
                                        INT4_8 first, INT4_8 last);

/* Publish strings through the same Hct storage path as the rest of the host,
   so allocation layout, ownership and scalar/array representation stay aligned. */
Herror HtsOutStringsSlot(HProcParam* slot, char const* const* values,
                         INT4_8 num)
{
  Hproc_handle proc = HTSProcHandle();
  INT4_8 i;
  Herror err;

  if (slot == NULL)
    return H_MSG_FAIL;
  if (num < 0)
    num = 0;
  err = HctCreateArray(proc, slot, HPROC_PARAM_TYPE_STRING, num, 1);
  if (err != H_MSG_OK)
    return err;
  for (i = 0; i < num; i++)
  {
    char* copy = HtsDupString(values[i]);

    if (copy == NULL)
    {
      (void)HctFreeArrayElementsRange(proc, slot, 0, i - 1);
      (void)HctFreeArray(proc, slot);
      return H_MSG_FAIL;
    }
    if (num == 1)
      slot->value.s = copy;
    else
      slot->elem.s[i] = copy;
  }
  if (num == 1)
    slot->elem.s = &slot->value.s;
  return H_MSG_OK;
}

static Herror HtsEmitStrings(Hproc_handle proc_handle, int par,
                             char const* const* values, INT4_8 num)
{
  return HtsOutStringsSlot(HtsPrepareOut(proc_handle, par, 4, num), values,
                           num);
}

Herror HtsOutNumbers(Hproc_handle proc_handle, int par, double const* values,
                     INT4_8 num, bool prefer_long)
{
  if (num == 1 && prefer_long)
  {
    INT4_8 v = (INT4_8)values[0];
    return HtsOutLongs(proc_handle, par, &v, 1);
  }
  return HtsOutDoubles(proc_handle, par, values, num);
}

/* The slot takes its own reference: the shipped HLISetH adds one on the
   input side and the output side has to match, otherwise the slot release in
   HLIClearAllIOCT steals the reference the caller is still using. */
extern Hphandle HHandleCopy(Hphandle handle);

Herror HtsOutHandles(Hproc_handle proc_handle, int par, void* const* values,
                     INT4_8 num)
{
  HProcParam* slot = HtsPrepareOut(proc_handle, par, 16, num);
  INT4_8      i;

  if (slot == NULL)
    return H_MSG_FAIL;
  if (num == 0)
  {
    slot->value.p  = NULL;
    slot->capacity = 0;
    slot->flags    = 0;
    /* An EMPTY tuple still points `elem` at itself. The shipped reset does the
       same (`elem = tuple`), and a caller reads `*(elem)` without checking the
       count first -- hdevelop did exactly that on a get_system result this tree
       answered as empty, and `elem = NULL` turned it into
       STATUS_ACCESS_VIOLATION at hdevelop.exe + 0xA94204. */
    slot->elem.p   = slot;
    return H_MSG_OK;
  }
  if (num == 1)
  {
    slot->value.p  = (void*)HHandleCopy((Hphandle)values[0]);
    slot->capacity = 0;
    slot->flags    = 1 | HPROC_PARAM_FLAG_HTS_HANDLE_REF;
    slot->elem.p   = &slot->value.p;
    return H_MSG_OK;
  }
  {
    Hphandle* block =
        (Hphandle*)HtsOutBlockAlloc((size_t)num * sizeof(Hphandle));
    if (block == NULL)
      return H_MSG_FAIL;
    for (i = 0; i < num; i++)
      block[i] = HHandleCopy((Hphandle)values[i]);
    slot->value.p  = NULL;
    slot->capacity = num;
    slot->flags    = HPROC_PARAM_FLAG_HTS_BLOCK | 1 |
                     HPROC_PARAM_FLAG_HTS_HANDLE_REF;
    slot->elem.p   = block;
  }
  return H_MSG_OK;
}

Herror HtsOutOwnedHandles(Hproc_handle proc_handle, int par,
                          void* const* values, INT4_8 num)
{
  extern Herror HHandleClear(Hproc_handle proc, Hphandle handle);
  Herror err = HtsOutHandles(proc_handle, par, values, num);
  INT4_8 i;

  for (i = 0; i < num; i++)
    if (values[i] != NULL)
      (void)HHandleClear(proc_handle, (Hphandle)values[i]);
  return err;
}

static Herror HtsEmitMixedTuple(Hproc_handle proc_handle, int par,
                               HtsOutElem const* elems, INT4_8 num)
{
  extern Herror HHandleClear(Hproc_handle proc, Hphandle handle);
  HProcParam* slot;
  INT4_8      i;
  Hcpar*      block;

  if (num == 0)
    return HtsEmitLongs(proc_handle, par, NULL, 0);
  if (num == 1)
  {
    switch (elems[0].kind)
    {
      case 1:
        return HtsEmitDoubles(proc_handle, par, &elems[0].d, 1);
      case 2:
        return HtsEmitStrings(proc_handle, par, &elems[0].s, 1);
      case 3:
        return HtsOutHandles(proc_handle, par, &elems[0].h, 1);
      default:
        return HtsEmitLongs(proc_handle, par, &elems[0].l, 1);
    }
  }

  /* one block for the Hcpar vector plus one allocation per string element */
  block = (Hcpar*)HtsOutBlockAlloc((size_t)num * sizeof(Hcpar));
  if (block == NULL)
    return H_MSG_FAIL;
  for (i = 0; i < num; i++)
  {
    switch (elems[i].kind)
    {
      case 1:
        block[i].par.d = elems[i].d;
        block[i].type  = 2;
        break;
      case 2:
        block[i].par.s = HtsDupString(elems[i].s);
        block[i].type  = 4;
        if (block[i].par.s == NULL)
        {
          INT4_8 k;
          for (k = 0; k < i; k++)
          {
            if (block[k].type == 4)
              HtsFreeString(block[k].par.s);
            else if (block[k].type == 16)
              (void)HHandleClear(proc_handle, block[k].par.h);
          }
          HtsOutBlockFree(block);
          return H_MSG_FAIL;
        }
        break;
      case 3:
        block[i].par.h = HHandleCopy((Hphandle)elems[i].h);
        block[i].type  = 16;
        break;
      default:
        block[i].par.l = elems[i].l;
        block[i].type  = 1;
        break;
    }
  }
  slot = HtsPrepareOut(proc_handle, par, 8, num);
  if (slot == NULL)
  {
    for (i = 0; i < num; i++)
    {
      if (block[i].type == 4)
        HtsFreeString(block[i].par.s);
      else if (block[i].type == 16)
        (void)HHandleClear(proc_handle, block[i].par.h);
    }
    HtsOutBlockFree(block);
    return H_MSG_FAIL;
  }
  slot->value.p  = NULL;
  slot->capacity = num;
  slot->flags    = 1 | HPROC_PARAM_FLAG_HTS_BLOCK;
  slot->elem.p   = block;
  return H_MSG_OK;
}
/* Read one input slot as element views. The dict/message operators and
   tuple_concat all need this: HtsOutElem is the only representation that keeps
   long, double, string and handle apart. The shipped runtime concatenates any
   element kinds -- tuple_concat('area','row') answers ["area","row"] and
   tuple_concat(1,'a') answers [1,"a"] (measured with bin/hrun.exe), which the
   old numeric-only version collapsed to 0. */
static HtsOutElem* HtsElemsFromRaw(void const* raw, int type, INT4_8 n,
                                   INT4_8* num)
{
  HtsOutElem* elems;
  INT4_8 i;

  if (num != NULL)
    *num = 0;
  if (raw == NULL || n == 0)
    return NULL;
  elems = (HtsOutElem*)calloc((size_t)n, sizeof(HtsOutElem));
  if (elems == NULL)
    return NULL;
  for (i = 0; i < n; i++)
  {
    if (type == HPROC_PARAM_TYPE_HANDLE)
    {
      elems[i].kind = 3;
      elems[i].h = ((void* const*)raw)[i];
    }
    else if (type == HPROC_PARAM_TYPE_STRING)
    {
      elems[i].kind = 2;
      elems[i].s = ((char* const*)raw)[i];
    }
    else if (type == HPROC_PARAM_TYPE_DOUBLE)
    {
      elems[i].kind = 1;
      elems[i].d = ((double const*)raw)[i];
    }
    else if (type == HPROC_PARAM_TYPE_MIXED)
    {
      Hcpar const* e = (Hcpar const*)raw + i;
      if (e->type == HPROC_PARAM_TYPE_DOUBLE)
      {
        elems[i].kind = 1;
        elems[i].d = e->par.d;
      }
      else if (e->type == HPROC_PARAM_TYPE_STRING)
      {
        elems[i].kind = 2;
        elems[i].s = e->par.s;
      }
      else if (e->type == HPROC_PARAM_TYPE_HANDLE)
      {
        elems[i].kind = 3;
        elems[i].h = (void*)e->par.h;
      }
      else
        elems[i].l = e->par.l;
    }
    else
      elems[i].l = ((INT4_8 const*)raw)[i];
  }
  if (num != NULL)
    *num = n;
  return elems;
}

HtsOutElem* HtsInElems(HProcParam const* p, INT4_8* num)
{
  void const* raw;

  if (p == NULL)
  {
    if (num != NULL)
      *num = 0;
    return NULL;
  }
  raw = p->capacity == 0 ? (void const*)&p->value : p->elem.p;
  return HtsElemsFromRaw(raw, p->type, p->num, num);
}

HtsOutElem* HtsInElemsPar(Hproc_handle proc_handle, int par, INT4_8* num)
{
  void const* raw = NULL;
  INT4_8 n = 0;
  int type = 0;

  HPGetPElem(proc_handle, par, &raw, &n, &type);
  return HtsElemsFromRaw(raw, type, n, num);
}

/* ---- result type of the tuple operators --------------------------------- */

/* Every shipped tuple operator ends in
 *     HPrepOut(proc_handle, par, type, num, &out)      halcon.dll rva 0x756580
 * and the third argument decides the output type; tools/dump_tuple_outtype.py
 * recovers it for all 147 operators (baseline/tuple_outtype.txt). The table
 * below was generated from that file by tools/gen_tuple_outtype.py. */
static short const g_promote_type[17] = {0, 1, 2, 2, 4, 4, 4, 4,
                                         8, 8, 8, 8, 8, 8, 8, 8, 16};

static HtsOutTypeRule const* HtsFindOutTypeRule(Hproc_handle proc_handle)
{
  int opid;
  int i;

  if (proc_handle == NULL)
    return NULL;
  opid = (int)((HProcInstance*)proc_handle)->creator;
  for (i = 0; i < HTS_OUT_TYPE_RULE_COUNT; i++)
    if (g_out_type_rules[i].opid == opid)
      return &g_out_type_rules[i];
  return NULL;
}

/* Type the shipped operator gives its result tuple, or -1 when this call is not
   a tuple operator (or one of the 16 that build their own output). */
static int HtsForcedOutType(Hproc_handle proc_handle)
{
  HtsOutTypeRule const* rule = HtsFindOutTypeRule(proc_handle);
  HProcParam*           a;
  int                   idx;

  if (rule == NULL)
    return -1;
  if (rule->kind == 0)
    return rule->value;
  a = HtsInCtrl(proc_handle, 0);
  if (rule->kind == 1)
    return a != NULL ? a->type : -1;
  idx = (a != NULL ? a->type : 1) | rule->value;
  if (rule->in_mask == 3)
  {
    HProcParam* b = HtsInCtrl(proc_handle, 1);
    if (b != NULL)
      idx |= b->type;
  }
  if (idx < 0 || idx > 16)
    return -1;
  return g_promote_type[idx];
}

static INT4_8 HtsElemAsLong(HtsOutElem const* e)
{
  switch (e->kind)
  {
    case 1:
      return (INT4_8)e->d;
    case 2:
      return e->s != NULL ? (INT4_8)strtoll(e->s, NULL, 10) : 0;
    case 3:
      return 0;
    default:
      return e->l;
  }
}

static double HtsElemAsDouble(HtsOutElem const* e)
{
  switch (e->kind)
  {
    case 1:
      return e->d;
    case 2:
      return e->s != NULL ? atof(e->s) : 0.0;
    case 3:
      return 0.0;
    default:
      return (double)e->l;
  }
}

/* Publish heterogeneous elements, narrowed to the type the shipped operator
 * reports for this call. inverse / sort / select hand in the elements they
 * reordered, and their rule is "follow the input type", so a long input has to
 * come back as a long tuple rather than as MIXED. */
Herror HtsOutMixedTuple(Hproc_handle proc_handle, int par,
                        HtsOutElem const* elems, INT4_8 num)
{
  int     type = HtsForcedOutType(proc_handle);
  INT4_8  i;
  Herror  err;

  if (type < 0 || type == 8 || num < 2)
    return HtsEmitMixedTuple(proc_handle, par, elems, num);
  if (type == HPROC_PARAM_TYPE_STRING)
  {
    char const** v = (char const**)malloc((size_t)num * sizeof(char const*));
    if (v == NULL)
      return H_MSG_FAIL;
    for (i = 0; i < num; i++)
      v[i] = (elems[i].kind == 2 && elems[i].s != NULL) ? elems[i].s : "";
    err = HtsEmitStrings(proc_handle, par, v, num);
    free((void*)v);
    return err;
  }
  if (type == HPROC_PARAM_TYPE_HANDLE)
  {
    void** v = (void**)malloc((size_t)num * sizeof(void*));
    if (v == NULL)
      return H_MSG_FAIL;
    for (i = 0; i < num; i++)
      v[i] = elems[i].h;
    err = HtsOutHandles(proc_handle, par, v, num);
    free(v);
    return err;
  }
  if (type == HPROC_PARAM_TYPE_DOUBLE)
  {
    double* v = (double*)malloc((size_t)num * sizeof(double));
    if (v == NULL)
      return H_MSG_FAIL;
    for (i = 0; i < num; i++)
      v[i] = HtsElemAsDouble(&elems[i]);
    err = HtsEmitDoubles(proc_handle, par, v, num);
    free(v);
    return err;
  }
  {
    INT4_8* v = (INT4_8*)malloc((size_t)num * sizeof(INT4_8));
    if (v == NULL)
      return H_MSG_FAIL;
    for (i = 0; i < num; i++)
      v[i] = HtsElemAsLong(&elems[i]);
    err = HtsEmitLongs(proc_handle, par, v, num);
    free(v);
    return err;
  }
}

static Herror HtsEmitMixedNumbers(Hproc_handle proc_handle, int par,
                                  double const* values, INT4_8 num,
                                  bool as_long)
{
  HtsOutElem* elems;
  Herror      err;
  INT4_8      i;

  elems = (HtsOutElem*)calloc((size_t)num, sizeof(HtsOutElem));
  if (elems == NULL)
    return H_MSG_FAIL;
  for (i = 0; i < num; i++)
  {
    if (as_long)
    {
      elems[i].kind = 0;
      elems[i].l    = (INT4_8)values[i];
    }
    else
    {
      elems[i].kind = 1;
      elems[i].d    = values[i];
    }
  }
  err = HtsOutMixedTuple(proc_handle, par, elems, num);
  free(elems);
  return err;
}

/* Convert a numeric result to `type`. A scalar result keeps its own form: the
   shipped runtime only widens element blocks. */
static Herror HtsOutNumbersAs(Hproc_handle proc_handle, int par, int type,
                              double const* values, INT4_8 num, bool prefer_long)
{
  double* tmp;
  Herror  err;
  INT4_8  i;

  if (num == 0)
    return HtsEmitLongs(proc_handle, par, NULL, 0);
  if (type == 8)
  {
    if (num == 1)
    {
      INT4_8 lv = (INT4_8)values[0];

      return prefer_long ? HtsEmitLongs(proc_handle, par, &lv, 1)
                         : HtsEmitDoubles(proc_handle, par, values, 1);
    }
    return HtsEmitMixedNumbers(proc_handle, par, values, num, prefer_long);
  }
  tmp = (double*)malloc((size_t)num * sizeof(double));
  if (tmp == NULL)
    return H_MSG_FAIL;
  for (i = 0; i < num; i++)
    tmp[i] = values[i];
  if (type == 1)
  {
    INT4_8* lv = (INT4_8*)malloc((size_t)num * sizeof(INT4_8));
    if (lv == NULL)
    {
      free(tmp);
      return H_MSG_FAIL;
    }
    for (i = 0; i < num; i++)
      lv[i] = (INT4_8)values[i];
    err = HtsEmitLongs(proc_handle, par, lv, num);
    free(lv);
  }
  else
    err = HtsEmitDoubles(proc_handle, par, tmp, num);
  free(tmp);
  return err;
}

Herror HtsOutLongs(Hproc_handle proc_handle, int par, INT4_8 const* values,
                   INT4_8 num)
{
  int     type = HtsForcedOutType(proc_handle);
  double* tmp;
  Herror  err;
  INT4_8  i;

  if (type < 0 || type == 1)
    return HtsEmitLongs(proc_handle, par, values, num);
  tmp = (double*)malloc((size_t)(num > 0 ? num : 1) * sizeof(double));
  if (tmp == NULL)
    return H_MSG_FAIL;
  for (i = 0; i < num; i++)
    tmp[i] = (double)values[i];
  err = HtsOutNumbersAs(proc_handle, par, type, tmp, num, true);
  free(tmp);
  return err;
}

Herror HtsOutDoubles(Hproc_handle proc_handle, int par, double const* values,
                     INT4_8 num)
{
  int type = HtsForcedOutType(proc_handle);

  if (type < 0 || type == 2)
    return HtsEmitDoubles(proc_handle, par, values, num);
  return HtsOutNumbersAs(proc_handle, par, type, values, num, false);
}

Herror HtsOutStrings(Hproc_handle proc_handle, int par,
                     char const* const* values, INT4_8 num)
{
  /* every string producing tuple operator has the fixed rule `const 4` */
  return HtsEmitStrings(proc_handle, par, values, num);
}

/* tuple_constant( : : Name : Value )
 *
 * Named constant lookup.  hdevelop reads exactly one of these while it builds
 * the image window, so the name it asks for is the interesting part: with the
 * placeholder answered as 9055 HDevelop reports "创建图像窗口失败: Operator is
 * disabled".  HTS_TUPLE_CONST_LOG records the requested name. */
void HtsOpTupleConstant(Hproc_handle proc_handle)
{
  HProcParam* s = HtsInCtrl(proc_handle, 0);
  char const* name = (s != NULL) ? HtsElemString(s, 0) : NULL;
  static bool logInitialized = false;
  static char const* logPath = NULL;

  if (!logInitialized)
  {
    logPath = getenv("HTS_TUPLE_CONST_LOG");
    logInitialized = true;
  }
  char const* lp = logPath;

  if (lp != NULL && lp[0] != 0)
  {
    FILE* f = fopen(lp, "a");

    if (f != NULL)
    {
      fprintf(f, "%s\n", name != NULL ? name : "(null)");
      fclose(f);
    }
  }
  if (name == NULL)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  if (_stricmp(name, "pi") == 0)
  {
    double v = 3.14159265358979323846;

    HtsOutDoubles(proc_handle, 0, &v, 1);
    return;
  }
  if (_stricmp(name, "e") == 0)
  {
    double v = 2.71828182845904523536;

    HtsOutDoubles(proc_handle, 0, &v, 1);
    return;
  }
  /* The integer limits are what hdevelop actually asks for: it reads
     tuple_constant('H_INT_MAX') once while building the image window (captured
     with HTS_TUPLE_CONST_LOG), and answering 9055 there is what produced
     "????????: Operator is disabled". */
  if (_stricmp(name, "H_INT_MAX") == 0)
  {
    INT4_8 v = 9223372036854775807LL;

    HtsOutLongs(proc_handle, 0, &v, 1);
    return;
  }
  if (_stricmp(name, "H_INT_MIN") == 0)
  {
    INT4_8 v = (-9223372036854775807LL - 1LL);

    HtsOutLongs(proc_handle, 0, &v, 1);
    return;
  }
  HProcFail(proc_handle, 1301);
}
