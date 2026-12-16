/*****************************************************************************
 * tuple.c
 *****************************************************************************
 *
 * Project:     HalconLite
 * Description: Htuple C layer (create / set / get / copy / resize / destroy)
 *              for halconc.dll, plus the checked M* front end used by the
 *              published HALCON/C macros.
 *
 * Behaviour was recovered from the shipped halconc.dll:
 *   - reverse engineering of the F* / M* wrappers (Ghidra)
 *   - black box probes of the shipped implementation (tools/probe_tuple.py)
 *
 * Observable state machine of Hctuple (see include/HBase.h):
 *   capacity == 0  scalar fast path, the element lives in val, elem -> self
 *   capacity  > 0  element block behind elem
 *                    val.type == LONG/DOUBLE/STRING/HANDLE : homogeneous
 *                    val.type == MIXED_PAR                 : Hcpar array
 *   flags bit0     the tuple owns the heap strings of this block
 *   flags bit1     the block is reference counted (copy-on-write)
 *
 * Capacity growth matches the shipped implementation: a resize that needs
 * more room allocates 10 slots, and 2 * len once len reaches 10.
 *
 *****************************************************************************/

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
/* The Windows 10 SDK expands macros inside winbase.h in a way MSVC flags as
   undefined behaviour (C5105); it is benign and outside this translation unit. */
#pragma warning(disable : 5105)
#include <windows.h>

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"
#include "HalconC.h"
#include "HalconCDefs.h"

#include "ctuple_internal.h"

extern Hphandle HHandleCopy(Hphandle handle);

/* halconc.dll does not own tuple memory: the shipped F_destroy_tuple forwards
   to halcon's HctFreeArray, which releases every element and the element block
   through HXFreeGeneral, and HctCreateArray hands them out through
   HXAllocGeneral.  The two allocators must therefore match -- a block from
   halcon.dll is released by halcon.dll, a block from HalconLite's halcon by
   HalconLite's halcon -- so the tuple layer allocates and releases through the
   same HX primitives instead of the C runtime.
   Measured: interleaving our CRT malloc with the shipped HXFreeGeneral ends
   the run with STATUS_HEAP_CORRUPTION (0xC0000374) on the first operator that
   returns an array (mult/sub/neg); scalar results never touch a block. */
extern Herror       HHandleClear(Hproc_handle proc, Hphandle handle);
extern Herror       HXAlloc(Hproc_handle proc_handle, size_t size, void* void_p);
extern Herror       HctFreeArray(Hproc_handle proc_handle, void* t);
extern Herror       HXFreeGeneral(Hproc_handle proc_handle, void* mem);
extern Hproc_handle HTSProcHandle(void);

static void* HctTupHxAlloc(size_t bytes)
{
  void* p = NULL;

  if (HXAlloc(HTSProcHandle(), bytes, &p) != H_MSG_OK)
    return NULL;
  return p;
}

static void HctTupHxFree(void* mem)
{
  if (mem != NULL)
    HXFreeGeneral(HTSProcHandle(), mem);
}

char const HctTupEmptyString_[1] = { 0 };

#define HCT_TUP_MIN_CAPACITY 10

typedef struct
{
  size_t memtype;
  size_t reserved;
  size_t refcount;
  size_t reserved2;
} HctTupBlock;

/* ------------------------------------------------------------------------- */
/* element block helpers                                                     */
/* ------------------------------------------------------------------------- */

static void* HctTupBlockAlloc(size_t bytes)
{
  HctTupBlock* b = (HctTupBlock*)HctTupHxAlloc(sizeof(HctTupBlock) + bytes);
  if (b == NULL)
    return NULL;
  b->memtype = 1;
  b->refcount = 1;
  b->reserved = 0;
  b->reserved2 = 0;
  return (void*)(b + 1);
}

static HctTupBlock* HctTupBlockOf(void const* payload)
{
  return ((HctTupBlock*)(void*)payload) - 1;
}

/* An element block sits behind the 16 byte header the HX layer owns, so a
   capacity change re-allocates and copies instead of handing the block to
   realloc, which would move the payload away from its header. */
static HctTupBlock* HctTupBlockResize(HctTupBlock* b, Hlong oldcap,
                                      Hlong newcap, size_t esz)
{
  size_t       oldbytes = sizeof(HctTupBlock) + (size_t)oldcap * esz;
  size_t       newbytes = sizeof(HctTupBlock) + (size_t)newcap * esz;
  HctTupBlock* nb       = (HctTupBlock*)HctTupHxAlloc(newbytes);

  if (nb == NULL)
    return NULL;
  memcpy(nb, b, oldbytes < newbytes ? oldbytes : newbytes);
  HctTupHxFree(b);
  return nb;
}

static size_t HctTupElemSize(int type)
{
  return (type == MIXED_PAR) ? sizeof(Hcpar) : sizeof(void*);
}

static void* HctTupPayload(Htuple const* t)
{
  switch (t->val.type)
  {
  case MIXED_PAR:
    return (void*)t->elem.cpar;
  case STRING_PAR:
    return (void*)t->elem.s;
  case DOUBLE_PAR:
    return (void*)t->elem.d;
  case HANDLE_PAR:
    return (void*)t->elem.h;
  default:
    return (void*)t->elem.l;
  }
}

static void HctTupSetPayload(Htuple* t, void* payload)
{
  switch (t->val.type)
  {
  case MIXED_PAR:
    t->elem.cpar = (Hcpar*)payload;
    break;
  case STRING_PAR:
    t->elem.s = (char**)payload;
    break;
  case DOUBLE_PAR:
    t->elem.d = (double*)payload;
    break;
  case HANDLE_PAR:
    t->elem.h = (Hphandle*)payload;
    break;
  default:
    t->elem.l = (INT4_8*)payload;
    break;
  }
}

static void HctTupFreeString(char const* s)
{
  if (s != NULL && s != HctTupEmptyString_)
    HctTupHxFree((void*)(size_t)s);
}

/* Copy of the shipped string duplicator (halcon helper at 0x1807f1940): an
   empty string is shared instead of allocated, which is what makes
   set_s("") leave the tuple owning nothing. */
static char* HctTupDupString(char const* s)
{
  size_t n;
  char*  p;
  if (s == NULL || *s == '\0' || s == HctTupEmptyString_)
    return (char*)(size_t)HctTupEmptyString_;
  n = strlen(s) + 1;
  p = (char*)HctTupHxAlloc(n);
  if (p != NULL)
    memcpy(p, s, n);
  return p;
}

static void HctTupInitElements(void* payload, int type, Hlong from, Hlong to)
{
  Hlong i;
  switch (type)
  {
  case LONG_PAR:
  {
    INT4_8* p = (INT4_8*)payload;
    for (i = from; i < to; i++)
      p[i] = 0;
    break;
  }
  case DOUBLE_PAR:
  {
    double* p = (double*)payload;
    for (i = from; i < to; i++)
      p[i] = 0.0;
    break;
  }
  case STRING_PAR:
  {
    char const** p = (char const**)payload;
    for (i = from; i < to; i++)
      p[i] = HctTupEmptyString_;
    break;
  }
  case HANDLE_PAR:
  {
    Hphandle* p = (Hphandle*)payload;
    for (i = from; i < to; i++)
      p[i] = NULL;
    break;
  }
  default:
  {
    Hcpar* p = (Hcpar*)payload;
    for (i = from; i < to; i++)
    {
      p[i].par.l = 0;
      p[i].type  = LONG_PAR;
    }
    break;
  }
  }
}

static void HctTupFreeElements(void* payload, int type, Hlong from, Hlong to)
{
  Hlong i;
  if (payload == NULL)
    return;
  if (type == STRING_PAR)
  {
    char const** p = (char const**)payload;
    for (i = from; i < to; i++)
      HctTupFreeString(p[i]);
  }
  else if (type == MIXED_PAR)
  {
    Hcpar* p = (Hcpar*)payload;
    for (i = from; i < to; i++)
    {
      if (p[i].type == STRING_PAR)
        HctTupFreeString(p[i].par.s);
      else if (p[i].type == HANDLE_PAR && p[i].par.h != NULL)
        (void)HHandleClear(NULL, p[i].par.h);
    }
  }
  else if (type == HANDLE_PAR)
  {
    Hphandle* p = (Hphandle*)payload;
    for (i = from; i < to; i++)
      if (p[i] != NULL)
        (void)HHandleClear(NULL, p[i]);
  }
}

static int HctTupNormalizeType(int type)
{
  switch (type)
  {
  case LONG_PAR:
  case DOUBLE_PAR:
  case STRING_PAR:
  case HANDLE_PAR:
    return type;
  default:
    return MIXED_PAR;
  }
}

/* HctResizeArray: newcap = (len > 10) ? 2 * len : 10 (halcon.dll 0x180877e e0..ee f). */
static Hlong HctTupNewCapacity(Hlong len)
{
  return (len <= HCT_TUP_MIN_CAPACITY) ? HCT_TUP_MIN_CAPACITY : 2 * len;
}

/* ------------------------------------------------------------------------- */
/* core operations                                                           */
/* ------------------------------------------------------------------------- */

void HctTupInit(Htuple* t)
{
  t->val.par.l = 0;
  t->val.type  = UNDEF_PAR;
  t->num       = 0;
  t->capacity  = 0;
  t->flags     = 0;
  t->elem.l    = (INT4_8*)(void*)t;
}

void HctTupFree(Htuple* t)
{
  if (t == NULL)
    return;
  if (t->capacity == 0)
    t->elem.l = (INT4_8*)(void*)t;
  (void)HctFreeArray(HTSProcHandle(), (void*)t);
}

static Herror HctTupMakeExclusive(Htuple* t)
{
  void*        payload;
  HctTupBlock* b;
  size_t       esz;
  void*        np;
  Hlong        i;

  if (t->capacity == 0 || (t->flags & HCT_TUP_SHARED) == 0)
    return H_MSG_OK;

  payload = HctTupPayload(t);
  if (payload == NULL)
    return H_MSG_OK;

  b = HctTupBlockOf(payload);
  if (b->refcount <= 1)
    return H_MSG_OK;

  esz = HctTupElemSize(t->val.type);
  np  = HctTupBlockAlloc((size_t)t->capacity * esz);
  if (np == NULL)
    return H_MSG_FAIL;

  memcpy(np, payload, (size_t)t->num * esz);
  if (t->val.type == STRING_PAR)
  {
    char const** src = (char const**)payload;
    char const** dst = (char const**)np;
    for (i = 0; i < t->num; i++)
      dst[i] = HctTupDupString(src[i]);
  }
  else if (t->val.type == MIXED_PAR)
  {
    Hcpar* src = (Hcpar*)payload;
    Hcpar* dst = (Hcpar*)np;
    for (i = 0; i < t->num; i++)
    {
      if (src[i].type == STRING_PAR)
        dst[i].par.s = HctTupDupString(src[i].par.s);
      else if (src[i].type == HANDLE_PAR)
        dst[i].par.h = HHandleCopy(src[i].par.h);
    }
  }
  else if (t->val.type == HANDLE_PAR)
  {
    Hphandle* src = (Hphandle*)payload;
    Hphandle* dst = (Hphandle*)np;
    for (i = 0; i < t->num; i++)
      dst[i] = HHandleCopy(src[i]);
  }
  HctTupInitElements(np, t->val.type, t->num, t->capacity);

  b->refcount--;
  HctTupSetPayload(t, np);
  return H_MSG_OK;
}

/* Promote a homogeneous array to per-element typing (HctConvert2Mixed). */
static Herror HctTupConvertToMixed(Htuple* t)
{
  int          oldtype;
  void*        oldpayload;
  HctTupBlock* b;
  Hlong        newcap;
  Hlong        i;
  Hcpar*       np;
  Hlong        n;

  if (t->val.type == MIXED_PAR || t->capacity == 0)
    return H_MSG_OK;

  oldtype    = t->val.type;
  oldpayload = HctTupPayload(t);
  n          = t->num;

  newcap = HctTupNewCapacity(n);
  if (newcap < t->capacity)
    newcap = t->capacity;

  np = (Hcpar*)HctTupBlockAlloc((size_t)newcap * sizeof(Hcpar));
  if (np == NULL)
    return H_MSG_FAIL;
  HctTupInitElements(np, MIXED_PAR, 0, newcap);

  for (i = 0; i < n; i++)
  {
    switch (oldtype)
    {
    case LONG_PAR:
      np[i].par.l = ((INT4_8*)oldpayload)[i];
      np[i].type  = LONG_PAR;
      break;
    case DOUBLE_PAR:
      np[i].par.d = ((double*)oldpayload)[i];
      np[i].type  = DOUBLE_PAR;
      break;
    case STRING_PAR:
      np[i].par.s = ((char**)oldpayload)[i]; /* ownership moves over */
      np[i].type  = STRING_PAR;
      break;
    case HANDLE_PAR:
      /* ownership moves out of the homogeneous block, but the new mixed
         element is released on its own, so it needs its own reference. */
      np[i].par.h = HHandleCopy(((Hphandle*)oldpayload)[i]);
      np[i].type  = HANDLE_PAR;
      break;
    default:
      np[i].par.l = 0;
      np[i].type  = LONG_PAR;
      break;
    }
  }

  b = HctTupBlockOf(oldpayload);
  if (b->refcount > 1)
    b->refcount--;
  else
    HctTupHxFree(b);

  t->val.type = MIXED_PAR;
  t->capacity = newcap;
  HctTupSetPayload(t, np);
  return H_MSG_OK;
}

static void HctTupCarryScalar(void* payload, int type, Hcpar const* val)
{
  switch (type)
  {
  case LONG_PAR:
    if (val->type == LONG_PAR)
      ((INT4_8*)payload)[0] = val->par.l;
    else if (val->type == DOUBLE_PAR)
      ((INT4_8*)payload)[0] = (INT4_8)llround(val->par.d);
    break;
  case DOUBLE_PAR:
    if (val->type == DOUBLE_PAR)
      ((double*)payload)[0] = val->par.d;
    else if (val->type == LONG_PAR)
      ((double*)payload)[0] = (double)val->par.l;
    break;
  case STRING_PAR:
    if (val->type == STRING_PAR)
      ((char const**)payload)[0] = val->par.s; /* ownership moves over */
    break;
  case HANDLE_PAR:
    if (val->type == HANDLE_PAR)
      ((Hphandle*)payload)[0] = val->par.h;
    break;
  default:
    if (val->type != UNDEF_PAR)
    {
      Hcpar* p  = (Hcpar*)payload;
      p[0].type = val->type;
      p[0].par  = val->par;
    }
    break;
  }
}

Herror HctTupCreate(Htuple* t, Hlong len, int type)
{
  int    ntype;
  size_t esz;
  void*  payload;

  if (t == NULL)
    return H_MSG_FAIL;
  if (len < 0)
    len = 0;

  ntype = HctTupNormalizeType(type);
  HctTupInit(t);

  if (len < 2)
  {
    t->num = len;
    if (ntype == MIXED_PAR)
    {
      /* An explicitly requested per-element tuple starts out as one LONG
         element; an unspecified type stays undefined. */
      if (type == UNDEF_PAR)
      {
        t->val.type = UNDEF_PAR;
      }
      else
      {
        t->val.par.l = 0;
        t->val.type  = LONG_PAR;
      }
      t->flags = HCT_TUP_OWNED;
    }
    else
    {
      t->val.type = ntype;
      t->flags    = (ntype == STRING_PAR || ntype == HANDLE_PAR) ? HCT_TUP_OWNED : 0;
      if (ntype == STRING_PAR)
        t->val.par.s = (char*)(size_t)HctTupEmptyString_;
    }
    return H_MSG_OK;
  }

  esz     = HctTupElemSize(ntype);
  payload = HctTupBlockAlloc((size_t)len * esz);
  if (payload == NULL)
    return H_MSG_FAIL;
  HctTupInitElements(payload, ntype, 0, len);

  t->val.type = ntype;
  t->num      = len;
  t->capacity = len;
  t->flags    = HCT_TUP_OWNED | HCT_TUP_SHARED;
  HctTupSetPayload(t, payload);
  return H_MSG_OK;
}

Herror HctTupResize(Htuple* t, Hlong len)
{
  int          type;
  size_t       esz;
  void*        payload;
  Hlong        newcap;
  Hlong        oldcap;
  Hlong        oldnum;
  HctTupBlock* b;

  if (t == NULL)
    return H_MSG_FAIL;
  if (len < 0)
    len = 0;

  if (t->capacity == 0)
  {
    if (len < 2)
    {
      t->num = len;
      return H_MSG_OK;
    }
    /* scalar -> element block: keep the existing element and its type */
    type = HctTupNormalizeType(t->val.type);
    if (type == MIXED_PAR)
      t->flags |= HCT_TUP_OWNED;
    newcap  = HctTupNewCapacity(len);
    esz     = HctTupElemSize(type);
    payload = HctTupBlockAlloc((size_t)newcap * esz);
    if (payload == NULL)
      return H_MSG_FAIL;
    HctTupInitElements(payload, type, 0, newcap);
    if (t->num > 0)
      HctTupCarryScalar(payload, type, &t->val);
    t->val.type = type;
    t->num      = len;
    t->capacity = newcap;
    t->flags    = HCT_TUP_OWNED | HCT_TUP_SHARED;
    HctTupSetPayload(t, payload);
    return H_MSG_OK;
  }

  oldnum = t->num;
  oldcap = t->capacity;

  if (len < oldnum)
  {
    /* The shipped HctResizeArray drops the elements beyond the new length:
       they are released and reset, so growing again later yields defaults. */
    if (HctTupMakeExclusive(t) != H_MSG_OK)
      return H_MSG_FAIL;
    payload = HctTupPayload(t);
    HctTupFreeElements(payload, t->val.type, len, oldnum);
    HctTupInitElements(payload, t->val.type, len, oldnum);
    t->num = len;

    /* capacity is released once it exceeds twice the new length */
    if (oldcap > HCT_TUP_MIN_CAPACITY && oldcap > 2 * len)
    {
      newcap = (len < HCT_TUP_MIN_CAPACITY) ? HCT_TUP_MIN_CAPACITY : len;
      esz    = HctTupElemSize(t->val.type);
      b      = HctTupBlockOf(payload);
      b      = HctTupBlockResize(b, oldcap, newcap, esz);
      if (b == NULL)
        return H_MSG_FAIL;
      t->capacity = newcap;
      HctTupSetPayload(t, (void*)(b + 1));
    }
    return H_MSG_OK;
  }

  if (len == oldnum)
    return H_MSG_OK;

  if (len > oldcap)
  {
    if (HctTupMakeExclusive(t) != H_MSG_OK)
      return H_MSG_FAIL;
    newcap  = HctTupNewCapacity(len);
    esz     = HctTupElemSize(t->val.type);
    payload = HctTupPayload(t);
    b       = HctTupBlockOf(payload);
    b       = HctTupBlockResize(b, oldcap, newcap, esz);
    if (b == NULL)
      return H_MSG_FAIL;
    payload = (void*)(b + 1);
    HctTupInitElements(payload, t->val.type, oldcap, newcap);
    t->capacity = newcap;
    HctTupSetPayload(t, payload);
  }

  HctTupInitElements(HctTupPayload(t), t->val.type, oldnum, len);
  t->num = len;
  return H_MSG_OK;
}

Herror HctTupCopy(Htuple const* src, Htuple* dst)
{
  extern Herror HctCopyArray(Hproc_handle proc, Htuple* dst,
                             Htuple* src, int mode);

  if (src == NULL || dst == NULL || src == dst)
    return H_MSG_FAIL;
  HctTupInit(dst);
  return HctCopyArray(HTSProcHandle(), dst, (Htuple*)(void*)src, 4);
}

void HctTupAttach(Htuple* src, Htuple* dst)
{
  if (src == NULL || dst == NULL || src == dst)
    return;

  HctTupFree(dst);

  dst->val   = src->val;
  dst->num   = src->num;
  dst->capacity = src->capacity;
  dst->flags = src->flags;
  if (src->capacity == 0)
    dst->elem.l = (INT4_8*)(void*)dst;
  else
    HctTupSetPayload(dst, HctTupPayload(src));

  /* The shipped implementation leaves src untouched but hands over the
     element block; clearing it keeps a stray destroy(src) harmless. */
  HctTupInit(src);
}

/* Grow so that idx is addressable, mirroring the implicit resize of set_*. */
static Herror HctTupEnsureIndex(Htuple* t, Hlong idx)
{
  if (idx < 0)
    return H_MSG_FAIL;
  if (idx < t->num)
    return H_MSG_OK;
  return HctTupResize(t, idx + 1);
}

Herror HctTupSetL(Htuple* t, Hlong idx, Hlong value)
{
  void* payload;
  Hcpar* cpar;

  if (t == NULL || HctTupEnsureIndex(t, idx) != H_MSG_OK)
    return H_MSG_FAIL;

  if (t->capacity == 0)
  {
    if (t->val.type == STRING_PAR)
      HctTupFreeString(t->val.par.s);
    else if (t->val.type == HANDLE_PAR && t->val.par.h != NULL)
      (void)HHandleClear(NULL, t->val.par.h);
    t->val.par.l = value;
    t->val.type  = LONG_PAR;
    t->flags &= ~HCT_TUP_OWNED;
    t->num = 1;
    return H_MSG_OK;
  }

  if (HctTupMakeExclusive(t) != H_MSG_OK)
    return H_MSG_FAIL;

  if (t->val.type == LONG_PAR)
  {
    ((INT4_8*)HctTupPayload(t))[idx] = value;
    return H_MSG_OK;
  }

  if (t->val.type == MIXED_PAR)
  {
    cpar = (Hcpar*)HctTupPayload(t);
    if (cpar[idx].type == STRING_PAR)
      HctTupFreeString(cpar[idx].par.s);
    else if (cpar[idx].type == HANDLE_PAR && cpar[idx].par.h != NULL)
      (void)HHandleClear(NULL, cpar[idx].par.h);
    cpar[idx].par.l = value;
    cpar[idx].type  = LONG_PAR;
    return H_MSG_OK;
  }

  if (HctTupConvertToMixed(t) != H_MSG_OK)
    return H_MSG_FAIL;
  payload = HctTupPayload(t);
  cpar    = (Hcpar*)payload;
  if (cpar[idx].type == STRING_PAR)
    HctTupFreeString(cpar[idx].par.s);
  else if (cpar[idx].type == HANDLE_PAR && cpar[idx].par.h != NULL)
    (void)HHandleClear(NULL, cpar[idx].par.h);
  cpar[idx].par.l = value;
  cpar[idx].type  = LONG_PAR;
  return H_MSG_OK;
}

Herror HctTupSetD(Htuple* t, Hlong idx, double value)
{
  void*  payload;
  Hcpar* cpar;

  if (t == NULL || HctTupEnsureIndex(t, idx) != H_MSG_OK)
    return H_MSG_FAIL;

  if (t->capacity == 0)
  {
    if (t->val.type == STRING_PAR)
      HctTupFreeString(t->val.par.s);
    else if (t->val.type == HANDLE_PAR && t->val.par.h != NULL)
      (void)HHandleClear(NULL, t->val.par.h);
    t->val.par.d = value;
    t->val.type  = DOUBLE_PAR;
    t->flags &= ~HCT_TUP_OWNED;
    t->num = 1;
    return H_MSG_OK;
  }

  if (HctTupMakeExclusive(t) != H_MSG_OK)
    return H_MSG_FAIL;

  if (t->val.type == DOUBLE_PAR)
  {
    ((double*)HctTupPayload(t))[idx] = value;
    return H_MSG_OK;
  }

  if (t->val.type == MIXED_PAR)
  {
    cpar = (Hcpar*)HctTupPayload(t);
    if (cpar[idx].type == STRING_PAR)
      HctTupFreeString(cpar[idx].par.s);
    else if (cpar[idx].type == HANDLE_PAR && cpar[idx].par.h != NULL)
      (void)HHandleClear(NULL, cpar[idx].par.h);
    cpar[idx].par.d = value;
    cpar[idx].type  = DOUBLE_PAR;
    return H_MSG_OK;
  }

  if (HctTupConvertToMixed(t) != H_MSG_OK)
    return H_MSG_FAIL;
  payload = HctTupPayload(t);
  cpar    = (Hcpar*)payload;
  if (cpar[idx].type == STRING_PAR)
    HctTupFreeString(cpar[idx].par.s);
  else if (cpar[idx].type == HANDLE_PAR && cpar[idx].par.h != NULL)
    (void)HHandleClear(NULL, cpar[idx].par.h);
  cpar[idx].par.d = value;
  cpar[idx].type  = DOUBLE_PAR;
  return H_MSG_OK;
}

Herror HctTupSetS(Htuple* t, Hlong idx, char const* value)
{
  char*  dup;
  void*  payload;
  Hcpar* cpar;

  if (t == NULL || HctTupEnsureIndex(t, idx) != H_MSG_OK)
    return H_MSG_FAIL;

  dup = HctTupDupString(value);
  if (dup == NULL)
    return H_MSG_FAIL;

  if (t->capacity == 0)
  {
    if (t->val.type == STRING_PAR)
      HctTupFreeString(t->val.par.s);
    else if (t->val.type == HANDLE_PAR && t->val.par.h != NULL)
      (void)HHandleClear(NULL, t->val.par.h);
    t->val.par.s = dup;
    t->val.type  = STRING_PAR;
    /* HctSetS: only a real allocation marks the tuple as owning memory */
    t->flags = (dup == (char*)HctTupEmptyString_) ? 0 : HCT_TUP_OWNED;
    t->num   = 1;
    return H_MSG_OK;
  }

  if (HctTupMakeExclusive(t) != H_MSG_OK)
  {
    HctTupFreeString(dup);
    return H_MSG_FAIL;
  }

  if (t->val.type == STRING_PAR)
  {
    char** slots = (char**)HctTupPayload(t);
    HctTupFreeString(slots[idx]);
    slots[idx] = dup;
    return H_MSG_OK;
  }

  if (t->val.type == MIXED_PAR)
  {
    cpar = (Hcpar*)HctTupPayload(t);
    if (cpar[idx].type == STRING_PAR)
      HctTupFreeString(cpar[idx].par.s);
    else if (cpar[idx].type == HANDLE_PAR && cpar[idx].par.h != NULL)
      (void)HHandleClear(NULL, cpar[idx].par.h);
    cpar[idx].par.s = dup;
    cpar[idx].type  = STRING_PAR;
    return H_MSG_OK;
  }

  if (HctTupConvertToMixed(t) != H_MSG_OK)
  {
    HctTupFreeString(dup);
    return H_MSG_FAIL;
  }
  payload = HctTupPayload(t);
  cpar    = (Hcpar*)payload;
  if (cpar[idx].type == STRING_PAR)
    HctTupFreeString(cpar[idx].par.s);
  else if (cpar[idx].type == HANDLE_PAR && cpar[idx].par.h != NULL)
    (void)HHandleClear(NULL, cpar[idx].par.h);
  cpar[idx].par.s = dup;
  cpar[idx].type  = STRING_PAR;
  return H_MSG_OK;
}

/* Allocate an empty string buffer of len characters (F_init_s_len). */
Herror HctTupSetSLen(Htuple* t, Hlong idx, Hlong len)
{
  char*  buf;
  Hcpar* cpar;

  if (t == NULL || len < 0 || HctTupEnsureIndex(t, idx) != H_MSG_OK)
    return H_MSG_FAIL;

  /* the buffer becomes a tuple element, so it has to come from the same
     allocator HctTupFreeString releases it to */
  buf = (char*)HctTupHxAlloc((size_t)len + 1);
  if (buf == NULL)
    return H_MSG_FAIL;
  memset(buf, 0, (size_t)len + 1);

  if (t->capacity == 0)
  {
    if (t->val.type == STRING_PAR)
      HctTupFreeString(t->val.par.s);
    else if (t->val.type == HANDLE_PAR && t->val.par.h != NULL)
      (void)HHandleClear(NULL, t->val.par.h);
    t->val.par.s = buf;
    t->val.type  = STRING_PAR;
    t->flags |= HCT_TUP_OWNED;
    t->num = 1;
    return H_MSG_OK;
  }

  if (HctTupMakeExclusive(t) != H_MSG_OK)
  {
    HctTupHxFree(buf);
    return H_MSG_FAIL;
  }

  if (t->val.type == STRING_PAR)
  {
    char** slots = (char**)HctTupPayload(t);
    HctTupFreeString(slots[idx]);
    slots[idx] = buf;
    return H_MSG_OK;
  }

  if (t->val.type == MIXED_PAR)
  {
    cpar = (Hcpar*)HctTupPayload(t);
    if (cpar[idx].type == STRING_PAR)
      HctTupFreeString(cpar[idx].par.s);
    else if (cpar[idx].type == HANDLE_PAR && cpar[idx].par.h != NULL)
      (void)HHandleClear(NULL, cpar[idx].par.h);
    cpar[idx].par.s = buf;
    cpar[idx].type  = STRING_PAR;
    return H_MSG_OK;
  }

  if (HctTupConvertToMixed(t) != H_MSG_OK)
  {
    HctTupHxFree(buf);
    return H_MSG_FAIL;
  }
  cpar = (Hcpar*)HctTupPayload(t);
  if (cpar[idx].type == STRING_PAR)
    HctTupFreeString(cpar[idx].par.s);
  else if (cpar[idx].type == HANDLE_PAR && cpar[idx].par.h != NULL)
    (void)HHandleClear(NULL, cpar[idx].par.h);
  cpar[idx].par.s = buf;
  cpar[idx].type  = STRING_PAR;
  return H_MSG_OK;
}

Herror HctTupSetH(Htuple* t, Hlong idx, Hphandle value)
{
  Hcpar* cpar;

  if (t == NULL || HctTupEnsureIndex(t, idx) != H_MSG_OK)
    return H_MSG_FAIL;

  if (t->capacity == 0)
  {
    if (t->val.type == HANDLE_PAR && t->val.par.h == value)
      return H_MSG_OK;
    if (t->val.type == STRING_PAR)
      HctTupFreeString(t->val.par.s);
    else if (t->val.type == HANDLE_PAR && t->val.par.h != NULL)
      (void)HHandleClear(NULL, t->val.par.h);
    t->val.par.h = HHandleCopy(value);
    t->val.type  = HANDLE_PAR;
    t->flags     = HCT_TUP_OWNED;
    t->num = 1;
    return H_MSG_OK;
  }

  if (idx < t->num)
  {
    if (t->val.type == HANDLE_PAR &&
        ((Hphandle const*)HctTupPayload(t))[idx] == value)
      return H_MSG_OK;
    if (t->val.type == MIXED_PAR)
    {
      cpar = (Hcpar*)HctTupPayload(t);
      if (cpar[idx].type == HANDLE_PAR && cpar[idx].par.h == value)
        return H_MSG_OK;
    }
  }

  if (HctTupMakeExclusive(t) != H_MSG_OK)
    return H_MSG_FAIL;

  if (t->val.type == HANDLE_PAR)
  {
    Hphandle* slots = (Hphandle*)HctTupPayload(t);
    if (slots[idx] != NULL)
      (void)HHandleClear(NULL, slots[idx]);
    slots[idx] = HHandleCopy(value);
    return H_MSG_OK;
  }

  if (t->val.type == MIXED_PAR)
  {
    cpar = (Hcpar*)HctTupPayload(t);
    if (cpar[idx].type == STRING_PAR)
      HctTupFreeString(cpar[idx].par.s);
    else if (cpar[idx].type == HANDLE_PAR && cpar[idx].par.h != NULL)
      (void)HHandleClear(NULL, cpar[idx].par.h);
    cpar[idx].par.h = HHandleCopy(value);
    cpar[idx].type  = HANDLE_PAR;
    return H_MSG_OK;
  }

  if (HctTupConvertToMixed(t) != H_MSG_OK)
    return H_MSG_FAIL;
  cpar = (Hcpar*)HctTupPayload(t);
  if (cpar[idx].type == STRING_PAR)
    HctTupFreeString(cpar[idx].par.s);
  else if (cpar[idx].type == HANDLE_PAR && cpar[idx].par.h != NULL)
    (void)HHandleClear(NULL, cpar[idx].par.h);
  cpar[idx].par.h = HHandleCopy(value);
  cpar[idx].type  = HANDLE_PAR;
  return H_MSG_OK;
}
/* ------------------------------------------------------------------------- */
/* getters                                                                   */
/* ------------------------------------------------------------------------- */

int HctTupGetType(Htuple const* t, Hlong idx)
{
  if (t == NULL || idx < 0 || idx >= t->num)
    return UNDEF_PAR;
  if (t->capacity == 0)
    return t->val.type;
  if (t->val.type == MIXED_PAR)
    return ((Hcpar const*)HctTupPayload(t))[idx].type;
  return t->val.type;
}

Hlong HctTupGetL(Htuple const* t, Hlong idx)
{
  if (t == NULL || idx < 0 || idx >= t->num)
    return 0;
  if (t->capacity == 0)
  {
    switch (t->val.type)
    {
    case LONG_PAR:
      return t->val.par.l;
    case DOUBLE_PAR:
      return (Hlong)llround(t->val.par.d);
    default:
      return 0;
    }
  }
  if (t->val.type == MIXED_PAR)
  {
    Hcpar const* p = (Hcpar const*)HctTupPayload(t);
    switch (p[idx].type)
    {
    case LONG_PAR:
      return p[idx].par.l;
    case DOUBLE_PAR:
      return (Hlong)llround(p[idx].par.d);
    default:
      return 0;
    }
  }
  switch (t->val.type)
  {
  case LONG_PAR:
    return ((INT4_8 const*)HctTupPayload(t))[idx];
  case DOUBLE_PAR:
    return (Hlong)llround(((double const*)HctTupPayload(t))[idx]);
  default:
    return 0;
  }
}

double HctTupGetD(Htuple const* t, Hlong idx)
{
  if (t == NULL || idx < 0 || idx >= t->num)
    return 0.0;
  if (t->capacity == 0)
  {
    switch (t->val.type)
    {
    case LONG_PAR:
      return (double)t->val.par.l;
    case DOUBLE_PAR:
      return t->val.par.d;
    default:
      return 0.0;
    }
  }
  if (t->val.type == MIXED_PAR)
  {
    Hcpar const* p = (Hcpar const*)HctTupPayload(t);
    switch (p[idx].type)
    {
    case LONG_PAR:
      return (double)p[idx].par.l;
    case DOUBLE_PAR:
      return p[idx].par.d;
    default:
      return 0.0;
    }
  }
  switch (t->val.type)
  {
  case LONG_PAR:
    return (double)((INT4_8 const*)HctTupPayload(t))[idx];
  case DOUBLE_PAR:
    return ((double const*)HctTupPayload(t))[idx];
  default:
    return 0.0;
  }
}

char const* HctTupGetS(Htuple const* t, Hlong idx)
{
  char const* s = NULL;

  if (t == NULL || idx < 0 || idx >= t->num)
    return HctTupEmptyString_;

  if (t->capacity == 0)
  {
    if (t->val.type == STRING_PAR)
      s = t->val.par.s;
  }
  else if (t->val.type == MIXED_PAR)
  {
    Hcpar const* p = (Hcpar const*)HctTupPayload(t);
    if (p[idx].type == STRING_PAR)
      s = p[idx].par.s;
  }
  else if (t->val.type == STRING_PAR)
  {
    s = ((char const* const*)HctTupPayload(t))[idx];
  }

  return (s == NULL) ? HctTupEmptyString_ : s;
}

Hphandle HctTupGetH(Htuple const* t, Hlong idx)
{
  if (t == NULL || idx < 0 || idx >= t->num)
    return NULL;
  if (t->capacity == 0)
    return (t->val.type == HANDLE_PAR) ? t->val.par.h : NULL;
  if (t->val.type == MIXED_PAR)
  {
    Hcpar const* p = (Hcpar const*)HctTupPayload(t);
    return (p[idx].type == HANDLE_PAR) ? p[idx].par.h : NULL;
  }
  if (t->val.type == HANDLE_PAR)
    return ((Hphandle const*)HctTupPayload(t))[idx];
  return NULL;
}

/* ------------------------------------------------------------------------- */
/* interface string encoding                                                 */
/* ------------------------------------------------------------------------- */

/* The shipped HALCON/C interface runs in UTF-8 mode by default on Windows
   (probe: IsHcInterfaceStringEncodingUtf8() == 1). Internal storage is
   always UTF-8, so local8bit <-> UTF-8 conversion only happens when the
   application explicitly switches the interface encoding off. */
static int HctTupInterfaceUtf8_ = 1;

static char* HctTupAnsiToUtf8(char const* s)
{
  int   n;
  wchar_t* w;
  char* out;

  if (s == NULL)
    return HctTupDupString(HctTupEmptyString_);
  n = MultiByteToWideChar(CP_ACP, 0, s, -1, NULL, 0);
  if (n <= 0)
    return NULL;
  w = (wchar_t*)malloc((size_t)n * sizeof(wchar_t));
  if (w == NULL)
    return NULL;
  MultiByteToWideChar(CP_ACP, 0, s, -1, w, n);
  n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
  out = (n > 0) ? (char*)malloc((size_t)n) : NULL;
  if (out != NULL)
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out, n, NULL, NULL);
  free(w);
  return out;
}

static char* HctTupUtf8ToAnsi(char const* s)
{
  int   n;
  wchar_t* w;
  char* out;

  if (s == NULL)
    return HctTupDupString(HctTupEmptyString_);
  n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
  if (n <= 0)
    return NULL;
  w = (wchar_t*)malloc((size_t)n * sizeof(wchar_t));
  if (w == NULL)
    return NULL;
  MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
  n = WideCharToMultiByte(CP_ACP, 0, w, -1, NULL, 0, NULL, NULL);
  out = (n > 0) ? (char*)malloc((size_t)n) : NULL;
  if (out != NULL)
    WideCharToMultiByte(CP_ACP, 0, w, -1, out, n, NULL, NULL);
  free(w);
  return out;
}

static char* HctTupWcsToUtf8(wchar_t const* s)
{
  int   n;
  char* out;

  if (s == NULL)
    return HctTupDupString(HctTupEmptyString_);
  n = WideCharToMultiByte(CP_UTF8, 0, s, -1, NULL, 0, NULL, NULL);
  if (n <= 0)
    return NULL;
  out = (char*)malloc((size_t)n);
  if (out == NULL)
    return NULL;
  WideCharToMultiByte(CP_UTF8, 0, s, -1, out, n, NULL, NULL);
  return out;
}

static wchar_t* HctTupUtf8ToWcs(char const* s)
{
  int      n;
  wchar_t* out;

  if (s == NULL)
    s = HctTupEmptyString_;
  n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
  if (n <= 0)
    return NULL;
  out = (wchar_t*)malloc((size_t)n * sizeof(wchar_t));
  if (out == NULL)
    return NULL;
  MultiByteToWideChar(CP_UTF8, 0, s, -1, out, n);
  return out;
}

void SetHcInterfaceStringEncodingIsUtf8(int is_utf8)
{
  HctTupInterfaceUtf8_ = is_utf8 ? 1 : 0;
}

int IsHcInterfaceStringEncodingUtf8(void)
{
  return HctTupInterfaceUtf8_;
}

/* ------------------------------------------------------------------------- */
/* F* entry points: unchecked, errors are dropped (as shipped)               */
/* ------------------------------------------------------------------------- */

void F_create_tuple(Htuple* t, Hlong len)
{
  HctTupCreate(t, len, UNDEF_PAR);
}

void F_create_tuple_type(Htuple* t, Hlong len, int type)
{
  HctTupCreate(t, len, (type > MAX_TUPLE_TYPE) ? MIXED_PAR : type);
}

void F_create_tuple_i(Htuple* t, Hlong value)
{
  if (t == NULL)
    return;
  HctTupCreate(t, 1, LONG_PAR);
  t->val.par.l = value;
  t->val.type  = LONG_PAR;
  t->flags     = 0;
}

void F_create_tuple_d(Htuple* t, double value)
{
  if (t == NULL)
    return;
  HctTupCreate(t, 1, DOUBLE_PAR);
  t->val.par.d = value;
  t->val.type  = DOUBLE_PAR;
  t->flags     = 0;
}

void F_create_tuple_s(Htuple* t, char const* value)
{
  char* dup;
  if (t == NULL)
    return;
  dup = HctTupDupString(value);
  HctTupCreate(t, 1, STRING_PAR);
  t->val.par.s = dup;
  t->val.type  = STRING_PAR;
  t->num       = 1;
  t->flags     = HCT_TUP_OWNED;
}

void F_create_tuple_s_from_utf8(Htuple* t, char const* value)
{
  F_create_tuple_s(t, value);
}

void F_create_tuple_s_from_local8bit(Htuple* t, char const* value)
{
  char* conv = HctTupInterfaceUtf8_ ? HctTupDupString(value) : HctTupAnsiToUtf8(value);
  if (t == NULL)
  {
    free(conv);
    return;
  }
  HctTupCreate(t, 1, STRING_PAR);
  t->val.par.s = conv;
  t->val.type  = STRING_PAR;
  t->num       = 1;
  t->flags     = HCT_TUP_OWNED;
}

void F_create_tuple_s_from_wcs(Htuple* t, wchar_t const* value)
{
  char* conv = HctTupWcsToUtf8(value);
  if (t == NULL)
  {
    free(conv);
    return;
  }
  HctTupCreate(t, 1, STRING_PAR);
  t->val.par.s = conv;
  t->val.type  = STRING_PAR;
  t->num       = 1;
  t->flags     = HCT_TUP_OWNED;
}

void F_create_tuple_h(Htuple* t, Hphandle value)
{
  if (t == NULL)
    return;
  HctTupCreate(t, 1, HANDLE_PAR);
  t->val.par.h = HHandleCopy(value);
  t->val.type  = HANDLE_PAR;
  t->num       = 1;
  t->flags     = HCT_TUP_OWNED;
}

void F_copy_tuple(Htuple const* in, Htuple* out)
{
  HctTupCopy(in, out);
}

void F_attach_tuple(Htuple* src, Htuple* dst)
{
  HctTupAttach(src, dst);
}

void F_resize_tuple(Htuple* t, Hlong len)
{
  HctTupResize(t, len);
}

/* The shipped body is fourteen instructions: repair the self reference of an
   empty tuple, then hand the whole thing to halcon's HctFreeArray
   (@0x69c0).  All releasing -- element strings, handles and the element block
   itself -- happens inside halcon, against the allocator that produced the
   block.

   Doing it here instead is what took hdevelop down on top of the shipped
   halcon: an empty string comes back from CLIStoreOCTEnc as a pointer into
   halcon's read-only data (s_default), and every tuple element that halconc
   had not allocated itself was handed to HXFreeGeneral as if it were a heap
   block.  HctFreeArray knows the difference; this file cannot. */
void F_destroy_tuple(Htuple* t)
{
  if (t == NULL)
    return;
  if (t->capacity == 0)
    t->elem.l = (INT4_8*)(void*)t;
  /* Releases strings, handle references and the element block. In this tree a
     tuple placed into a control tuple owns one handle reference per handle
     element (unlike the shipped runtime, which keeps handles there as plain
     values), so handing the array back to HctFreeArray is what keeps the
     handle table balanced -- the memory stress test goes linear without it.
     HctFreeArrayKeepHandles exists for callers that carry borrowed handles. */
  HctFreeArray(HTSProcHandle(), (void*)t);
}

void F_set_i(Htuple* t, Hlong value, Hlong idx)
{
  HctTupSetL(t, idx, value);
}

void F_set_d(Htuple* t, double value, Hlong idx)
{
  HctTupSetD(t, idx, value);
}

void F_set_s(Htuple* t, char const* value, Hlong idx)
{
  if (HctTupInterfaceUtf8_)
  {
    HctTupSetS(t, idx, value);
  }
  else
  {
    char* conv = HctTupAnsiToUtf8(value);
    HctTupSetS(t, idx, conv);
    free(conv);
  }
}

void F_set_s_from_utf8(Htuple* t, char const* value, Hlong idx)
{
  HctTupSetS(t, idx, value);
}

void F_set_s_from_local8bit(Htuple* t, char const* value, Hlong idx)
{
  if (HctTupInterfaceUtf8_)
  {
    HctTupSetS(t, idx, value);
  }
  else
  {
    char* conv = HctTupAnsiToUtf8(value);
    HctTupSetS(t, idx, conv);
    free(conv);
  }
}

void F_set_s_from_wcs(Htuple* t, wchar_t const* value, Hlong idx)
{
  char* conv = HctTupWcsToUtf8(value);
  HctTupSetS(t, idx, conv);
  free(conv);
}

void F_set_h(Htuple* t, Hphandle value, Hlong idx)
{
  HctTupSetH(t, idx, value);
}

/* init_* shares the implementation of set_* (same address in the shipped DLL) */
void F_init_i(Htuple* t, Hlong value, Hlong idx)
{
  HctTupSetL(t, idx, value);
}

void F_init_d(Htuple* t, double value, Hlong idx)
{
  HctTupSetD(t, idx, value);
}

void F_init_s(Htuple* t, char const* value, Hlong idx)
{
  F_set_s(t, value, idx);
}

void F_init_s_from_utf8(Htuple* t, char const* value, Hlong idx)
{
  F_set_s_from_utf8(t, value, idx);
}

void F_init_s_from_local8bit(Htuple* t, char const* value, Hlong idx)
{
  F_set_s_from_local8bit(t, value, idx);
}

void F_init_s_from_wcs(Htuple* t, wchar_t const* value, Hlong idx)
{
  F_set_s_from_wcs(t, value, idx);
}

void F_init_s_len(Htuple* t, Hlong len, Hlong idx)
{
  HctTupSetSLen(t, idx, len);
}

void F_init_h(Htuple* t, Hphandle value, Hlong idx)
{
  HctTupSetH(t, idx, value);
}

void F_reuse_tuple_i(Htuple* t, Hlong value)
{
  if (t == NULL)
    return;
  HctTupFree(t);
  t->val.par.l = value;
  t->val.type  = LONG_PAR;
  t->num       = 1;
}

void F_reuse_tuple_d(Htuple* t, double value)
{
  if (t == NULL)
    return;
  HctTupFree(t);
  t->val.par.d = value;
  t->val.type  = DOUBLE_PAR;
  t->num       = 1;
}

void F_reuse_tuple_s(Htuple* t, char const* value)
{
  char* dup;
  if (t == NULL)
    return;
  dup = HctTupDupString(value);
  HctTupFree(t);
  t->val.par.s = dup;
  t->val.type  = STRING_PAR;
  t->num       = 1;
  t->flags     = HCT_TUP_OWNED;
}

void F_reuse_tuple_s_from_utf8(Htuple* t, char const* value)
{
  F_reuse_tuple_s(t, value);
}

void F_reuse_tuple_s_from_local8bit(Htuple* t, char const* value)
{
  char* conv = HctTupInterfaceUtf8_ ? HctTupDupString(value) : HctTupAnsiToUtf8(value);
  if (t == NULL)
  {
    free(conv);
    return;
  }
  HctTupFree(t);
  t->val.par.s = conv;
  t->val.type  = STRING_PAR;
  t->num       = 1;
  t->flags     = HCT_TUP_OWNED;
}

void F_reuse_tuple_s_from_wcs(Htuple* t, wchar_t const* value)
{
  char* conv = HctTupWcsToUtf8(value);
  if (t == NULL)
  {
    free(conv);
    return;
  }
  HctTupFree(t);
  t->val.par.s = conv;
  t->val.type  = STRING_PAR;
  t->num       = 1;
  t->flags     = HCT_TUP_OWNED;
}

void F_reuse_tuple_h(Htuple* t, Hphandle value)
{
  if (t == NULL)
    return;
  HctTupFree(t);
  t->val.par.h = HHandleCopy(value);
  t->val.type  = HANDLE_PAR;
  t->num       = 1;
  t->flags     = HCT_TUP_OWNED;
}

Hlong F_get_i(Htuple const* t, Hlong idx)
{
  return HctTupGetL(t, idx);
}

double F_get_d(Htuple const* t, Hlong idx)
{
  return HctTupGetD(t, idx);
}

char const* F_get_s(Htuple const* t, Hlong idx)
{
  return HctTupGetS(t, idx);
}

Hphandle F_get_h(Htuple const* t, Hlong idx)
{
  return HctTupGetH(t, idx);
}

Hlong F_get_s_to_utf8(char* dest, Hlong dest_size, Htuple const* t, Hlong i)
{
  char const* s = HctTupGetS(t, i);
  size_t      n = strlen(s);
  if (dest != NULL && dest_size > 0)
  {
    if ((size_t)dest_size > n)
    {
      memcpy(dest, s, n + 1);
    }
    else
    {
      memcpy(dest, s, (size_t)dest_size);
      dest[dest_size - 1] = 0;
    }
  }
  return (Hlong)n;
}

Hlong F_get_s_to_local8bit(char* dest, Hlong dest_size, Htuple const* t, Hlong i)
{
  char const* s = HctTupGetS(t, i);
  char*       conv;
  size_t      n;

  if (HctTupInterfaceUtf8_)
  {
    conv = (char*)s;
    n    = strlen(conv);
    if (dest != NULL && dest_size > 0)
    {
      if ((size_t)dest_size > n)
      {
        memcpy(dest, conv, n + 1);
      }
      else
      {
        memcpy(dest, conv, (size_t)dest_size);
        dest[dest_size - 1] = 0;
      }
    }
    return (Hlong)n;
  }

  conv = HctTupUtf8ToAnsi(s);
  if (conv == NULL)
    return 0;
  n = strlen(conv);
  if (dest != NULL && dest_size > 0)
  {
    if ((size_t)dest_size > n)
    {
      memcpy(dest, conv, n + 1);
    }
    else
    {
      memcpy(dest, conv, (size_t)dest_size);
      dest[dest_size - 1] = 0;
    }
  }
  free(conv);
  return (Hlong)n;
}

Hlong F_get_s_to_wcs(wchar_t* dest, Hlong dest_size, Htuple const* t, Hlong i)
{
  char const* s = HctTupGetS(t, i);
  wchar_t*    w  = HctTupUtf8ToWcs(s);
  Hlong       n;

  if (w == NULL)
    return 0;
  n = (Hlong)wcslen(w);
  if (dest != NULL && dest_size > 0)
  {
    if ((size_t)dest_size > (size_t)n)
    {
      memcpy(dest, w, ((size_t)n + 1) * sizeof(wchar_t));
    }
    else
    {
      memcpy(dest, w, (size_t)dest_size * sizeof(wchar_t));
      dest[dest_size - 1] = 0;
    }
  }
  free(w);
  return n;
}
/* ------------------------------------------------------------------------- */
/* M* entry points: checked front end used by the published macros           */
/* ------------------------------------------------------------------------- */

static void HctTupFatal(char const* file, int line, char const* fmt, ...)
{
  char    msg[1024];
  va_list ap;

  va_start(ap, fmt);
  vsnprintf(msg, sizeof msg, fmt, ap);
  va_end(ap);

  if (file == NULL || *file == '\0')
    fprintf(stderr, "Fatal error in Halcon/C: %s\n", msg);
  else
    fprintf(stderr, "Fatal error in Halcon/C: %s\nfile =  %s, line = %d\n", msg, file, line);
  fflush(stderr);
  exit(1);
}

void Mcreate_tuple(Htuple* t, Hlong l, char const* file, int line)
{
  if (l < 0)
    HctTupFatal(file, line, "wrong tuple length in create_tuple; current=%I64d", l);
  if (t == NULL)
    HctTupFatal(file, line, "tuple is NULL pointer in create_tuple");
  if (HctTupCreate(t, l, UNDEF_PAR) != H_MSG_OK)
    HctTupFatal(file, line, "create_tuple failed");
}

void Mcreate_tuple_type(Htuple* t, Hlong l, int type, char const* file, int line)
{
  if (l < 0)
    HctTupFatal(file, line, "wrong tuple length in create_tuple; current=%I64d", l);
  if (t == NULL)
    HctTupFatal(file, line, "tuple is NULL pointer in create_tuple");
  if (type > MAX_TUPLE_TYPE)
    type = MIXED_PAR;
  if (HctTupCreate(t, l, type) != H_MSG_OK)
    HctTupFatal(file, line, "create_tuple failed");
}

void Mcreate_tuple_i(Htuple* t, Hlong value, char const* file, int line)
{
  if (t == NULL)
    HctTupFatal(file, line, "tuple is NULL pointer in create_tuple_i");
  F_create_tuple_i(t, value);
}

void Mcreate_tuple_d(Htuple* t, double value, char const* file, int line)
{
  if (t == NULL)
    HctTupFatal(file, line, "tuple is NULL pointer in create_tuple_d");
  F_create_tuple_d(t, value);
}

void Mcreate_tuple_s(Htuple* t, char const* value, char const* file, int line)
{
  if (t == NULL)
    HctTupFatal(file, line, "tuple is NULL pointer in create_tuple_s");
  if (value == NULL)
    value = HctTupEmptyString_;
  F_create_tuple_s(t, value);
}

void Mcreate_tuple_s_from_utf8(Htuple* t, char const* value, char const* file, int line)
{
  if (t == NULL)
    HctTupFatal(file, line, "tuple is NULL pointer in create_tuple_s");
  F_create_tuple_s_from_utf8(t, value);
}

void Mcreate_tuple_s_from_local8bit(Htuple* t, char const* value, char const* file, int line)
{
  if (t == NULL)
    HctTupFatal(file, line, "tuple is NULL pointer in create_tuple_s");
  F_create_tuple_s_from_local8bit(t, value);
}

void Mcreate_tuple_s_from_wcs(Htuple* t, wchar_t const* value, char const* file, int line)
{
  if (t == NULL)
    HctTupFatal(file, line, "tuple is NULL pointer in create_tuple_s");
  F_create_tuple_s_from_wcs(t, value);
}

void Mcreate_tuple_h(Htuple* t, Hphandle value, char const* file, int line)
{
  if (t == NULL)
    HctTupFatal(file, line, "tuple is NULL pointer in create_tuple_h");
  F_create_tuple_h(t, value);
}

void Mcopy_tuple(Htuple const* input, Htuple* output, char const* file, int line)
{
  if (input == NULL || input->num < 0)
    HctTupFatal(file, line, "wrong tuple length in copy_tuple; current=%I64d",
                input != NULL ? input->num : 0);
  if (output == NULL)
    HctTupFatal(file, line, "tuple is NULL pointer in copy_tuple");
  if (HctTupCopy(input, output) != H_MSG_OK)
    HctTupFatal(file, line, "Copying of a tuple failed");
}

void Mattach_tuple(Htuple* src, Htuple* dest, char const* file, int line)
{
  if (src == NULL || src->num < 0)
    HctTupFatal(file, line, "wrong length of src tuple in attach_tuple; current=%I64d",
                src != NULL ? src->num : 0);
  if (dest == NULL)
    HctTupFatal(file, line, "dest tuple is NULL pointer in attach_tuple");
  HctTupAttach(src, dest);
}

void Mresize_tuple(Htuple* t, Hlong len, char const* file, int line)
{
  if (t == NULL || t->num < 0)
    HctTupFatal(file, line, "wrong tuple length in resize_tuple; current=%I64d",
                t != NULL ? t->num : 0);
  if (len < 0)
    HctTupFatal(file, line, "wrong parameter new_length in resize_tuple: %I64d", len);
  if (HctTupResize(t, len) != H_MSG_OK)
    HctTupFatal(file, line, "Resizing of a tuple failed");
}

void Mdestroy_tuple(Htuple* t, char const* file, int line)
{
  if (t == NULL || t->num < 0)
    HctTupFatal(file, line, "wrong tuple length in destroy_tuple; current=%I64d",
                t != NULL ? t->num : 0);
  HctTupFree(t);
}

Hlong Mlength_tuple(Htuple const* t, char const* file, int line)
{
  if (t == NULL || t->num < 0)
    HctTupFatal(file, line, "wrong tuple length in length_tuple; current=%I64d",
                t != NULL ? t->num : 0);
  return t->num;
}

void Mset_i(Htuple* t, Hlong v, Hlong i, char const* file, int line)
{
  if (t == NULL || i < 0 || HctTupSetL(t, i, v) != H_MSG_OK)
    HctTupFatal(file, line, "set_i failed with error #%d; length=%I64d,index=%I64d", H_MSG_FAIL,
                t != NULL ? t->capacity : 0, i);
}

void Mset_d(Htuple* t, double v, Hlong i, char const* file, int line)
{
  if (t == NULL || i < 0 || HctTupSetD(t, i, v) != H_MSG_OK)
    HctTupFatal(file, line, "set_d failed with error #%d; length=%I64d,index=%I64d", H_MSG_FAIL,
                t != NULL ? t->capacity : 0, i);
}

void Mset_s(Htuple* t, char const* v, Hlong i, const char* file, int line)
{
  if (t == NULL || i < 0)
    HctTupFatal(file, line, "wrong index for tuple (set_s); length=%I64d,index=%I64d",
                t != NULL ? t->capacity : 0, i);
  if (HctTupInterfaceUtf8_)
  {
    if (HctTupSetS(t, i, v) != H_MSG_OK)
      HctTupFatal(file, line, "set_s failed with error #%d; length=%I64d, index=%I64d", H_MSG_FAIL,
                  t->capacity, i);
  }
  else
  {
    char* conv = HctTupAnsiToUtf8(v);
    Herror r = HctTupSetS(t, i, conv);
    free(conv);
    if (r != H_MSG_OK)
      HctTupFatal(file, line, "set_s failed with error #%d; length=%I64d, index=%I64d", r,
                  t->capacity, i);
  }
}

void Mset_s_from_utf8(Htuple* t, char const* v, Hlong i, const char* file, int line)
{
  if (t == NULL || i < 0 || HctTupSetS(t, i, v) != H_MSG_OK)
    HctTupFatal(file, line, "set_s_from_utf8 failed with error #%d; length=%I64d, index=%I64d",
                H_MSG_FAIL, t != NULL ? t->capacity : 0, i);
}

void Mset_s_from_local8bit(Htuple* t, char const* v, Hlong i, const char* file, int line)
{
  if (t == NULL || i < 0)
    HctTupFatal(file, line, "set_s_from_local8bit failed with error #%d; length=%I64d, index=%I64d",
                H_MSG_FAIL, 0, i);
  {
    char*  conv = HctTupInterfaceUtf8_ ? HctTupDupString(v) : HctTupAnsiToUtf8(v);
    Herror r    = HctTupSetS(t, i, conv);
    free(conv);
    if (r != H_MSG_OK)
      HctTupFatal(file, line,
                  "set_s_from_local8bit failed with error #%d; length=%I64d, index=%I64d", r,
                  t->capacity, i);
  }
}

void Mset_s_from_wcs(Htuple* t, wchar_t const* v, Hlong i, const char* file, int line)
{
  char*  conv;
  Herror r;
  if (t == NULL || i < 0)
    HctTupFatal(file, line, "set_s_from_wcs failed with error #%d; length=%I64d, index=%I64d",
                H_MSG_FAIL, 0, i);
  conv = HctTupWcsToUtf8(v);
  r    = HctTupSetS(t, i, conv);
  free(conv);
  if (r != H_MSG_OK)
    HctTupFatal(file, line, "set_s_from_wcs failed with error #%d; length=%I64d, index=%I64d", r,
                t->capacity, i);
}

void Mset_s_len(Htuple* t, Hlong len, Hlong i, char const* file, int line)
{
  if (t == NULL || i < 0)
    HctTupFatal(file, line, "internal error: idx < 0 in set_s");
  if (i >= t->num)
    HctTupFatal(file, line, "wrong index for tuple (set_s); length=%I64d,index=%I64d", t->capacity,
                i);
  if (HctTupSetSLen(t, i, len) != H_MSG_OK)
    HctTupFatal(file, line, "Internal error %u in set_s_len", (unsigned)H_MSG_FAIL);
}

void Mset_h(Htuple* t, Hphandle v, Hlong i, const char* file, int line)
{
  if (t == NULL || i < 0 || HctTupSetH(t, i, v) != H_MSG_OK)
    HctTupFatal(file, line, "set_h failed with error #%d; length=%I64d,index=%I64d", H_MSG_FAIL,
                t != NULL ? t->capacity : 0, i);
}

Hlong Mget_i(Htuple const* t, Hlong i, char const* file, int line)
{
  if (t == NULL)
    HctTupFatal(file, line, "internal error: idx < 0 in get_i");
  if (i < 0)
    HctTupFatal(file, line, "internal error: idx < 0 in get_i");
  if (i >= t->num)
    HctTupFatal(file, line, "wrong index for tuple (get_i); length=%I64d,index=%I64d", t->num, i);
  {
    int ty = HctTupGetType(t, i);
    if (ty != LONG_PAR && ty != DOUBLE_PAR)
      HctTupFatal(file, line, "wrong type in get_i ");
  }
  return HctTupGetL(t, i);
}

double Mget_d(Htuple const* t, Hlong i, char const* file, int line)
{
  if (t == NULL)
    HctTupFatal(file, line, "internal error: idx < 0 in get_d");
  if (i < 0)
    HctTupFatal(file, line, "internal error: idx < 0 in get_d");
  if (i >= t->num)
    HctTupFatal(file, line, "wrong index for tuple (get_d); length=%I64d,index=%I64d", t->num, i);
  {
    int ty = HctTupGetType(t, i);
    if (ty != LONG_PAR && ty != DOUBLE_PAR)
      HctTupFatal(file, line, "wrong type in get_d");
  }
  return HctTupGetD(t, i);
}

char const* Mget_s(Htuple const* t, Hlong i, char const* file, int line)
{
  if (t == NULL)
    HctTupFatal(file, line, "internal error: idx < 0 in get_s");
  if (i < 0)
    HctTupFatal(file, line, "internal error: idx < 0 in get_s");
  if (i >= t->num)
    HctTupFatal(file, line, "wrong index for tuple (get_s); length=%I64d,index=%I64d", t->num, i);
  if (HctTupGetType(t, i) != STRING_PAR)
    HctTupFatal(file, line, "wrong type in get_s");
  return HctTupGetS(t, i);
}

Hlong Mget_s_to_utf8(char* dest, Hlong dest_size, Htuple const* t, Hlong i, char const* file,
                     int line)
{
  if (t == NULL || i < 0 || i >= t->num)
    HctTupFatal(file, line, "wrong index for tuple (get_s); length=%I64d,index=%I64d",
                t != NULL ? t->num : 0, i);
  if (HctTupGetType(t, i) != STRING_PAR)
    HctTupFatal(file, line, "wrong type in get_s");
  return F_get_s_to_utf8(dest, dest_size, t, i);
}

Hlong Mget_s_to_local8bit(char* dest, Hlong dest_size, Htuple const* t, Hlong i, char const* file,
                          int line)
{
  if (t == NULL || i < 0 || i >= t->num)
    HctTupFatal(file, line, "wrong index for tuple (get_s); length=%I64d,index=%I64d",
                t != NULL ? t->num : 0, i);
  if (HctTupGetType(t, i) != STRING_PAR)
    HctTupFatal(file, line, "wrong type in get_s");
  return F_get_s_to_local8bit(dest, dest_size, t, i);
}

Hlong Mget_s_to_wcs(wchar_t* dest, Hlong dest_size, Htuple const* t, Hlong i, char const* file,
                    int line)
{
  if (t == NULL || i < 0 || i >= t->num)
    HctTupFatal(file, line, "wrong index for tuple (get_s); length=%I64d,index=%I64d",
                t != NULL ? t->num : 0, i);
  if (HctTupGetType(t, i) != STRING_PAR)
    HctTupFatal(file, line, "wrong type in get_s");
  return F_get_s_to_wcs(dest, dest_size, t, i);
}

Hphandle Mget_h(Htuple const* t, Hlong i, char const* file, int line)
{
  if (t == NULL)
    HctTupFatal(file, line, "internal error: idx < 0 in get_h");
  if (i < 0)
    HctTupFatal(file, line, "internal error: idx < 0 in get_h");
  if (i >= t->num)
    HctTupFatal(file, line, "wrong index for tuple (get_h); length=%I64d,index=%I64d", t->num, i);
  if (HctTupGetType(t, i) != HANDLE_PAR)
    HctTupFatal(file, line, "wrong type in get_h");
  return HctTupGetH(t, i);
}

int Mget_type(Htuple const* t, Hlong i, char const* file, int line)
{
  if (t == NULL)
    HctTupFatal(file, line, "internal error: idx < 0 in get_type");
  if (i < 0)
    HctTupFatal(file, line, "internal error: idx < 0 in get_type");
  if (i >= t->num)
    HctTupFatal(file, line, "wrong index for tuple (get_type); length=%I64d,index=%I64d", t->num,
                i);
  return HctTupGetType(t, i);
}

void Mreuse_tuple_i(Htuple* t, Hlong value, char const* file, int line)
{
  if (t == NULL)
    HctTupFatal(file, line, "Clearing element array failed in reuse_tuple_i");
  F_reuse_tuple_i(t, value);
}

void Mreuse_tuple_d(Htuple* t, double value, char const* file, int line)
{
  if (t == NULL)
    HctTupFatal(file, line, "Clearing element array failed in reuse_tuple_d");
  F_reuse_tuple_d(t, value);
}

void Mreuse_tuple_s(Htuple* t, char const* value, char const* file, int line)
{
  if (t == NULL)
    HctTupFatal(file, line, "Clearing element array failed in Mreuse_tuple_s");
  if (value == NULL)
    value = HctTupEmptyString_;
  F_reuse_tuple_s(t, value);
}

void Mreuse_tuple_s_from_utf8(Htuple* t, char const* value, char const* file, int line)
{
  if (t == NULL)
    HctTupFatal(file, line, "Clearing element array failed in Mreuse_tuple_s");
  F_reuse_tuple_s_from_utf8(t, value);
}

void Mreuse_tuple_s_from_local8bit(Htuple* t, char const* value, char const* file, int line)
{
  if (t == NULL)
    HctTupFatal(file, line, "Clearing element array failed in Mreuse_tuple_s");
  F_reuse_tuple_s_from_local8bit(t, value);
}

void Mreuse_tuple_s_from_wcs(Htuple* t, wchar_t const* value, char const* file, int line)
{
  if (t == NULL)
    HctTupFatal(file, line, "Clearing element array failed in reuse_tuple_s");
  F_reuse_tuple_s_from_wcs(t, value);
}

void Mreuse_tuple_h(Htuple* t, Hphandle value, char const* file, int line)
{
  if (t == NULL)
    HctTupFatal(file, line, "Clearing element array failed in reuse_tuple_h");
  F_reuse_tuple_h(t, value);
}