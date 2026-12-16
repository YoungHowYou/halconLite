/*****************************************************************************
 * hct.c -- the control tuple array C interface (Hct*)
 *****************************************************************************
 *
 * Recovered from docs/decomp/halcon.dll/HC/Hct*.md and the calling host
 * functions under docs/decomp/hdevelop.exe/hct/; see
 * docs/HDEVELOP-HLI-CONTRACT.md for the full derivation.
 *
 * A Hctuple has TWO storage modes, and every accessor tests the mode first:
 *
 *   capacity == 0   scalar -- the single value sits directly in `value`,
 *                   nothing is allocated.  This is why a one element control
 *                   parameter never touches the heap.  A capacity of one is
 *                   also scalar but reports num == 1; only capacities of two
 *                   and above allocate an element block.
 *   capacity != 0   array  -- the values live in the element block at `elem`,
 *                   and growth keeps `capacity` at least HCT_MIN_CAPACITY.
 *
 * Element width follows the type: 8 bytes for long / double / string / handle,
 * but 16 bytes for mixed (type 8), where each element carries its own type in
 * the second dword.  That 16 byte form is what `HctConvert2Mixed` produces and
 * what the HLI setters must respect.
 *
 * The element block carries a 16 byte header in front of the first element and
 * the allocator hands out the address of that first element.  `elem[-0x10]` is
 * an atomic reference count: HctSetL only writes in place when it is <= 1 and
 * otherwise clones the whole block first (copy on write).  Measured in
 * HctResizeArray as `lock xadd qword ptr [elem - 0x10]`.
 *
 * This file implements the storage primitives.  The insert/remove family and
 * HctMakeArrayExclusive are still outstanding; see section 15 of the contract
 * document for the order to finish them in.
 *
 *****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <windows.h>

#include "Halcon.h"

#include "hproc_internal.h"

extern Herror HHandleClear(Hproc_handle proc, Hphandle handle);
extern Hphandle HHandleCopy(Hphandle handle);
extern HLibExport Herror HctCopyArray(Hproc_handle proc, HProcParam* dst,
                                      HProcParam* src, int mode);
static void* HtsHctUndefSentinel(void);
static Herror HtsHctElemWriter(Hproc_handle proc, HProcParam* dst,
                               INT4_8 start, INT4_8 end, int srcType,
                               void const* srcElem, int memtype);
static Herror HtsHctStrdup(Hproc_handle proc, int memtype, char** dst,
                           char const* src);

extern HLibExport unsigned char cpar_default[];

/* Type tags of Hctuple elements. */
#define HCT_TYPE_LONG   1
#define HCT_TYPE_DOUBLE 2
#define HCT_TYPE_STRING 4
#define HCT_TYPE_MIXED  8
#define HCT_TYPE_HANDLE 0x10

/* Error codes measured from the shipped bodies. */
#define HCT_ERR_WTYP   2400 /* wrong tuple array type   */
#define HCT_ERR_WSRC   2401 /* HctSetCPar: unknown src  */
#define HCT_ERR_WIDX   2402 /* wrong tuple array index  */

#define HCT_MIN_CAPACITY 10
/* Offsets inside an element block. A block is laid out as
 *
 *     +0x00  int32  memory type marker, read as elem[-0x20]
 *     +0x10  INT4_8 reference count,  read as elem[-0x10]
 *     +0x20  element 0
 *
 * so the allocation overhead is 0x20 while the reference count sits 0x10 before
 * the first element -- the same relationship the shipped code uses, where the
 * memory type marker happens to live inside the allocator's own bookkeeping. */
#define HCT_ELEM_HEADER  0x10
#define HCT_BLOCK_HEADER 0x20
#define HCT_ELEM_MIXED   16
#define HCT_ELEM_PLAIN   8

static INIT_ONCE g_hct_log_once = INIT_ONCE_STATIC_INIT;
static char const* g_hct_sets_log;
static char const* g_hct_create_log;
static char const* g_hct_append_log;
static char const* g_hct_resize_log;
static char const* g_hct_insert_log;
static char const* g_hct_setcopy_log;
static char const* g_hct_copy_log;
static char const* g_hct_copy_trace;
static __declspec(thread) HProcParam* t_hct_tuple_spare;

static BOOL CALLBACK HtsHctLogInit(PINIT_ONCE once, PVOID param, PVOID* ctx)
{
  (void)once;
  (void)param;
  (void)ctx;
  g_hct_sets_log = getenv("HTS_SETS_LOG");
  g_hct_create_log = getenv("HTS_CREATE_LOG");
  g_hct_append_log = getenv("HTS_APPEND_LOG");
  g_hct_resize_log = getenv("HTS_RESIZE_LOG");
  g_hct_insert_log = getenv("HTS_INSERT_LOG");
  g_hct_setcopy_log = getenv("HTS_SETCOPY_LOG");
  g_hct_copy_log = getenv("HTS_HCTCOPY_LOG");
  g_hct_copy_trace = getenv("HTS_HCT_COPY_TRACE");
  return TRUE;
}

static char const* HtsHctEnv(char const* name)
{
  InitOnceExecuteOnce(&g_hct_log_once, HtsHctLogInit, NULL, NULL);
  switch (name[4])
  {
    case 'S': return name[6] == 'S' ? g_hct_sets_log : g_hct_setcopy_log;
    case 'C': return g_hct_create_log;
    case 'A': return g_hct_append_log;
    case 'R': return g_hct_resize_log;
    case 'I': return g_hct_insert_log;
    default:  return name[7] == 'C' ? g_hct_copy_log : g_hct_copy_trace;
  }
}

/* A control tuple value. Declared once so the scalar slot, an array element and
   a mixed element can be moved with memcpy instead of assigning between three
   distinct anonymous unions. */
typedef union HtsHctVal
{
  INT4_8 l;
  double d;
  char*  s;
  void*  p;
} HtsHctVal;

/* One mixed element: a value plus its own type tag. */
typedef struct HtsHctMixed
{
  HtsHctVal value;
  int32_t   type;
  int32_t   pad;
} HtsHctMixed;

static size_t HtsHctWidth(int type)
{
  return (type == HCT_TYPE_MIXED) ? HCT_ELEM_MIXED : HCT_ELEM_PLAIN;
}

/* HctReallocArray @0x868c60 derives the flags word from the type with a single
   test when it turns a tuple into an array:

       test r14d, 3        ; r14d = type
       mov  [r13 + 8], r14d
       sete al             ; al = ((type & 3) == 0)
       mov  [r13 + 0x20], eax

   so bit 0 means "the element bodies need releasing". long (1) and double (2)
   leave it clear because a bare value owns nothing; string (4), mixed (8) and
   handle (0x10) all have (type & 3) == 0 and do set it -- which is exactly what
   HctFreeArrayElementsRange tests first before it frees or clears anything. */
/* The memory type each element block was allocated with. The shipped library
   recovers it from the allocator's own bookkeeping at elem[-0x20]; we keep the
   same offset but simply store the value ourselves. */
static int32_t HtsHctMarkFor(int memtype)
{
  return (int32_t)memtype;
}

static int32_t HtsHctFlagsFor(int type)
{
  return ((type & 3) == 0) ? 1 : 0;
}

/* Reference count lives 16 bytes in front of the first element. */
static INT4_8* HtsHctRefCount(HProcParam* t)
{
  return (INT4_8*)((char*)t->elem.p - HCT_ELEM_HEADER);
}

static INT4_8 HtsHctShared(HProcParam const* t)
{
  if (t->elem.p == NULL)
    return 0;
  return *(INT4_8 const*)((char const*)t->elem.p - HCT_ELEM_HEADER);
}

HLibExport Herror HctFreeArrayElementsRange(Hproc_handle proc, HProcParam* t,
                                            INT4_8 first, INT4_8 last);

/* Release one reference to the element block.  The block itself is only handed
   back to the allocator when the count drops to zero, which is what makes a
   copy-on-write clone cheap. */
static void HtsHctDropBlock(Hproc_handle proc, HProcParam* t)
{
  /* `capacity == 0` means there is no block: a scalar tuple keeps its single
     value in `value` and points `elem` at itself. Releasing such a tuple twice
     would otherwise free `tuple - 0x20`, which is not an allocation at all. */
  if (t->elem.p == NULL || t->capacity == 0)
    return;
  if ((t->flags & 2) != 0)
  {
    INT4_8* ref = HtsHctRefCount(t);

    if (InterlockedExchangeAdd64((volatile LONG64*)ref, -1) == 1)
      HXFreeGeneral(proc, (char*)t->elem.p - HCT_BLOCK_HEADER);
  }
  else if ((t->flags & 1) != 0)
    HXFreeGeneral(proc, (char*)t->elem.p - HCT_BLOCK_HEADER);
  t->elem.p = NULL;
  t->capacity = 0;
}

/* Grow `t` so that `need` elements of `newtype` fit, keeping the existing ones.

   Transcribed from HctReallocArray @0x868ac0. Three rules there matter and the
   first version of this file got the middle one wrong:

     868C77  if (newtype == 0) newtype = 8;
     868C81  else if (tuple->num > 0 && newtype != tuple->type) newtype = 8;
     868CB7  rax = (SIZE_MAX - 0x10) / elemsize
     868CC1  if (rax < newcap) return 0x1771;

   So an untyped request becomes mixed, and asking for a different type than the
   tuple already holds does not fail -- it upgrades the whole tuple to mixed
   (type 8) so both the old and the new elements can coexist.  Capacity overflow
   answers 6001.

   The shipped element width is derived with `type & 0x15` (long|string|handle)
   selecting the plain 8 byte form, and `(~type & 2) * 4 + 8` giving 8 for
   double and 16 for mixed. */
static Herror HtsHctMakeExclusive(Hproc_handle proc, HProcParam* t);

static Herror HtsHctGrow(Hproc_handle proc, HProcParam* t, int newtype,
                         INT4_8 need, int memtype, int useMinCap)
{
  void*   blk = NULL;
  char*   elems;
  int     type = newtype;
  int     oldtype = t->type;
  size_t  width;
  INT4_8  cap;
  INT4_8  oldnum = t->num;
  INT4_8  i;

  if (t->capacity != 0 && need <= t->capacity
      && (type == 0 || type == t->type || (type != t->type && oldnum <= 0)))
    return H_MSG_OK;
  {
    Herror err = HtsHctMakeExclusive(proc, t);
    if (err != H_MSG_OK)
      return err;
    oldtype = t->type;
  }

  if (type == 0)
    type = HCT_TYPE_MIXED;
  else if (oldnum > 0 && type != t->type)
    type = HCT_TYPE_MIXED;

  width = HtsHctWidth(type);
  if (((~(size_t)0 - HCT_BLOCK_HEADER) / width) < (size_t)need)
    return 6001;

  cap = need;
  if (useMinCap && cap < HCT_MIN_CAPACITY)
    cap = HCT_MIN_CAPACITY;
  if (cap < t->capacity)
    cap = t->capacity;
  if (HXAllocGeneral(proc, 0, (size_t)HCT_BLOCK_HEADER + (size_t)cap * width,
                     &blk, NULL, 0) != H_MSG_OK)
    return H_MSG_FAIL;
  elems = (char*)blk + HCT_BLOCK_HEADER;
  *(int32_t*)blk = HtsHctMarkFor(memtype);
  *(INT4_8*)((char*)blk + HCT_ELEM_HEADER) = 1;
  memset(elems, 0, (size_t)cap * width);

  /* Move the existing values across, retagging each one when a plain array is
     being upgraded to mixed. */
  for (i = 0; i < oldnum && i < cap; i++)
  {
    HtsHctVal v;

    memset(&v, 0, sizeof v);
    if (t->capacity == 0)
    {
      if (i == 0)
      {
        memcpy(&v, &t->value, sizeof v);
        if (type == HCT_TYPE_MIXED)
        {
          HtsHctMixed* e = &((HtsHctMixed*)elems)[0];

          memcpy(&e->value, &v, sizeof v);
          e->type = oldtype;
        }
        else
        {
          memcpy(elems, &v, HCT_ELEM_PLAIN);
        }
      }
      continue;
    }
    if (type == HCT_TYPE_MIXED && oldtype != HCT_TYPE_MIXED)
    {
      HtsHctMixed* e = &((HtsHctMixed*)elems)[i];

      memcpy(&e->value, (char*)t->elem.p + (size_t)i * HCT_ELEM_PLAIN,
             HCT_ELEM_PLAIN);
      e->type = oldtype;
    }
    else
    {
      memcpy(elems + (size_t)i * width, (char*)t->elem.p + (size_t)i * width,
             width);
    }
  }
  if (t->capacity != 0)
    HtsHctDropBlock(proc, t);
  t->elem.p   = elems;
  t->capacity = cap;
  t->type     = type;
  t->flags    = HtsHctFlagsFor(type) | 2;
  return H_MSG_OK;
}

/* Clone the element block when it is shared, so a write does not disturb the
   other owner.  This is the copy-on-write half of the `flags & 2` test that
   HctSetL performs. */
static Herror HtsHctMakeExclusive(Hproc_handle proc, HProcParam* t)
{
  if (t->capacity == 0 || t->elem.p == NULL)
    return H_MSG_OK;
  if (HtsHctShared(t) <= 1)
    return H_MSG_OK;
  {
    void*  blk = NULL;
    size_t const width = HtsHctWidth(t->type);
    size_t const bytes = (size_t)t->capacity * width;

    if (HXAllocGeneral(proc, 0, (size_t)HCT_BLOCK_HEADER + bytes, &blk,
                       NULL, 0) != H_MSG_OK)
      return H_MSG_FAIL;
    *(int32_t*)blk = *(int32_t*)((char*)t->elem.p - HCT_BLOCK_HEADER);
    *(INT4_8*)((char*)blk + HCT_ELEM_HEADER) = 1;
    memcpy((char*)blk + HCT_BLOCK_HEADER, t->elem.p, bytes);
    {
      HProcParam clone = *t;
      INT4_8 i;
      clone.elem.p = (char*)blk + HCT_BLOCK_HEADER;
      for (i = 0; i < t->num; i++)
      {
        Herror err = H_MSG_OK;
        if (t->type == HCT_TYPE_STRING)
        {
          char** s = (char**)clone.elem.p;
          if (s[i] != NULL && s[i] != (char*)HtsHctUndefSentinel())
            err = HtsHctStrdup(proc, 0, &s[i], s[i]);
        }
        else if (t->type == HCT_TYPE_HANDLE)
        {
          void** h = (void**)clone.elem.p;
          if (h[i] != NULL)
            h[i] = HHandleCopy(h[i]);
        }
        else if (t->type == HCT_TYPE_MIXED)
        {
          HtsHctMixed* e = (HtsHctMixed*)clone.elem.p;
          if (e[i].type == HCT_TYPE_STRING && e[i].value.s != NULL &&
              e[i].value.s != (char*)HtsHctUndefSentinel())
            err = HtsHctStrdup(proc, 0, &e[i].value.s, e[i].value.s);
          else if (e[i].type == HCT_TYPE_HANDLE && e[i].value.p != NULL)
            e[i].value.p = HHandleCopy(e[i].value.p);
        }
        if (err != H_MSG_OK)
        {
          clone.num = i;
          (void)HctFreeArrayElementsRange(proc, &clone, 0, i - 1);
          (void)HXFreeGeneral(proc, blk);
          return err;
        }
      }
    }
    HtsHctDropBlock(proc, t);
    t->elem.p = (char*)blk + HCT_BLOCK_HEADER;
  }
  return H_MSG_OK;
}

/* Store one 8 byte wide value at `idx`, growing and cloning as needed. */
static Herror HtsHctSetPlain(Hproc_handle proc, HProcParam* t, INT4_8 idx,
                             int type, HtsHctVal const* value)
{
  Herror err;

  if (type == HCT_TYPE_HANDLE && idx >= 0 && idx < t->num && t->capacity > 0)
  {
    if (t->type == HCT_TYPE_HANDLE &&
        ((void* const*)t->elem.p)[idx] == value->p)
      return H_MSG_OK;
    if (t->type == HCT_TYPE_MIXED)
    {
      HtsHctMixed const* e = &((HtsHctMixed const*)t->elem.p)[idx];
      if (e->type == HCT_TYPE_HANDLE && e->value.p == value->p)
        return H_MSG_OK;
    }
  }
  else if (type == HCT_TYPE_HANDLE && t->capacity == 0 && idx == 0 &&
           t->num == 1 && t->type == HCT_TYPE_HANDLE && t->value.p == value->p)
  {
    return H_MSG_OK;
  }

  if (t->capacity == 0 && idx == 0)
  {
    if (t->num == 1)
    {
      err = HctFreeArrayElementsRange(proc, t, 0, 0);
      if (err != H_MSG_OK)
        return err;
    }
    if (type == HCT_TYPE_HANDLE && value->p != NULL)
      (void)HHandleCopy((Hphandle)value->p);
    memcpy(&t->value, value, sizeof(HtsHctVal));
    t->type    = type;
    t->num     = 1;
    t->flags   = HtsHctFlagsFor(type);
    t->elem.p  = t;
    return H_MSG_OK;
  }
  /* A different type does not fail: HctReallocArray upgrades the tuple to
     mixed so the old and new elements can coexist (0x868c81). */
  if (idx >= t->num || t->capacity == 0 || (t->type != type
                                            && t->type != HCT_TYPE_MIXED))
  {
    /* HctSetL passes the *element* type to HctResizeArray (r8d = 1 for long),
       not mixed; the upgrade decision lives inside HctReallocArray. */
    err = HtsHctGrow(proc, t, type, idx + 1, 1, 1);
    if (err != H_MSG_OK)
      return err;
  }
  err = HtsHctMakeExclusive(proc, t);
  if (err != H_MSG_OK)
    return err;
  if (type == HCT_TYPE_HANDLE && idx < t->num && (t->flags & 1) != 0)
  {
    if (t->type == HCT_TYPE_HANDLE)
    {
      void* old = ((void**)t->elem.p)[idx];
      if (old != NULL)
      {
        err = HHandleClear(proc, (Hphandle)old);
        if (err != H_MSG_OK)
          return err;
      }
    }
    else if (t->type == HCT_TYPE_MIXED)
    {
      HtsHctMixed* e = &((HtsHctMixed*)t->elem.p)[idx];
      if (e->type == HCT_TYPE_HANDLE && e->value.p != NULL)
      {
        err = HHandleClear(proc, (Hphandle)e->value.p);
        if (err != H_MSG_OK)
          return err;
      }
      else if (e->type == HCT_TYPE_STRING && e->value.s != NULL &&
               e->value.s != (char*)HtsHctUndefSentinel())
      {
        err = HXFreeGeneral(proc, e->value.s);
        if (err != H_MSG_OK)
          return err;
      }
    }
  }
  if (type == HCT_TYPE_HANDLE && value->p != NULL)
    (void)HHandleCopy((Hphandle)value->p);
  if (t->type == HCT_TYPE_MIXED)
  {
    HtsHctMixed* e = &((HtsHctMixed*)t->elem.p)[idx];

    memcpy(&e->value, value, sizeof(HtsHctVal));
    e->type  = type;
  }
  else
  {
    memcpy((char*)t->elem.p + (size_t)idx * HCT_ELEM_PLAIN, value,
           HCT_ELEM_PLAIN);
  }
  if (idx >= t->num)
    t->num = idx + 1;
  return H_MSG_OK;
}

/* ---- getters ------------------------------------------------------------ */

/* Shared skeleton: scalar mode reads `value`, array mode reads elem[idx], and
   mixed mode reads the element's own tag.  Measured identical in HctGetD,
   HctGetS and HctGetH. */
HLibExport double HctGetD(HProcParam const* t, INT4_8 idx, Herror* err)
{
  if (t == NULL || idx >= t->num)
  {
    if (err != NULL)
      *err = HCT_ERR_WIDX;
    return 0.0;
  }
  if (t->capacity == 0)
  {
    if (t->type == HCT_TYPE_DOUBLE)
      return t->value.d;
    if (t->type == HCT_TYPE_LONG)
      return (double)t->value.l;
    if (err != NULL)
      *err = HCT_ERR_WTYP;
    return 0.0;
  }
  if (t->type == HCT_TYPE_LONG)
    return (double)t->elem.l[idx];
  if (t->type == HCT_TYPE_DOUBLE)
    return t->elem.d[idx];
  if (t->type == HCT_TYPE_MIXED)
  {
    HtsHctMixed const* e = &((HtsHctMixed const*)t->elem.p)[idx];

    if (e->type == HCT_TYPE_DOUBLE)
      return e->value.d;
    if (e->type == HCT_TYPE_LONG)
      return (double)e->value.l;
  }
  if (err != NULL)
    *err = HCT_ERR_WTYP;
  return 0.0;
}

HLibExport INT4_8 HctGetL(HProcParam const* t, INT4_8 idx, Herror* err)
{
  if (t == NULL || idx >= t->num)
  {
    if (err != NULL)
      *err = HCT_ERR_WIDX;
    return 0;
  }
  if (t->capacity == 0)
  {
    if (t->type == HCT_TYPE_LONG)
      return t->value.l;
    if (t->type == HCT_TYPE_DOUBLE)
      return (INT4_8)t->value.d;
    if (err != NULL)
      *err = HCT_ERR_WTYP;
    return 0;
  }
  if (t->type == HCT_TYPE_LONG)
    return t->elem.l[idx];
  if (t->type == HCT_TYPE_DOUBLE)
    return (INT4_8)t->elem.d[idx];
  if (t->type == HCT_TYPE_MIXED)
  {
    HtsHctMixed const* e = &((HtsHctMixed const*)t->elem.p)[idx];

    if (e->type == HCT_TYPE_LONG)
      return e->value.l;
    if (e->type == HCT_TYPE_DOUBLE)
      return (INT4_8)e->value.d;
  }
  if (err != NULL)
    *err = HCT_ERR_WTYP;
  return 0;
}

HLibExport char* HctGetS(HProcParam const* t, INT4_8 idx, Herror* err)
{
  static char const empty[] = "";

  if (t == NULL || idx >= t->num)
  {
    if (err != NULL)
      *err = HCT_ERR_WIDX;
    return (char*)empty;
  }
  if (t->capacity == 0)
  {
    if (t->type == HCT_TYPE_STRING)
      return t->value.s;
    if (err != NULL)
      *err = HCT_ERR_WTYP;
    return (char*)empty;
  }
  if (t->type == HCT_TYPE_STRING)
    return t->elem.s[idx];
  if (t->type == HCT_TYPE_MIXED)
  {
    HtsHctMixed const* e = &((HtsHctMixed const*)t->elem.p)[idx];

    if (e->type == HCT_TYPE_STRING)
      return e->value.s;
  }
  if (err != NULL)
    *err = HCT_ERR_WTYP;
  return (char*)empty;
}

HLibExport void* HctGetH(HProcParam const* t, INT4_8 idx, Herror* err)
{
  if (t == NULL || idx >= t->num)
  {
    if (err != NULL)
      *err = HCT_ERR_WIDX;
    return NULL;
  }
  if (t->capacity == 0)
  {
    if (t->type == HCT_TYPE_HANDLE)
      return t->value.p;
    if (err != NULL)
      *err = HCT_ERR_WTYP;
    return NULL;
  }
  if (t->type == HCT_TYPE_HANDLE)
    return ((void**)t->elem.p)[idx];
  if (t->type == HCT_TYPE_MIXED)
  {
    HtsHctMixed const* e = &((HtsHctMixed const*)t->elem.p)[idx];

    if (e->type == HCT_TYPE_HANDLE)
      return e->value.p;
  }
  if (err != NULL)
    *err = HCT_ERR_WTYP;
  return NULL;
}

/* ---- setters ------------------------------------------------------------ */

static Herror HtsHctStrdup(Hproc_handle proc, int memtype, char** dst,
                           char const* src);

HLibExport Herror HctSetL(Hproc_handle proc, HProcParam* t, INT4_8 idx,
                          INT4_8 value, Herror* err)
{
  HtsHctVal v;

  (void)err;
  v.l = value;
  return HtsHctSetPlain(proc, t, idx, HCT_TYPE_LONG, &v);
}

HLibExport Herror HctSetD(Hproc_handle proc, HProcParam* t, INT4_8 idx,
                          double value, Herror* err)
{
  HtsHctVal v;

  (void)err;
  v.d = value;
  return HtsHctSetPlain(proc, t, idx, HCT_TYPE_DOUBLE, &v);
}

HLibExport Herror HctSetS(Hproc_handle proc, HProcParam* t, INT4_8 idx,
                          char const* value, Herror* err)
{
  HtsHctVal v;

  (void)err;
  if (value == NULL || value[0] == '\0')
    v.s = (char*)cpar_default;
  else
  {
    Herror rc = HtsHctStrdup(proc, 0, &v.s, value);

    if (rc != H_MSG_OK)
      return rc;
  }
  {
    Herror rc = HtsHctSetPlain(proc, t, idx, HCT_TYPE_STRING, &v);
    char const* path = HtsHctEnv("HTS_SETS_LOG");

    if (path != NULL && path[0] != '\0')
    {
      FILE* f = fopen(path, "a");

      if (f != NULL)
      {
        fprintf(f, "HctSetS t=%p idx=%lld rc=%d type=%d num=%lld cap=%lld text=[%.40s]\n",
                (void*)t, (long long)idx, (int)rc, t != NULL ? t->type : -1,
                t != NULL ? (long long)t->num : -1LL,
                t != NULL ? (long long)t->capacity : -1LL,
                value != NULL ? value : "");
        fclose(f);
      }
    }
    return rc;
  }
}

HLibExport Herror HctSetH(Hproc_handle proc, HProcParam* t, INT4_8 idx,
                          void* value, Herror* err)
{
  HtsHctVal v;

  (void)err;
  v.p = value;
  return HtsHctSetPlain(proc, t, idx, HCT_TYPE_HANDLE, &v);
}

/* Copy one scalar control element into dst[idx]. HctSetCPar @0x874700. */
HLibExport Herror HctSetCPar(Hproc_handle proc, HProcParam* dst, INT4_8 idx,
                             Hcpar const* src, Herror* err)
{
  if (src == NULL)
    return HCT_ERR_WSRC;
  switch (src->type)
  {
  case HCT_TYPE_LONG:   return HctSetL(proc, dst, idx, src->par.l, err);
  case HCT_TYPE_DOUBLE: return HctSetD(proc, dst, idx, src->par.d, err);
  case HCT_TYPE_STRING: return HctSetS(proc, dst, idx, src->par.s, err);
  case HCT_TYPE_HANDLE: return HctSetH(proc, dst, idx, src->par.h, err);
  default:              return HCT_ERR_WSRC;
  }
}

/* Write the empty value appropriate for `dst`'s type.  HctSetUndef @0x874740. */
HLibExport Herror HctSetUndef(Hproc_handle proc, HProcParam* dst, INT4_8 idx,
                              Herror* err)
{
  int type = dst->type;

  if (type == HCT_TYPE_MIXED && dst->capacity != 0 && idx < dst->num)
    type = ((HtsHctMixed const*)dst->elem.p)[idx].type;

  switch (type)
  {
  case HCT_TYPE_DOUBLE: return HctSetD(proc, dst, idx, 0.0, err);
  case HCT_TYPE_STRING: return HctSetS(proc, dst, idx, "", err);
  case HCT_TYPE_HANDLE: return HctSetH(proc, dst, idx, NULL, err);
  default:              return HctSetL(proc, dst, idx, 0, err);
  }
}

static Herror HtsHctReset(Hproc_handle proc, HProcParam* t)
{
  Herror err;

  if (t == NULL)
    return H_MSG_OK;
  if (t->capacity > 0 && (t->flags & 2) != 0)
  {
    INT4_8* ref = HtsHctRefCount(t);
    if (InterlockedExchangeAdd64((volatile LONG64*)ref, -1) == 1)
    {
      err = HctFreeArrayElementsRange(proc, t, 0, t->num - 1);
      if (err != H_MSG_OK)
        return err;
      (void)HXFreeGeneral(proc, (char*)t->elem.p - HCT_BLOCK_HEADER);
    }
  }
  else
  {
    err = HctFreeArrayElementsRange(proc, t, 0, t->num - 1);
    if (err != H_MSG_OK)
      return err;
    HtsHctDropBlock(proc, t);
  }
  t->type     = 0;
  t->num      = 0;
  t->capacity = 0;
  t->flags    = 0;
  t->elem.p   = t;
  return H_MSG_OK;
}


/* Release strings and the element block but leave handle ELEMENTS alone.
 *
 * Two callers with two different ownership models share this layer:
 *   - slot / engine teardown (CLIStoreOCT, HctFreeArray) owns one reference per
 *     handle element and must clear it -- that is what HctFreeArray does;
 *   - the C++ binding's HTuple destructor (F_destroy_tuple) holds handles as
 *     plain values, exactly like the shipped halconcpp, whose
 *     HctFreeArrayElementsRange has no callees at all. Clearing them there
 *     destroyed handle-table entries the engine still owned (0xC0000409 in the
 *     host after Detection_process).
 * F_destroy_tuple therefore goes through this variant. */
static Herror HtsHctResetKeepHandles(Hproc_handle proc, HProcParam* t)
{
  Herror err;

  if (t == NULL)
    return H_MSG_OK;
  if (t->capacity > 0 && (t->flags & 2) != 0)
  {
    INT4_8* ref = HtsHctRefCount(t);

    if (InterlockedExchangeAdd64((volatile LONG64*)ref, -1) == 1)
    {
      /* strings only: temporarily retag handle elements as plain long so the
         range release skips HHandleClear */
      int saved = t->type;

      if (saved == HCT_TYPE_HANDLE)
        t->type = HCT_TYPE_LONG;
      err = HctFreeArrayElementsRange(proc, t, 0, t->num - 1);
      t->type = saved;
      if (err != H_MSG_OK)
        return err;
      (void)HXFreeGeneral(proc, (char*)t->elem.p - HCT_BLOCK_HEADER);
    }
  }
  else
  {
    int saved = t->type;

    if (saved == HCT_TYPE_HANDLE)
      t->type = HCT_TYPE_LONG;
    err = HctFreeArrayElementsRange(proc, t, 0, t->num - 1);
    t->type = saved;
    if (err != H_MSG_OK)
      return err;
    HtsHctDropBlock(proc, t);
  }
  t->type     = 0;
  t->num      = 0;
  t->capacity = 0;
  t->flags    = 0;
  t->elem.p   = t;
  return H_MSG_OK;
}

/* HctFreeArrayKeepHandles -- the C++ binding's variant (see above). */
HLibExport Herror HctFreeArrayKeepHandles(Hproc_handle proc, HProcParam* t)
{
  return HtsHctResetKeepHandles(proc, t);
}

/* HctFreeArray clears the contents but preserves the tuple body. */
HLibExport Herror HctFreeArray(Hproc_handle proc, HProcParam* t)
{
  return HtsHctReset(proc, t);
}

/* HctFree additionally releases the tuple body allocated by F_create_tuple. */
HLibExport Herror HctFree(Hproc_handle proc, HProcParam* t)
{
  Herror err = HtsHctReset(proc, t);
  if (t != NULL)
  {
    if (t_hct_tuple_spare == NULL)
      t_hct_tuple_spare = t;
    else
      (void)HXFreeGeneral(proc, t);
  }
  return err;
}

/* HctGetCPar @0x875480 (64 bytes).

   Returns a pointer to one mixed element, or cpar_default when the request does
   not fit. The shipped body reads the count from +0x10 and the type tag from
   +0x08, and only writes `err` on the two failure paths -- a successful call
   leaves the caller's error word untouched, which is why this does not
   pre-clear it.

       2402  0x962  index past the end
       2400  0x960  the tuple is not a mixed array */
HLibExport void const* HctGetCPar(HProcParam const* t, INT4_8 index, Herror* err)
{
  if (t == NULL)
  {
    if (err != NULL)
      *err = HCT_ERR_WTYP;
    return cpar_default;
  }
  if (t->num <= index)
  {
    if (err != NULL)
      *err = HCT_ERR_WIDX;
    return cpar_default;
  }
  if (t->type != HCT_TYPE_MIXED)
  {
    if (err != NULL)
      *err = HCT_ERR_WTYP;
    return cpar_default;
  }
  return (char const*)t->elem.p + index * HCT_ELEM_MIXED;
}

/* Hctuple memory types, from include/hlib/HAlloc.h.  Only the temperature of the
   block matters here: a temporary block is not reallocatable, so it is the one
   case the shipped HctAppendArray refuses to grow. */
#define HCT_MEM_NONE   0
#define HCT_MEM_TEMP   1
#define HCT_MEM_LOCAL  2
#define HCT_MEM_GLOBAL 4

#define HCT_ERR_WMT 6007 /* wrong memory type */

/* Flags word of a tuple that owns an element block.  Measured on the shipping
   build rather than inferred: creating a ten element array of ANY element type
   with the temp memory type reports 1, and with local or global reports 3.  So
   bit 0 is set whenever a block exists -- that is the bit
   HctFreeArrayElementsRange @0x863bc0 tests before walking the elements -- and
   bit 1 carries "this block may be reallocated in place". */
static int32_t HtsHctFlagsForBlock(int memtype)
{
  return (memtype == HCT_MEM_TEMP) ? 1 : (1 | 2);
}

/* Fill a freshly allocated element block with the value the shipped body leaves
   in every slot: the empty string for string elements, the undefined control
   parameter pair { &cpar_default, long } for mixed ones -- the shipped writer at
   0x861e00 stores cpar_default and the constant at 0x3fc5828, which reading the
   image shows to be the double 1 promoted into the second eight byte word, i.e.
   type long -- and zero for everything else. */
static void HtsHctFillDefaults(HProcParam const* t, INT4_8 count)
{
  INT4_8 i;

  if (t->type == HCT_TYPE_STRING)
  {
    char** s = (char**)t->elem.p;
    for (i = 0; i < count; i++)
      s[i] = (char*)HtsHctUndefSentinel();
    return;
  }
  if (t->type == HCT_TYPE_MIXED)
  {
    HtsHctMixed* m = (HtsHctMixed*)t->elem.p;
    for (i = 0; i < count; i++)
    {
      m[i].value.p = (void*)cpar_default;
      m[i].type    = HCT_TYPE_LONG;
      m[i].pad     = 0;
    }
    return;
  }
  memset(t->elem.p, 0, (size_t)count * HtsHctWidth(t->type));
}

/* HctCreateArray @0x861300 -- the body behind the two-way thunk there lives at
   0x861900.

   Signature confirmed against the shipping export with tests/hct_probe.c:

       HctCreateArray(proc, &tuple, elem_type, capacity, memtype)

   Three measured facts drive the body, all visible in tests/hct_create_probe.c.
   The block threshold is TWO, not ten: capacities of zero and one both stay
   scalar and only point elem back at the tuple itself.  Zero returns early with
   num left at 0; one falls through the shipped body's common tail and reports
   num == 1 with capacity still 0, the scalar form.  From two upwards num and
   capacity are both the requested capacity, which is what an append has to see
   in order to know the slots are already counted.  `value` is never written on
   any path, so a caller's contents survive and we do not clear the header. */
HLibExport Herror HctCreateArray(Hproc_handle proc, HProcParam* t,
                                 int elem_type, INT4_8 capacity, int memtype)
{
  void*   blk = NULL;
  size_t  width;

  if (t == NULL)
    return HCT_ERR_WTYP;

  t->type = elem_type;

  if (capacity < 2)
  {
    t->capacity = 0;
    t->flags    = HtsHctFlagsFor(elem_type);
    t->elem.p   = (char*)t;
    t->num      = 0;
    /* Only the zero capacity returns here. One falls through the shipped
       body's element switch and writes element 0 -- which is the tuple itself,
       so a mixed element overwrites `type` with its own tag of long. */
    if (capacity < 1)
      return H_MSG_OK;
    HtsHctFillDefaults(t, 1);
    t->num = capacity;
    return H_MSG_OK;
  }

  width = HtsHctWidth(elem_type);
  if (((~(size_t)0 - HCT_BLOCK_HEADER) / width) < (size_t)capacity)
    return 6001;
  if (HXAllocGeneral(proc, 0, (size_t)HCT_BLOCK_HEADER + (size_t)capacity * width,
                     &blk, NULL, 0) != H_MSG_OK)
    return H_MSG_FAIL;

  t->elem.p   = (char*)blk + HCT_BLOCK_HEADER;
  *(int32_t*)blk = HtsHctMarkFor(memtype);
  *(INT4_8*)((char*)blk + HCT_ELEM_HEADER) = 1;
  HtsHctFillDefaults(t, capacity);
  t->num      = capacity;
  t->capacity = capacity;
  t->flags    = HtsHctFlagsForBlock(memtype);
  {
    char const* path = HtsHctEnv("HTS_CREATE_LOG");

    if (path != NULL && path[0] != '\0')
    {
      FILE* f = fopen(path, "a");

      if (f != NULL)
      {
        fprintf(f, "create t=%p type=%d num=%lld cap=%lld memtype=%d\n",
                (void*)t, elem_type, (long long)t->num,
                (long long)t->capacity, memtype);
        fclose(f);
      }
    }
  }
  return H_MSG_OK;
}

/* HctAppendArray @0x871d2b.

   The sixth argument is an allocation mode, not an error pointer: 0x871da0
   hands it to HctReallocArray's fifth parameter and 0x871e07 also compares it
   against a value derived from the element block header.  Measured over the
   The third argument is the source element type; mode controls allocation.
   String elements are duplicated and handles are retained by the writer. */
HLibExport Herror HctAppendArray(Hproc_handle proc, HProcParam* t, int elem_type,
                                 void const* src, INT4_8 count, INT4_8 mode)
{
  Herror  err;
  INT4_8  oldnum;
  int     memtype;

  if (t == NULL)
    return HCT_ERR_WTYP;
  {
    char const* path = HtsHctEnv("HTS_APPEND_LOG");

    if (path != NULL && path[0] != '\0')
    {
      FILE* f = fopen(path, "a");

      if (f != NULL)
      {
        fprintf(f, "append enter type=%d num=%lld count=%lld elem_type=%d mode=%lld\n",
                (int)t->type, (long long)t->num, (long long)count, elem_type,
                (long long)mode);
        fclose(f);
      }
    }
  }
  if (count <= 0)
    return H_MSG_OK;
  if (src == NULL)
    return H_MSG_FAIL;

  memtype = (t->capacity > 0 && (t->flags & 2) != 0)
                ? *(int32_t*)((char*)t->elem.p - HCT_BLOCK_HEADER)
                : HCT_MEM_TEMP;
  oldnum = t->num;
  err = HtsHctGrow(proc, t, elem_type, oldnum + count, memtype, 1);
  if (err != H_MSG_OK)
    return err;
  err = HtsHctMakeExclusive(proc, t);
  if (err != H_MSG_OK)
    return err;

  err = HtsHctElemWriter(proc, t, oldnum, oldnum + count - 1, elem_type, src,
                         memtype);
  if (err != H_MSG_OK)
    return err;
  t->num = oldnum + count;
  /* Measured: a mode 2 append leaves both bits set, but a mode 1 append clears
     bit 1 even though it succeeded.  The block did grow either way, so the bit
     tracks how it was obtained rather than whether it is private. */
  t->flags = (mode == 1) ? 1 : (1 | 2);
  {
    char const* path = HtsHctEnv("HTS_APPEND_LOG");

    if (path != NULL && path[0] != '\0')
    {
      FILE* f = fopen(path, "a");

      if (f != NULL)
      {
        fprintf(f, "append t=%p type=%d old=%lld count=%lld new=%lld cap=%lld\n",
                (void*)t, (int)t->type, (long long)oldnum, (long long)count,
                (long long)t->num, (long long)t->capacity);
        fclose(f);
      }
    }
  }
  return H_MSG_OK;
}

/* HctResizeArray @0x877e00.

   Five arguments: proc, tuple, element type, new size and a mode that arrives
   on the stack ([rsp+0xd0] once the body has built its own frame).  The mode
   behaves exactly like HctAppendArray's sixth argument, and the probe in
   tests/hct_resize_probe.c pins both down: 0 refuses to allocate and answers
   6007, while 1, 2 and 4 all allocate, with 1 leaving flag bit 1 clear and the
   others leaving it set.

   When a fresh block is needed the capacity is not simply the requested size.
   Measured over growing, shrinking and same size requests:

       new size >= old num   ->  2 * new size
       new size <  old num   ->  max(new size, 10)

   and a block is only replaced when the element type changes, the request
   exceeds the current capacity, or the request drops below the ten element
   floor.  Everything else resizes within the existing block and leaves flags
   alone -- which is why asking for ten out of a twelve element array keeps
   capacity 12 and the original flags.

   Mode 0 shrinks below the floor update num before the refusal, which is an
   inconsistency in the shipped body rather than a contract, so it is not
   reproduced. */
HLibExport Herror HctResizeArray(Hproc_handle proc, HProcParam* t,
                                 int elem_type, INT4_8 newsize, int mode)
{
  void*   blk = NULL;
  char*   elems;
  size_t  width;
  size_t  oldwidth;
  INT4_8  cap;
  INT4_8  oldnum;
  INT4_8  oldcap;
  int     oldtype;
  int     type = elem_type;
  INT4_8  i;
  int     reblock;

  if (t == NULL)
    return HCT_ERR_WTYP;
  if (newsize <= 0)
    return H_MSG_OK;
  if (type == 0)
    type = HCT_TYPE_MIXED;

  oldnum = t->num;
  oldcap = t->capacity;
  oldtype = t->type;
  reblock = (type != oldtype) || (newsize > oldcap)
            || (newsize < HCT_MIN_CAPACITY && oldcap >= HCT_MIN_CAPACITY);

  if (!reblock)
  {
    t->num = newsize;
    return H_MSG_OK;
  }
  if (mode == 0)
  {
    /* Pinned by the probe: refusing to allocate still leaves num shrunk when
       the request was below the floor, so a failed call can hand back a tuple
       whose num and capacity disagree.  That is what the shipped body does, and
       it is reproduced here because the differential has to stay exact. */
    if (newsize < HCT_MIN_CAPACITY)
      t->num = newsize;
    return HCT_ERR_WMT;
  }

  /* The slot count follows one of two rules, and which one applies depends on the
     memory type the caller asked for rather than on the block itself.

     Temp memory (mode 1) sizes the new block from the element count alone, so even
     a request that keeps the count unchanged doubles the slots; the probe pins a
     12 of 12 request at 24.

     Every other mode compares against the capacity instead: a genuine growth
     doubles, a shrink below the ten slot floor lands on the floor, and anything
     else keeps the block exactly as it is -- so a shrink from 12 to 10 still
     reports capacity 12, and converting four elements in a ten slot block to mixed
     keeps capacity 10. */
  if (mode == HCT_MEM_TEMP)
  {
    cap = (newsize >= oldnum) ? (newsize * 2) : newsize;
  }
  else if (newsize > oldcap)
  {
    cap = newsize * 2;
  }
  else if (newsize < HCT_MIN_CAPACITY)
  {
    /* Shrinking below the floor still hands back a block of the floor size. */
    cap = HCT_MIN_CAPACITY;
  }
  else
  {
    /* Anything that already fits is left exactly as it is. */
    cap = oldcap;
  }
  if (cap < HCT_MIN_CAPACITY)
    cap = HCT_MIN_CAPACITY;

  width = HtsHctWidth(type);
  oldwidth = (oldcap == 0) ? width : HtsHctWidth(oldtype);
  if (((~(size_t)0 - HCT_BLOCK_HEADER) / width) < (size_t)cap)
    return 6001;
  if (HXAllocGeneral(proc, 0, (size_t)HCT_BLOCK_HEADER + (size_t)cap * width,
                     &blk, NULL, 0) != H_MSG_OK)
    return H_MSG_FAIL;
  *(int32_t*)blk = HtsHctMarkFor(mode);
  *(INT4_8*)((char*)blk + HCT_ELEM_HEADER) = 1;
  elems = (char*)blk + HCT_BLOCK_HEADER;
  memset(elems, 0, (size_t)cap * width);

  for (i = 0; i < oldnum && i < newsize && i < cap; i++)
  {
    char const* from;
    HtsHctVal   v;

    if (oldcap == 0)
    {
      from = (char const*)&t->value;
      memcpy(&v, from, sizeof v);
      from = (char const*)&v;
    }
    else
    {
      from = (char const*)t->elem.p + (size_t)i * oldwidth;
    }
    if (type == HCT_TYPE_MIXED && oldtype != HCT_TYPE_MIXED)
    {
      HtsHctMixed* e = &((HtsHctMixed*)elems)[i];

      if (oldcap == 0)
        memcpy(&e->value, &v, sizeof v);
      else
        memcpy(&e->value, from, HCT_ELEM_PLAIN);
      e->type = oldtype;
    }
    else
    {
      memcpy(elems + (size_t)i * width, from, width);
    }
  }

  if (oldcap != 0)
    HtsHctDropBlock(proc, t);
  t->elem.p   = elems;
  t->capacity = cap;
  t->type     = type;
  t->num      = newsize;
  t->flags    = (mode == 1) ? 1 : (1 | 2);
  {
    char const* path = HtsHctEnv("HTS_RESIZE_LOG");

    if (path != NULL && path[0] != '\0')
    {
      FILE* f = fopen(path, "a");

      if (f != NULL)
      {
        fprintf(f, "resize t=%p type=%d oldnum=%lld oldcap=%lld newnum=%lld newcap=%lld mode=%d\n",
                (void*)t, (int)t->type, (long long)oldnum, (long long)oldcap,
                (long long)t->num, (long long)t->capacity, mode);
        fclose(f);
      }
    }
  }
  return H_MSG_OK;
}

/* HctInsertArray @0x867bc0.

   Seven arguments.  The first four travel in registers -- proc, tuple, index and
   the element type, which is tested with `mov esi, r9d / test esi, esi / je
   0x8682a8` so zero is the wrong-type answer -- and the last three sit on the
   stack at [rsp+0xb0], [rsp+0xb8] and [rsp+0xc0] for the source, the count and
   the mode.

   The body needs max(num, index) + count elements of room (0x867c35 cmovle then
   0x867c39 add).  When that exceeds the capacity it calls HctReallocArray with
   the mode as its fifth parameter, exactly as HctAppendArray does, so mode 0 is
   refused with 6007 while 1, 2 and 4 allocate.  A successful allocation grows
   the capacity to exactly that requirement -- there is no doubling here, unlike
   HctResizeArray.

   Then the tail moves: 0x867d34..0x867d98 memmove the elements from index
   upwards by count places, and 0x867dc5 calls the element writer at 0x876140 to
   place the source values in [index, index + count).  Finally 0x867dd3 does
   `add qword ptr [rbx+0x10], rbp`, so num grows by count once and only once.

   A note on reading the probe output, because it cost a wrong conclusion once:
   HctCreateArray leaves num equal to capacity, so a freshly created array has
   num empty slots that are already counted.  Appending to it therefore writes
   past those slots rather than over them, and the leading zeros in the probe are
   the untouched slots, not lost data. */
HLibExport Herror HctInsertArray(Hproc_handle proc, HProcParam* t, INT4_8 index,
                                 int elem_type, void const* src, INT4_8 count,
                                 INT4_8 mode)
{
  Herror  err;
  size_t  width;
  INT4_8  oldnum;
  INT4_8  need;
  char*   elems;

  if (t == NULL || elem_type == 0)
    return HCT_ERR_WTYP;
  {
    char const* path = HtsHctEnv("HTS_INSERT_LOG");

    if (path != NULL && path[0] != '\0')
    {
      FILE* f = fopen(path, "a");

      if (f != NULL)
      {
        fprintf(f, "insert enter t=%p type=%d index=%lld num=%lld count=%lld mode=%lld\n",
                (void*)t, elem_type, (long long)index, (long long)t->num,
                (long long)count, (long long)mode);
        fclose(f);
      }
    }
  }
  if (index < 0 || src == NULL)
    return H_MSG_FAIL;
  if (count <= 0)
    return H_MSG_OK;

  oldnum = t->num;
  need = ((oldnum > index) ? oldnum : index) + count;

  if (need > t->capacity)
  {
    if (mode == 0)
      return HCT_ERR_WMT;
    err = HtsHctGrow(proc, t, elem_type, need, mode, 1);
    if (err != H_MSG_OK)
      return err;
    t->flags = (mode == 1) ? 1 : (1 | 2);
  }
  else
  {
    err = HtsHctMakeExclusive(proc, t);
    if (err != H_MSG_OK)
      return err;
  }

  width = HtsHctWidth(t->type);
  elems = (char*)t->elem.p;
  if (oldnum > index)
    memmove(elems + (size_t)(index + count) * width,
            elems + (size_t)index * width,
            (size_t)(oldnum - index) * width);
  memcpy(elems + (size_t)index * width, src, (size_t)count * width);
  t->num = oldnum + count;
  {
    char const* path = HtsHctEnv("HTS_INSERT_LOG");

    if (path != NULL && path[0] != '\0')
    {
      FILE* f = fopen(path, "a");

      if (f != NULL)
      {
        fprintf(f, "insert type=%d index=%lld old=%lld count=%lld new=%lld cap=%lld\n",
                (int)t->type, (long long)index, (long long)oldnum,
                (long long)count, (long long)t->num, (long long)t->capacity);
        fclose(f);
      }
    }
  }
  return H_MSG_OK;
}

/* ------------------------------------------------------------------------- */
/* element level primitives                                                  */
/* ------------------------------------------------------------------------- */

/* Undefined string sentinel.
 *
 * The shipped writer compares an element against one specific address
 * (&DAT_183fc5858) to mean "this string slot holds no value", and both the
 * writer and the release paths skip freeing that address. The address itself
 * carries no meaning; what matters is that every comparison uses the same one,
 * so a separate static object stands in for it here. */
static void* HtsHctUndefSentinel(void)
{
  return cpar_default;
}

/* A handle's reference count sits at +0x10 as a signed 32 bit counter and the
 * shipped writer bumps it with `lock xadd`. */
static void HtsHctAddHandleRef(void* h)
{
  if (h != NULL)
    (void)InterlockedIncrement((volatile LONG*)((char*)h + 0x10));
}

/* The char* copy the writer makes for every string element, which is
 * HStrdupGeneral @0x7f1940: measure, allocate through the instance allocator
 * with the caller's memory type, then copy including the terminator. */
static Herror HtsHctStrdup(Hproc_handle proc, int memtype, char** dst,
                           char const* src)
{
  size_t n;
  Herror err;

  if (src == NULL)
    return H_MSG_FAIL;
  n = strlen(src) + 1;
  err = HXAllocGeneral(proc, memtype, n, (void**)dst, NULL, 0x171);
  if (err != H_MSG_OK)
    return err;
  memcpy(*dst, src, n);
  return H_MSG_OK;
}

/* FUN_180876180 -- the element writer.
 *
 * Seven arguments: proc, the destination tuple, the first and last slot to fill,
 * the source element type, the source array, and the memory type to use for any
 * string copies. It overwrites slots [start, end] of dst and does nothing else --
 * growing the destination is the caller's job.
 *
 * The two axes are the destination slot shape and the source element type:
 *
 *   dst mixed (0 or 8)  slots are 16 bytes, value then a per-element type tag.
 *                       A string source is copied, a handle source is shared by
 *                       bumping its count, everything else is a plain move.
 *   dst long / double   slots are 8 bytes with no tag, so the whole run is one
 *                       memcpy -- which is safe because HctSetArrayFromCopy sets
 *                       dst->type to the source type before calling in.
 *   dst string          slots are 8 bytes holding a char*, each one duplicated.
 *   dst handle          slots are 8 bytes holding a handle, each one shared.
 *   anything else       2400, the wrong-type answer.
 *
 * Reading the shipped body is awkward because the compiler unrolled the plain
 * copies eight elements at a time; the loops below are the same work. */
static Herror HtsHctElemWriter(Hproc_handle proc, HProcParam* dst, INT4_8 start,
                               INT4_8 end, int srcType, void const* srcElem,
                               int memtype)
{
  INT4_8 const count = end - start + 1;
  char*        d = (char*)dst->elem.p;
  Herror       err;
  INT4_8       i;

  if (count <= 0 || d == NULL)
    return H_MSG_OK;

  switch (dst->type)
  {
  case 0:
  case HCT_TYPE_MIXED:
  {
    HtsHctMixed* out = (HtsHctMixed*)d + start;

    switch (srcType)
    {
    case 0:
    case HCT_TYPE_MIXED:
    {
      HtsHctMixed const* in = (HtsHctMixed const*)srcElem;

      for (i = 0; i < count; i++)
      {
        if (in[i].type == HCT_TYPE_STRING)
        {
          if (in[i].value.s == (char*)HtsHctUndefSentinel())
          {
            out[i].value.s = (char*)HtsHctUndefSentinel();
          }
          else
          {
            err = HtsHctStrdup(proc, memtype, &out[i].value.s, in[i].value.s);
            if (err != H_MSG_OK)
              return err;
          }
          out[i].type = HCT_TYPE_STRING;
        }
        else if (in[i].type == HCT_TYPE_HANDLE)
        {
          out[i].value.p = in[i].value.p;
          out[i].type = in[i].type;
          HtsHctAddHandleRef(in[i].value.p);
        }
        else
        {
          out[i].value = in[i].value;
          out[i].type = in[i].type;
        }
      }
      break;
    }
    case HCT_TYPE_LONG:
    case HCT_TYPE_DOUBLE:
    {
      INT4_8 const* in = (INT4_8 const*)srcElem;

      for (i = 0; i < count; i++)
      {
        out[i].value.l = in[i];
        out[i].type = srcType;
      }
      break;
    }
    case HCT_TYPE_STRING:
    {
      char* const* in = (char* const*)srcElem;

      for (i = 0; i < count; i++)
      {
        if (in[i] == (char*)HtsHctUndefSentinel())
        {
          out[i].value.s = (char*)HtsHctUndefSentinel();
        }
        else
        {
          err = HtsHctStrdup(proc, memtype, &out[i].value.s, in[i]);
          if (err != H_MSG_OK)
            return err;
        }
        out[i].type = HCT_TYPE_STRING;
      }
      break;
    }
    case HCT_TYPE_HANDLE:
    {
      void* const* in = (void* const*)srcElem;

      for (i = 0; i < count; i++)
      {
        out[i].value.p = in[i];
        out[i].type = HCT_TYPE_HANDLE;
        HtsHctAddHandleRef(in[i]);
      }
      break;
    }
    default:
      return HCT_ERR_WTYP;
    }
    break;
  }
  case HCT_TYPE_LONG:
  case HCT_TYPE_DOUBLE:
    memcpy(d + (size_t)start * HCT_ELEM_PLAIN, srcElem,
           (size_t)count * HCT_ELEM_PLAIN);
    break;
  case HCT_TYPE_STRING:
  {
    char**       out = (char**)d + start;
    char* const* in = (char* const*)srcElem;

    for (i = 0; i < count; i++)
    {
      if (in[i] == (char*)HtsHctUndefSentinel())
      {
        out[i] = (char*)HtsHctUndefSentinel();
      }
      else
      {
        err = HtsHctStrdup(proc, memtype, &out[i], in[i]);
        if (err != H_MSG_OK)
          return err;
      }
    }
    break;
  }
  case HCT_TYPE_HANDLE:
  {
    void**       out = (void**)d + start;
    void* const* in = (void* const*)srcElem;

    for (i = 0; i < count; i++)
    {
      out[i] = in[i];
      HtsHctAddHandleRef(in[i]);
    }
    break;
  }
  default:
    return HCT_ERR_WTYP;
  }
  return H_MSG_OK;
}

/* HctFreeArrayElementsRange @0x863bc0.

   Releases elements [first, last] of a tuple. Three gates decide whether anything
   happens at all: flags bit 0 must be set (that bit says the element bodies are
   owned), the element count must be positive, and `last` is clamped to count-1.

   Per type: a string element is freed unless it is the undefined sentinel, a
   handle element is passed to HHandleClear unless it is null, a mixed element is
   dispatched on its own tag the same way, and long and double own nothing. */
HLibExport Herror HctFreeArrayElementsRange(Hproc_handle proc, HProcParam* t,
                                            INT4_8 first, INT4_8 last)
{
  INT4_8 n;
  INT4_8 i;
  Herror err;

  if (t == NULL || (t->flags & 1) == 0)
    return H_MSG_OK;
  n = t->num;
  if (n <= 0)
    return H_MSG_OK;
  if (n <= last)
    last = n - 1;

  switch (t->type)
  {
  case HCT_TYPE_STRING:
  {
    char** e = (char**)t->elem.p;

    for (i = last; i >= first; i--)
    {
      if (e[i] != NULL && e[i] != (char*)HtsHctUndefSentinel())
      {
        err = HXFreeGeneral(proc, e[i]);
        if (err != H_MSG_OK)
          return err;
      }
    }
    break;
  }
  case HCT_TYPE_HANDLE:
  {
    void** e = (void**)t->elem.p;

    for (i = last; i >= first; i--)
    {
      if (e[i] != NULL)
      {
        err = HHandleClear(proc, (Hphandle)e[i]);
        if (err != H_MSG_OK)
          return err;
      }
    }
    break;
  }
  case HCT_TYPE_MIXED:
  {
    HtsHctMixed* e = (HtsHctMixed*)t->elem.p;

    for (i = last; i >= first; i--)
    {
      if (e[i].type == HCT_TYPE_STRING)
      {
        if (e[i].value.s != NULL
            && e[i].value.s != (char*)HtsHctUndefSentinel())
        {
          err = HXFreeGeneral(proc, e[i].value.s);
          if (err != H_MSG_OK)
            return err;
        }
      }
      else if (e[i].type == HCT_TYPE_HANDLE)
      {
        if (e[i].value.p != NULL)
        {
          err = HHandleClear(proc, (Hphandle)e[i].value.p);
          if (err != H_MSG_OK)
            return err;
        }
      }
    }
    break;
  }
  default:
    break;
  }
  return H_MSG_OK;
}

/* HctSetArrayFromCopy @0x862f40.

   Six arguments: proc, the destination tuple, the source element type, the source
   array, how many elements it holds, and the memory type for anything allocated.

   Dropping the old contents depends on what the destination currently owns:

     * `mode` names the memory type the caller wants the result to live in. When the
       destination already sits in a block of exactly that type there is nothing to
       give back -- the block is reusable as is -- so only the element count is
       cleared and the block survives. This is why a tuple created with capacity 10
       keeps that capacity after four elements are copied over it.
     * A block carrying a reference count that somebody else also holds is let go by
       dropping one reference, never by freeing it; the tuple then starts over as an
       empty scalar, which is the copy on write case.
     * Anything else releases the element bodies through HctFreeArrayElementsRange
       and hands the block back, with the 16 byte header included only when flags bit
       1 says the block was reference counted.

   Then the copy: a single source element into a scalar destination takes the type
   only; otherwise the existing block is reused when the source fits in it, and
   HctReallocArray is asked for room when it does not. Exactly srcNum slots are
   requested, since this is a fresh copy rather than an append. The elements
   themselves are moved by the writer. */

static int HtsHctElemMemType(void const* elem);

/* Decrement the block reference count and report the value it had before, which is
   how the shipped code decides whether the decrement was the last one. */
static INT4_8 HtsHctDropRef(HProcParam* t)
{
  return (INT4_8)InterlockedExchangeAdd64(
      (volatile LONG64*)((char*)t->elem.p - HCT_ELEM_HEADER), -1);
}

HLibExport Herror HctSetArrayFromCopy(Hproc_handle proc, HProcParam* dst,
                                      int srcType, void const* srcElem,
                                      INT4_8 srcNum, int mode)
{
  size_t wsrc;
  size_t wdst;
  size_t bytesDst;
  Herror err;

  if (dst == NULL)
    return HCT_ERR_WTYP;
  {
    static int enabled = -1;
    static char const* path;

    if (enabled < 0)
    {
      path = HtsHctEnv("HTS_SETCOPY_LOG");
      enabled = path != NULL && path[0] != '\0';
    }
    if (enabled)
    {
      FILE* f = fopen(path, "a");

      if (f != NULL)
      {
        fprintf(f, "setcopy enter srcType=%d srcNum=%lld src=%p dst=%p dstElem=%p\n",
                srcType, (long long)srcNum, srcElem, (void*)dst, dst->elem.p);
        fclose(f);
      }
    }
  }
  if (srcElem == dst->elem.p)
    return H_MSG_OK;

  if (dst->capacity < 1)
    goto keep;                       /* nothing to give back but the element bodies */

  if ((dst->flags & 2) != 0)
  {
    if ((dst->flags & 1) == 0)
      goto release_shared;

    if (HtsHctShared(dst) > 1)
      goto release_shared;

    if (HtsHctElemMemType(dst->elem.p) == mode)
      goto keep;

    (void)HtsHctDropRef(dst);
    if (HtsHctElemMemType(dst->elem.p) == mode)
      goto keep;
    goto release_all;
  }

  if ((dst->flags & 1) != 0)
  {
    if (HtsHctElemMemType(dst->elem.p) == mode)
      goto keep;
  }
  else if (mode == 0)
  {
    goto keep;
  }
  goto release_all;

release_shared:
  if (HtsHctDropRef(dst) >= 2)
  {
    /* Somebody else still owns the block, so it stays alive and we simply start
       over as an empty scalar. */
    dst->type     = 0;
    dst->num      = 0;
    dst->capacity = 0;
    dst->flags    = 0;
    dst->elem.p   = dst;
    goto set;
  }
  /* The decrement took the count to zero, so the block goes with it. */
  goto release_all;

keep:
  /* The block is reusable: clear the element bodies but hold on to the storage. */
  if ((dst->flags & 1) != 0 && dst->num > 0)
  {
    err = HctFreeArrayElementsRange(proc, dst, 0, dst->num - 1);
    if (err != H_MSG_OK)
      return err;
  }
  dst->num = 0;
  if (dst->capacity == 0)
  {
    dst->type  = 0;
    dst->flags = dst->flags & ~1;
  }
  goto set;

release_all:
  err = HctFreeArrayElementsRange(proc, dst, 0, dst->num - 1);
  if (err != H_MSG_OK)
    return err;
  if (dst->capacity > 0)
  {
    if ((dst->flags & 2) != 0)
    {
      err = HXFreeGeneral(proc, (char*)dst->elem.p - HCT_BLOCK_HEADER);
    }
    else if ((dst->flags & 1) != 0)
    {
      err = HXFreeGeneral(proc, dst->elem.p);
    }
    else
    {
      err = H_MSG_OK;
    }
    if (err != H_MSG_OK)
      return err;
  }
  dst->type     = 0;
  dst->num      = 0;
  dst->capacity = 0;
  dst->flags    = 0;
  dst->elem.p   = dst;

set:
  if (srcNum <= 0)
  {
    dst->type  = srcType;
    dst->flags = (dst->flags & ~1) | (((srcType & 3) == 0) ? 1 : 0);
    return H_MSG_OK;
  }

  wsrc = HtsHctWidth(srcType);
  if (srcNum == 1 && dst->capacity == 0)
  {
    dst->type = srcType;
  }
  else
  {
    wdst = (dst->capacity == 0) ? wsrc : HtsHctWidth(dst->type);
    bytesDst = (size_t)dst->capacity * wdst;
    if ((size_t)srcNum * wsrc <= bytesDst)
    {
      dst->type = srcType;
      dst->capacity = (INT4_8)(bytesDst / wsrc);
    }
    else
    {
      err = HtsHctGrow(proc, dst, srcType, srcNum, mode, 0);
      if (err != H_MSG_OK)
        return err;
      dst->flags = (mode == 1) ? 1 : 3;
    }
  }

  err = HtsHctElemWriter(proc, dst, 0, srcNum - 1, srcType, srcElem, mode);
  if (err != H_MSG_OK)
    return err;
  dst->num = srcNum;
  if (dst->capacity == 0)
    dst->flags = (dst->flags & ~1) | (((dst->type & 3) == 0) ? 1 : 0);
  {
    char const* path = HtsHctEnv("HTS_SETCOPY_LOG");

    if (path != NULL && path[0] != '\0')
    {
      FILE* f = fopen(path, "a");

      if (f != NULL)
      {
        fprintf(f, "setcopy srcType=%d srcNum=%lld dst=%p type=%d num=%lld cap=%lld\n",
                srcType, (long long)srcNum, (void*)dst, (int)dst->type,
                (long long)dst->num, (long long)dst->capacity);
        fclose(f);
      }
    }
  }
  return H_MSG_OK;
}


/* Element block memory type, recovered from the word 0x20 bytes ahead of the
   first element. The shipped library decodes bits 26/25/24 of the allocator's
   own bookkeeping there, which maps to 1/2/0 -- the same values HctAppendArray's
   mode argument uses. We stamp the value ourselves instead of relying on
   allocator internals, so the read is a plain load. */
static int HtsHctElemMemType(void const* elem)
{
  if (elem == NULL)
    return 0;
  return (int)*(int32_t const*)((char const*)elem - HCT_BLOCK_HEADER);
}

/* HctCloneArray @0x873f40.

   Two cases. When `dst` and `src` are different tuples the whole job is delegated
   to HctSetArrayFromCopy. When they are the same tuple -- the caller wants a
   private copy of what it already holds -- nothing needs doing unless the block is
   shared, because an exclusive block is already private. A shared one is copied
   into a scratch tuple first, then the original reference is dropped and the
   scratch contents are moved into place, which is the only order that keeps the
   elements alive while both tuples exist. */
HLibExport Herror HctCloneArray(Hproc_handle proc, HProcParam* dst,
                                HProcParam* src, int mode)
{
  HProcParam scratch;
  Herror     err;

  if (dst == NULL || src == NULL)
    return HCT_ERR_WTYP;
  if (dst != src)
    return HctSetArrayFromCopy(proc, dst, src->type, src->elem.p, src->num, mode);

  if ((src->flags & 2) == 0 || HtsHctShared(src) < 2)
    return H_MSG_OK;

  memset(&scratch, 0, sizeof scratch);
  scratch.elem.p = &scratch;

  err = HctSetArrayFromCopy(proc, &scratch, src->type, src->elem.p, src->num,
                            mode);
  if (err != H_MSG_OK)
    return err;

  {
    void* const oldElem = src->elem.p;
    int const   oldFlags = src->flags;

    if ((oldFlags & 2) != 0 && oldElem != NULL)
    {
      char* const blk = (char*)oldElem - HCT_BLOCK_HEADER;

      if (InterlockedExchangeAdd64(
              (volatile LONG64*)((char*)oldElem - HCT_ELEM_HEADER), -1) == 1)
      {
        err = HXFreeGeneral(proc, blk);
        if (err != H_MSG_OK)
          return err;
      }
    }
    else if ((oldFlags & 1) != 0 && src->capacity > 0 && oldElem != NULL)
    {
      err = HXFreeGeneral(proc, oldElem);
      if (err != H_MSG_OK)
        return err;
    }
  }

  *src = scratch;
  return H_MSG_OK;
}

static Herror HtsHctCopyScalar(Hproc_handle proc, HProcParam* dst,
                               HProcParam const* src)
{
  dst->value = src->value;
  dst->type = src->type;
  dst->num = src->num;
  dst->capacity = 0;
  dst->flags = src->flags | HtsHctFlagsFor(src->type);
  dst->elem.p = dst;
  if (src->type == HCT_TYPE_STRING && src->value.s != NULL &&
      src->value.s != (char*)HtsHctUndefSentinel())
  {
    char* copy = NULL;
    Herror err = HtsHctStrdup(proc, 0, &copy, src->value.s);

    if (err != H_MSG_OK)
    {
      dst->value.p = NULL;
      dst->type = 0;
      dst->num = 0;
      dst->flags = 0;
      return err;
    }
    dst->value.s = copy;
  }
  else if (src->type == HCT_TYPE_HANDLE && src->value.p != NULL)
    dst->value.p = HHandleCopy(src->value.p);
  return H_MSG_OK;
}

static Herror HtsHctCopyBlock(Hproc_handle proc, HProcParam* dst,
                              HProcParam const* src, int memtype)
{
  size_t width = HtsHctWidth(src->type);
  size_t bytes = (size_t)src->num * width;
  void* blk = NULL;
  Herror err;

  if (src->num <= 0 || src->elem.p == NULL)
    return HCT_ERR_WTYP;
  if (bytes / width != (size_t)src->num)
    return 6001;
  err = HXAllocGeneral(proc, memtype, HCT_BLOCK_HEADER + bytes, &blk, NULL, 0);
  if (err != H_MSG_OK)
    return err;
  *(int32_t*)blk = HtsHctMarkFor(memtype);
  *(INT4_8*)((char*)blk + HCT_ELEM_HEADER) = 1;
  memset((char*)blk + HCT_BLOCK_HEADER, 0, bytes);
  dst->value.p = NULL;
  dst->type = src->type;
  dst->num = src->num;
  dst->capacity = src->num;
  dst->flags = memtype == HCT_MEM_TEMP ? 1 : 3;
  dst->elem.p = (char*)blk + HCT_BLOCK_HEADER;
  err = HtsHctElemWriter(proc, dst, 0, src->num - 1, src->type, src->elem.p,
                         memtype);
  if (err != H_MSG_OK)
  {
    (void)HctFreeArrayElementsRange(proc, dst, 0, dst->num - 1);
    (void)HXFreeGeneral(proc, blk);
    dst->type = 0;
    dst->num = 0;
    dst->capacity = 0;
    dst->flags = 0;
    dst->elem.p = dst;
    return err;
  }
  return H_MSG_OK;
}

HLibExport Herror HctCopy(Hproc_handle proc, HProcParam** out,
                          HProcParam const* src, int memtype)
{
  HProcParam* tuple = NULL;
  Herror err;

  if (out == NULL || src == NULL)
    return HCT_ERR_WTYP;
  *out = NULL;
  tuple = t_hct_tuple_spare;
  if (tuple != NULL)
  {
    t_hct_tuple_spare = NULL;
    err = H_MSG_OK;
  }
  else
    err = HXAllocGeneral(proc, memtype, sizeof(*tuple), (void**)&tuple, NULL, 0);
  if (err != H_MSG_OK)
    return err;
  memset(tuple, 0, sizeof(*tuple));
  tuple->elem.p = tuple;
  if (src->capacity == 0 && src->type != HCT_TYPE_MIXED)
    err = HtsHctCopyScalar(proc, tuple, src);
  else if (src->capacity > 0 && src->num > 0)
    err = HtsHctCopyBlock(proc, tuple, src, memtype);
  else
    err = HctCopyArray(proc, tuple, (HProcParam*)src, memtype);
  if (err != H_MSG_OK)
  {
    (void)HctFree(proc, tuple);
    return err;
  }
  *out = tuple;
  return H_MSG_OK;
}

/* HctCopyArray @0x873800.

   Assigns `src` to `dst`. When the two already share an element block there is
   nothing to do except, in one case, replace the block with a private copy: if the
   source block is shared and its memory type differs from `mode`, the caller wants
   a copy of a different kind, so HctCloneArray is asked for it.

   A temporary source array is deep-copied to `mode`; it must never be adopted by
   pointer, because releasing the source would otherwise leave `dst` dangling.
   Otherwise `dst`'s current block is released -- by dropping a reference when it is
   shared, by freeing the bodies and the block when it is not -- and the tuple is
   reset to an empty scalar before the whole 0x30 byte header is copied over `src`
   and the source block's reference count is bumped so it now has two owners. */
HLibExport Herror HctCopyArray(Hproc_handle proc, HProcParam* dst,
                               HProcParam* src, int mode)
{
  Herror err;

  if (dst == NULL || src == NULL)
    return HCT_ERR_WTYP;
  if (dst->capacity == 0 && dst->num == 0)
  {
    if (src->capacity == 0 && src->type != HCT_TYPE_MIXED)
      return HtsHctCopyScalar(proc, dst, src);
    if (src->capacity > 0 && src->num > 0)
      return HtsHctCopyBlock(proc, dst, src, mode);
  }
  /* Diagnostic: HTS_HCTCOPY_LOG records tuples whose `elem` is the -1 sentinel.
     hdevelop keeps a tuple at object +0x138 and compares it element by element;
     when that tuple's elem is -1 the comparison dereferences it and faults at
     hdevelop.exe+0xB49DE5, so this catches whichever copy carries the value. */
  {
    char const* path = HtsHctEnv("HTS_HCTCOPY_LOG");

    if (path != NULL && path[0] != '\0' &&
        (src->elem.p == (void*)(INT4_8)-1 || dst->elem.p == (void*)(INT4_8)-1))
    {
      FILE* f = fopen(path, "a");

      if (f != NULL)
      {
        fprintf(f, "copy src=%p(t=%d n=%lld c=%lld f=%d e=%p) dst=%p(t=%d n=%lld c=%lld f=%d e=%p)\n",
                (void*)src, (int)src->type, (long long)src->num,
                (long long)src->capacity, (int)src->flags, src->elem.p,
                (void*)dst, (int)dst->type, (long long)dst->num,
                (long long)dst->capacity, (int)dst->flags, dst->elem.p);
        fclose(f);
      }
    }
  }

  if (src->elem.p != dst->elem.p)
  {
    if (src->capacity > 0 && (src->flags & 2) == 0)
      return HctCloneArray(proc, dst, src, mode);
    if ((src->flags & 2) != 0 && HtsHctElemMemType(src->elem.p) != mode)
      return HctCloneArray(proc, dst, src, mode);

    if ((dst->flags & 2) != 0)
    {
      if (dst->elem.p != NULL)
      {
        char* const blk = (char*)dst->elem.p - HCT_BLOCK_HEADER;

        if (InterlockedExchangeAdd64(
                (volatile LONG64*)((char*)dst->elem.p - HCT_ELEM_HEADER), -1) > 1)
          goto adopt;
      }
      err = HctFreeArrayElementsRange(proc, dst, 0, dst->num - 1);
      if (err != H_MSG_OK)
        return err;
    }
    else if ((dst->flags & 1) != 0)
    {
      err = HctFreeArrayElementsRange(proc, dst, 0, dst->num - 1);
      if (err != H_MSG_OK)
        return err;
    }

    if (dst->capacity > 0 && dst->elem.p != NULL)
    {
      err = HXFreeGeneral(proc, ((dst->flags & 2) != 0)
                                    ? (char*)dst->elem.p - HCT_BLOCK_HEADER
                                    : dst->elem.p);
      if (err != H_MSG_OK)
        return err;
    }

adopt:
    dst->type = 0;
    dst->num = 0;
    dst->capacity = 0;
    dst->flags = 0;
    dst->elem.p = dst;

    *dst = *src;
    if (src->capacity == 0)
    {
      if (src->type == HCT_TYPE_STRING && src->value.s != NULL &&
          src->value.s != (char*)HtsHctUndefSentinel())
      {
        err = HtsHctStrdup(proc, 0, &dst->value.s, src->value.s);
        if (err != H_MSG_OK)
          return err;
      }
      else if (src->type == HCT_TYPE_HANDLE && src->value.p != NULL)
        dst->value.p = HHandleCopy(src->value.p);
      else if (src->type == HCT_TYPE_MIXED)
      {
        Hcpar* e = (Hcpar*)&dst->value;
        if (e->type == HCT_TYPE_STRING && e->par.s != NULL &&
            e->par.s != (char*)HtsHctUndefSentinel())
        {
          err = HtsHctStrdup(proc, 0, &e->par.s, e->par.s);
          if (err != H_MSG_OK)
            return err;
        }
        else if (e->type == HCT_TYPE_HANDLE && e->par.h != NULL)
          e->par.h = HHandleCopy(e->par.h);
      }
      dst->flags |= HtsHctFlagsFor(src->type);
    }

    /* Scalar input slots may borrow the caller's elem pointer. The copy owns
       its value slot, so its scalar element view must always point at itself. */
    if (src->capacity == 0)
      dst->elem.p = dst;

    /* A scalar source has elem pointing at itself and therefore no header to
       bump; the shipped body does it unconditionally, which would touch the
       bytes in front of the tuple. */
    if (src->capacity > 0 && src->elem.p != NULL)
      (void)InterlockedIncrement64(
          (volatile LONG64*)((char*)src->elem.p - HCT_ELEM_HEADER));
    {
      char const* path = HtsHctEnv("HTS_HCT_COPY_TRACE");

      if (path != NULL && path[0] != '\0' && src->type == HCT_TYPE_STRING)
      {
        FILE* f = fopen(path, "a");

        if (f != NULL)
        {
          fprintf(f, "copy src=%p(t=%d n=%lld c=%lld text=[%.80s]) dst=%p(t=%d n=%lld c=%lld elem-self=%d)\n",
                  (void*)src, (int)src->type, (long long)src->num,
                  (long long)src->capacity,
                  src->capacity == 0 && src->value.s != NULL ? src->value.s : "",
                  (void*)dst, (int)dst->type, (long long)dst->num,
                  (long long)dst->capacity, dst->elem.p == (void*)dst);
          fclose(f);
        }
      }
    }
    return H_MSG_OK;
  }

  if ((src->flags & 2) == 0)
    return H_MSG_OK;
  if (HtsHctShared(src) < 2)
    return H_MSG_OK;
  if (HtsHctElemMemType(src->elem.p) == mode)
    return H_MSG_OK;

  return HctCloneArray(proc, dst, src, mode);
}

/* HctConvert2Mixed @0x864280.

   Rewrites a plainly typed tuple as a mixed one, so every element carries its own
   type tag. Three cases do not need the general path:

     * an empty scalar, or a tuple that is already mixed, is left alone;
     * a tuple whose element bodies need releasing (flags bit 0) is handed to
       HctResizeArray, which already knows how to migrate a live array in place;
     * anything else is rebuilt element by element into a scratch tuple and then
       swapped in wholesale, which keeps the original intact if the writer fails.

   The scratch tuple holds exactly num slots -- no minimum capacity -- because it is
   sized for the data at hand. Temp blocks use flags 1, shared blocks use flags 3;
   both carry the common element-block header. */
HLibExport Herror HctConvert2Mixed(Hproc_handle proc, HProcParam* t, int mode)
{
  HProcParam scratch;
  void*      blk = NULL;
  INT4_8     cap;
  Herror     err;

  if (t == NULL)
    return HCT_ERR_WTYP;
  if (t->capacity == 0 || (t->type & HCT_TYPE_MIXED) != 0)
    return H_MSG_OK;
  if ((t->flags & 1) != 0)
    return HctResizeArray(proc, t, HCT_TYPE_MIXED, t->num, mode);

  memset(&scratch, 0, sizeof scratch);
  scratch.elem.p = &scratch;
  cap = t->num;

  if (cap <= 0)
  {
    scratch.flags = 1;
  }
  else if (mode == HCT_MEM_TEMP)
  {
    if ((size_t)cap > (~(size_t)0) / HCT_ELEM_MIXED)
      return 6001;
    err = HXAllocGeneral(proc, HCT_MEM_TEMP,
                         (size_t)cap * HCT_ELEM_MIXED + HCT_BLOCK_HEADER, &blk,
                         NULL, 0x7b3);
    if (err != H_MSG_OK)
      return err;
    *(int32_t*)blk = HtsHctMarkFor(mode);
    *(INT4_8*)((char*)blk + HCT_ELEM_HEADER) = 1;
    scratch.elem.p   = (char*)blk + HCT_BLOCK_HEADER;
    scratch.capacity = cap;
    scratch.flags    = 1;
  }
  else
  {
    if ((size_t)cap > (~(size_t)0 - HCT_BLOCK_HEADER) / HCT_ELEM_MIXED)
      return 6001;
    err = HXAllocGeneral(proc, mode,
                         (size_t)cap * HCT_ELEM_MIXED + HCT_BLOCK_HEADER, &blk,
                         NULL, 0x7a0);
    if (err != H_MSG_OK)
      return err;
    *(int32_t*)blk = HtsHctMarkFor(mode);
    *(INT4_8*)((char*)blk + HCT_ELEM_HEADER) = 1;
    scratch.elem.p   = (char*)blk + HCT_BLOCK_HEADER;
    scratch.capacity = cap;
    scratch.flags    = 3;
  }

  scratch.num  = 0;
  scratch.type = HCT_TYPE_MIXED;

  err = HtsHctElemWriter(proc, &scratch, 0, t->num - 1, t->type, t->elem.p, mode);
  if (err != H_MSG_OK)
  {
    if ((scratch.flags & 1) != 0 && scratch.num > 0)
      (void)HctFreeArrayElementsRange(proc, &scratch, 0, scratch.num - 1);
    if ((scratch.flags & 2) != 0 && scratch.capacity > 0)
      (void)HXFreeGeneral(proc, (char*)scratch.elem.p - HCT_BLOCK_HEADER);
    else if (scratch.capacity > 0 && scratch.elem.p != &scratch)
      (void)HXFreeGeneral(proc, scratch.elem.p);
    return err;
  }

  t->value    = scratch.value;
  t->type     = scratch.type;
  t->num      = scratch.num;
  t->capacity = scratch.capacity;
  t->flags    = scratch.flags;
  t->elem.p   = scratch.elem.p;
  return H_MSG_OK;
}

/* HctMakeArrayExclusive @0x85dc00.

   Gives the caller a block nobody else shares, by rebuilding the tuple's contents
   into a freshly allocated block and then letting the old one go. Two arguments:
   proc and the tuple.

   The interesting decisions are where the new block lives and how big it is. The
   memory type is inherited from the old block so the copy lands in the same kind of
   memory: a reference counted block reports it through its marker word, a
   headerless block is temp memory, and a plain block that needs no releasing is
   considered global. The new block gets exactly `num` slots -- no minimum -- since
   it is sized for the data that exists now.

   A tuple holding at most one element has no array to copy; it is reset to a scalar
   and the element count simply drops to zero.

   Once the writer has moved the elements across, the old block is released unless
   somebody else still references it, in which case only the count is dropped. If
   the writer fails the new block is torn down and the caller keeps the old one. */
HLibExport Herror HctMakeArrayExclusive(Hproc_handle proc, HProcParam* t)
{
  HProcParam old;
  void*      blk = NULL;
  INT4_8     num;
  INT4_8     cap;
  int        memtype;
  int        newtype;
  size_t     width;
  Herror     err;

  if (t == NULL)
    return HCT_ERR_WTYP;

  old = *t;
  num = t->num;

  if ((t->flags & 2) != 0)
    memtype = HtsHctElemMemType(t->elem.p);
  else if ((t->flags & 1) != 0 && t->capacity > 0)
    memtype = HCT_MEM_TEMP;
  else
    memtype = 0;

  if (num > 1)
  {
    newtype = (old.type != 0) ? old.type : HCT_TYPE_MIXED;
    width = HtsHctWidth(newtype);
    cap = num;

    if (memtype == HCT_MEM_TEMP)
    {
      if (((~(size_t)0) / width) < (size_t)cap)
        return 6001;
      err = HXAllocGeneral(proc, HCT_MEM_TEMP,
                           width * (size_t)cap + HCT_BLOCK_HEADER, &blk, NULL,
                           0x7b3);
      if (err != H_MSG_OK)
        return err;
      *(int32_t*)blk = HtsHctMarkFor(memtype);
      *(INT4_8*)((char*)blk + HCT_ELEM_HEADER) = 1;
      t->elem.p = (char*)blk + HCT_BLOCK_HEADER;
      t->flags = 1;
    }
    else
    {
      if (((~(size_t)0 - HCT_BLOCK_HEADER) / width) < (size_t)cap)
        return 6001;
      err = HXAllocGeneral(proc, memtype,
                           width * (size_t)cap + HCT_BLOCK_HEADER, &blk, NULL,
                           0x7a0);
      if (err != H_MSG_OK)
        return err;
      *(int32_t*)blk = HtsHctMarkFor(memtype);
      *(INT4_8*)((char*)blk + HCT_ELEM_HEADER) = 1;
      t->elem.p = (char*)blk + HCT_BLOCK_HEADER;
      t->flags = 3;
    }

    t->type     = newtype;
    t->num      = 0;
    t->capacity = cap;
  }
  else
  {
    t->num      = 0;
    t->capacity = 0;
    t->elem.p   = t;
    t->type     = old.type;
    t->flags    = ((old.type & 3) == 0) ? 1 : 0;
  }

  err = HtsHctElemWriter(proc, t, 0, num - 1, old.type, old.elem.p, memtype);
  if (err != H_MSG_OK)
  {
    if ((t->flags & 1) != 0 && t->num > 0)
      (void)HctFreeArrayElementsRange(proc, t, 0, t->num - 1);
    if ((t->flags & 2) != 0 && t->capacity > 0)
      (void)HXFreeGeneral(proc, (char*)t->elem.p - HCT_BLOCK_HEADER);
    else if (t->capacity > 0 && t->elem.p != t)
      (void)HXFreeGeneral(proc, t->elem.p);
    return err;
  }

  t->num = num;

  if ((old.flags & 2) != 0 && old.elem.p != NULL)
  {
    if (HtsHctDropRef(&old) >= 2)
      return H_MSG_OK;          /* the old block still has other owners */
  }

  if ((old.flags & 1) != 0 && old.num > 0)
  {
    err = HctFreeArrayElementsRange(proc, &old, 0, old.num - 1);
    if (err != H_MSG_OK)
      return err;
  }
  if (old.capacity > 0 && old.elem.p != NULL)
  {
    if ((old.flags & 2) != 0)
      (void)HXFreeGeneral(proc, (char*)old.elem.p - HCT_BLOCK_HEADER);
    else if ((old.flags & 1) != 0)
      (void)HXFreeGeneral(proc, old.elem.p);
  }
  return H_MSG_OK;
}

/* HctRemove @0x871100.

   Drops the run of elements at [index, index + count - 1] and shifts whatever
   followed down into the hole. Out of range requests are silently ignored, and a
   run that overruns the end is clipped to the last element.

   A block nobody else holds is edited in place: the element bodies inside the run
   are released first, then the tail is moved down with memmove, then the count
   shrinks. A block somebody else still holds is rebuilt instead, so the other owner
   never sees the deletion -- the surviving head and tail are written into a fresh
   block of exactly the new size and the old one is dropped.

   Whichever path runs, a result with fewer than two elements collapses to a scalar,
   carrying element zero into the value slot. */
HLibExport Herror HctRemove(Hproc_handle proc, HProcParam* t, INT4_8 index,
                            INT4_8 count)
{
  INT4_8 last;
  INT4_8 num;
  INT4_8 kept;

  if (t == NULL)
    return HCT_ERR_WTYP;
  if (count < 1 || t->num <= index)
    return H_MSG_OK;

  last = index - 1 + count;
  if (t->num - 1 < last)
    last = t->num - 1;

  if ((t->flags & 2) != 0 && HtsHctShared(t) > 1)
  {
    HProcParam old = *t;
    INT4_8 const newnum = t->num - (last - index + 1);
    int const    oldtype = old.type;
    int          memtype;
    void*        blk = NULL;
    size_t       width;
    size_t       wsrc;
    Herror       err;

    if ((old.flags & 2) != 0)
      memtype = HtsHctElemMemType(old.elem.p);
    else if ((old.flags & 1) != 0 && old.capacity > 0)
      memtype = HCT_MEM_TEMP;
    else
      memtype = 0;

    if (newnum < 2)
    {
      t->num      = 0;
      t->capacity = 0;
      t->elem.p   = t;
      t->type     = oldtype;
      t->flags    = ((oldtype & 3) == 0) ? 1 : 0;
    }
    else
    {
      width = HtsHctWidth(oldtype);
      if (memtype == HCT_MEM_TEMP)
      {
        if (((~(size_t)0) / width) < (size_t)newnum)
          return 6001;
        err = HXAllocGeneral(proc, HCT_MEM_TEMP, width * (size_t)newnum,
                             &t->elem.p, NULL, 0x7b3);
        if (err != H_MSG_OK)
          return err;
        t->flags = 1;
      }
      else
      {
        if (((~(size_t)0 - HCT_BLOCK_HEADER) / width) < (size_t)newnum)
          return 6001;
        err = HXAllocGeneral(proc, memtype,
                             width * (size_t)newnum + HCT_BLOCK_HEADER, &blk,
                             NULL, 0x7a0);
        if (err != H_MSG_OK)
          return err;
        *(int32_t*)blk = HtsHctMarkFor(memtype);
        *(INT4_8*)((char*)blk + HCT_ELEM_HEADER) = 1;
        t->elem.p = (char*)blk + HCT_BLOCK_HEADER;
        t->flags = 3;
      }
      t->type     = oldtype;
      t->num      = 0;
      t->capacity = newnum;
    }

    /* The head survives as it stands. */
    if (index > 0)
    {
      err = HtsHctElemWriter(proc, t, 0, index - 1, oldtype, old.elem.p, memtype);
      if (err != H_MSG_OK)
        goto rebuild_failed;
      t->num = index;
    }

    /* The tail follows the removed run. */
    if (last < old.num - 1)
    {
      wsrc = HtsHctWidth(oldtype);
      err = HtsHctElemWriter(proc, t, t->num, newnum - 1, oldtype,
                             (char const*)old.elem.p
                                 + (size_t)(last + 1) * wsrc,
                             memtype);
      if (err != H_MSG_OK)
        goto rebuild_failed;
    }

    t->num = newnum;

    if ((old.flags & 2) != 0 && old.elem.p != NULL)
    {
      if (HtsHctDropRef(&old) >= 2)
        return H_MSG_OK;
    }
    if ((old.flags & 1) != 0 && old.num > 0)
      (void)HctFreeArrayElementsRange(proc, &old, 0, old.num - 1);
    if (old.capacity > 0 && old.elem.p != NULL)
    {
      if ((old.flags & 2) != 0)
        (void)HXFreeGeneral(proc, (char*)old.elem.p - HCT_BLOCK_HEADER);
      else if ((old.flags & 1) != 0)
        (void)HXFreeGeneral(proc, old.elem.p);
    }
    return H_MSG_OK;

rebuild_failed:
    if ((t->flags & 1) != 0 && t->num > 0)
      (void)HctFreeArrayElementsRange(proc, t, 0, t->num - 1);
    if ((t->flags & 2) != 0 && t->capacity > 0)
      (void)HXFreeGeneral(proc, (char*)t->elem.p - HCT_BLOCK_HEADER);
    else if (t->capacity > 0 && t->elem.p != t)
      (void)HXFreeGeneral(proc, t->elem.p);
    *t = old;
    return err;
  }

  num = t->num;

  if ((t->flags & 1) != 0)
  {
    INT4_8 const hi = (last < num - 1) ? last : num - 1;

    if (index <= hi)
    {
      Herror const err = HctFreeArrayElementsRange(proc, t, index, hi);

      if (err != H_MSG_OK)
        return err;
    }
  }

  if (last < num - 1)
  {
    size_t const w = HtsHctWidth(t->type);

    memmove((char*)t->elem.p + (size_t)index * w,
            (char*)t->elem.p + (size_t)(last + 1) * w,
            (size_t)(num - last - 1) * w);
  }

  kept = num - ((last + 1) - index);
  t->num = kept;

  if (kept < 2 && t->capacity > 0)
  {
    size_t const w = HtsHctWidth(t->type);

    if (kept == 1)
      memcpy(&t->value, t->elem.p, w);
    if ((t->flags & 2) != 0)
      (void)HXFreeGeneral(proc, (char*)t->elem.p - HCT_BLOCK_HEADER);
    else if ((t->flags & 1) != 0)
      (void)HXFreeGeneral(proc, t->elem.p);
    t->capacity = 0;
    t->elem.p   = t;
    t->flags    = ((t->type & 3) == 0) ? 1 : 0;
  }
  return H_MSG_OK;
}

/* Write "no value" into every slot of [lo, hi]. Each element type spells undefined
   differently: a string slot points at the shared sentinel address, a mixed slot is
   a zero value tagged as long, and everything else is a plain zero. */
static void HtsHctFillUndef(HProcParam* t, INT4_8 lo, INT4_8 hi)
{
  int const type = t->type;
  INT4_8    i;

  for (i = lo; i <= hi; i++)
  {
    switch (type)
    {
    case HCT_TYPE_STRING:
      ((char**)t->elem.p)[i] = (char*)HtsHctUndefSentinel();
      break;
    case HCT_TYPE_MIXED:
    case 0:
      ((HtsHctMixed*)t->elem.p)[i].value.p = NULL;
      ((HtsHctMixed*)t->elem.p)[i].type = HCT_TYPE_LONG;
      break;
    default:
      ((INT4_8*)t->elem.p)[i] = 0;
      break;
    }
  }
}

/* HctInsertUndef @0x864100.

   Opens up `count` undefined elements starting at `index`. The argument order is
   count first, then the position, which is how the shipped body reads them: the new
   length comes out as max(index, num) + count.

   Growing past the capacity goes through the same allocation path as an append. A
   block somebody else holds is made private first, since the elements are about to
   be moved around in place -- the other owner must not see that.

   When `index` lies past the current end the gap between the old end and `index` is
   filled with undefined values too, so the tuple never has holes in the middle. The
   existing tail then slides right by `count` slots and the new run is filled in. */
HLibExport Herror HctInsertUndef(Hproc_handle proc, HProcParam* t, INT4_8 count,
                                 INT4_8 index, int mode)
{
  INT4_8  num;
  INT4_8  newend;
  int     type;
  size_t  w;
  Herror  err;

  if (t == NULL)
    return HCT_ERR_WTYP;

  num    = t->num;
  type   = t->type;
  newend = ((index > num) ? index : num) + count;

  /* A shared block has to become private before anything moves inside it, and the
     callers of this operator expect exactly `newend` slots afterwards rather than a
     block carrying spare room. Taking the block private first, then growing by exact
     request, satisfies both. */
  if ((t->flags & 2) != 0 && HtsHctShared(t) >= 2)
  {
    err = HctMakeArrayExclusive(proc, t);
    if (err != H_MSG_OK)
      return err;
    type = t->type;
  }
  if (t->capacity < newend)
  {
    err = HtsHctGrow(proc, t, type, newend, mode, 0);
    if (err != H_MSG_OK)
      return err;
    t->flags = (mode == 1) ? 1 : 3;
  }

  if (num < index)
  {
    HtsHctFillUndef(t, num, index - 1);
    t->num = index;
    num = index;
  }

  if (count >= 1)
  {
    if (index < num)
    {
      w = HtsHctWidth(type);
      memmove((char*)t->elem.p + (size_t)(index + count) * w,
              (char*)t->elem.p + (size_t)index * w,
              (size_t)(num - index) * w);
    }
    HtsHctFillUndef(t, index, index + count - 1);
    t->num += count;
  }

  if (type == 0)
    t->type = (newend < 2) ? HCT_TYPE_LONG : HCT_TYPE_MIXED;
  return H_MSG_OK;
}


/*****************************************************************************
 * HReplaceElements
 *****************************************************************************
 *
 * HReplaceElements @0x87bfc0 (50 byte dispatcher) forwards to FUN_18087d600
 * (5392 bytes) or its trace twin FUN_18087c000.  hdevenginecpp.dll is the only
 * importer, and its single call site at RVA 0x2b6400 shows the shape:
 *
 *     sub  rsp, 0x28
 *     mov  rax, rcx          ; arg1
 *     mov  r9,  rdx          ; arg2 -> 4th parameter
 *     xor  ecx, ecx          ; proc = NULL
 *     mov  rdx, r8           ; arg3 -> 2nd parameter
 *     mov  r8,  rax          ; arg1 -> 3rd parameter
 *     call HReplaceElements
 *
 * so the parameters are (proc, Hctuple** target, Hctuple const* indices,
 * Hctuple const* values) and a null proc is legal -- every allocator below is
 * called with that same null, and the shipped runtime supplies its default
 * memory context.
 *
 * The 1402 / 1302 / 1202 codes below are the dispatch targets of the shipped
 * function's own returns; 1202 also comes back for an unsupported element tag.
 * Result of a 6 case probe against the shipped runtime:
 *
 *   null target, one index 0        -> scalar tuple, type long, num 1, cap 0
 *   null target, index 5            -> num 6, cap 6, holes read as zero
 *   num 3, index 1                  -> 10 99 30   (in place)
 *   num 3, indices 0 and 2, one value -> broadcast
 *   num 3, index 5                  -> num 6, cap stays 10
 *   count mismatch                  -> 1402, tuple untouched
 *   negative index                  -> 1302, tuple untouched
 *   no indices                      -> ok, tuple untouched
 *   doubles into a long tuple       -> the tuple upgrades to mixed
 *
 * A shared element block (copy on write) stays an unresolved corner: the
 * shipped runtime leaves the tuple unchanged in that case while both the
 * pseudocode and the disassembly show a clone followed by a write back.  This
 * build takes the clone path, which is the semantics the rest of Hct uses.
 */

#define HREPL_ERR_TYPES 1202 /* wrong element type in values */
#define HREPL_ERR_INDEX 1302 /* negative index              */
#define HREPL_ERR_COUNT 1402 /* indices/values count mismatch */

/* True when `t` is one of the other operands, so the target has to be copied
   before it is written. */
static int HtsHctAliased(HProcParam const* t, HProcParam const* a,
                         HProcParam const* b)
{
  return t != NULL && (t == a || t == b);
}

static Herror HtsHctReplaceCopyTarget(Hproc_handle proc, HProcParam* dst,
                                      HProcParam* tmp)
{
  memset(tmp, 0, sizeof *tmp);
  tmp->elem.p = tmp;
  if (dst->capacity == 0)
  {
    tmp->value = dst->value;
    tmp->type  = dst->type;
    tmp->num   = dst->num;
    return H_MSG_OK;
  }
  return HctCloneArray(proc, tmp, dst, 4);
}

/* Fill `t[0 .. maxidx]` with undefined values of its own type, which is what
   the shipped builder does after it allocates the element block. */
static void HtsHctClearToUndef(HProcParam* t, INT4_8 maxidx)
{
  HtsHctFillUndef(t, 0, maxidx);
}

/* A scalar destination stays a scalar: writing a differently typed value into
   it only replaces the type tag and the single value, which is what the shipped
   HReplaceElements does when the target has no element block. */
static Herror HtsHctReplaceScalar(Hproc_handle proc, HProcParam* t, int vtype,
                                 HProcParam const* values, INT4_8 vidx)
{
  Herror err;

  if (t->type == HCT_TYPE_STRING && (t->flags & 1) != 0 && t->value.s != NULL
      && t->value.s != (char*)HtsHctUndefSentinel())
  {
    err = HXFreeGeneral(proc, t->value.s);
    if (err != H_MSG_OK)
      return err;
  }
  else if (t->type == HCT_TYPE_HANDLE && t->value.p != NULL)
  {
    err = HHandleClear(proc, (Hphandle)t->value.p);
    if (err != H_MSG_OK)
      return err;
  }

  t->value.l = 0;
  t->type    = vtype;
  t->flags   = HtsHctFlagsFor(vtype);
  t->num     = 1;
  switch (vtype)
  {
  case HCT_TYPE_LONG:
    t->value.l = ((INT4_8 const*)values->elem.p)[vidx];
    return H_MSG_OK;
  case HCT_TYPE_DOUBLE:
    t->value.d = ((double const*)values->elem.p)[vidx];
    return H_MSG_OK;
  case HCT_TYPE_STRING:
  {
    char* const src = ((char* const*)values->elem.p)[vidx];
    char*       dup = NULL;

    if (src != NULL)
    {
      err = HtsHctStrdup(proc, 0, &dup, src);
      if (err != H_MSG_OK)
        return err;
    }
    t->value.s = dup;
    return H_MSG_OK;
  }
  case HCT_TYPE_HANDLE:
  {
    void* const h = ((void* const*)values->elem.p)[vidx];

    if (h != NULL)
      HtsHctAddHandleRef(h);
    t->value.p = h;
    return H_MSG_OK;
  }
  default:
    break;
  }
  return HREPL_ERR_TYPES;
}

/* Write values[index] into t at slot `idx`, taking the fast path when the
   element types already agree and falling back to the typed setters -- which
   upgrade the array to mixed when they do not. */
static Herror HtsHctReplaceOne(Hproc_handle proc, HProcParam* t, INT4_8 idx,
                               HProcParam const* values, INT4_8 vidx)
{
  int const vtype = values->type;

  if (t->capacity == 0 && idx == 0 && vtype != HCT_TYPE_MIXED)
    return HtsHctReplaceScalar(proc, t, vtype, values, vidx);
  if (t->type == vtype)
  {
    if (vtype == HCT_TYPE_MIXED)
    {
      memcpy((char*)t->elem.p + (size_t)idx * HCT_ELEM_MIXED,
             (char*)values->elem.p + (size_t)vidx * HCT_ELEM_MIXED,
             HCT_ELEM_MIXED);
      return H_MSG_OK;
    }
    if (vtype == HCT_TYPE_STRING)
    {
      char** dst = (char**)t->elem.p + idx;
      char*  src = ((char**)values->elem.p)[vidx];
      Herror err;

      if (*dst == src)
        return H_MSG_OK;
      if (*dst != NULL && *dst != (char*)HtsHctUndefSentinel())
      {
        err = HXFreeGeneral(proc, *dst);
        if (err != H_MSG_OK)
          return err;
      }
      err = HtsHctStrdup(proc, 0, dst, src);
      return err;
    }
    if (vtype == HCT_TYPE_HANDLE)
    {
      void** dst = (void**)t->elem.p + idx;
      void*  src = ((void**)values->elem.p)[vidx];

      if (*dst == src)
        return H_MSG_OK;
      {
        Herror err = HHandleClear(proc, (Hphandle)*dst);

        if (err != H_MSG_OK)
          return err;
      }
      if (src != NULL)
      {
        HtsHctAddHandleRef(src);
        *dst = src;
      }
      else
        *dst = NULL;
      return H_MSG_OK;
    }
    memcpy((char*)t->elem.p + (size_t)idx * HCT_ELEM_PLAIN,
           (char*)values->elem.p + (size_t)vidx * HCT_ELEM_PLAIN,
           HCT_ELEM_PLAIN);
    if (t->capacity == 0)
      t->num = 1;
    return H_MSG_OK;
  }

  switch (vtype)
  {
  case HCT_TYPE_LONG:
    return HctSetL(proc, t, idx, ((INT4_8 const*)values->elem.p)[vidx], NULL);
  case HCT_TYPE_DOUBLE:
    return HctSetD(proc, t, idx, ((double const*)values->elem.p)[vidx], NULL);
  case HCT_TYPE_STRING:
    return HctSetS(proc, t, idx, ((char* const*)values->elem.p)[vidx], NULL);
  case HCT_TYPE_HANDLE:
    return HctSetH(proc, t, idx, ((void* const*)values->elem.p)[vidx], NULL);
  case HCT_TYPE_MIXED:
  {
    HtsHctMixed const* m = (HtsHctMixed const*)values->elem.p + vidx;

    switch (m->type)
    {
    case HCT_TYPE_LONG:
      return HctSetL(proc, t, idx, m->value.l, NULL);
    case HCT_TYPE_DOUBLE:
      return HctSetD(proc, t, idx, m->value.d, NULL);
    case HCT_TYPE_STRING:
      return HctSetS(proc, t, idx, m->value.s, NULL);
    case HCT_TYPE_HANDLE:
      return HctSetH(proc, t, idx, m->value.p, NULL);
    default:
      return 0x961; /* measured: an unknown tag inside a mixed element */
    }
  }
  default:
    break;
  }
  return HREPL_ERR_TYPES;
}

HLibExport Herror HReplaceElements(Hproc_handle proc, HProcParam** target,
                                   HProcParam const* indices,
                                   HProcParam const* values)
{
  INT4_8      count;
  INT4_8      vcount;
  INT4_8      i;
  INT4_8      maxidx = -1;
  INT4_8      step;
  HProcParam  tmp;
  HProcParam* dst;
  HProcParam* created = NULL;
  int         cloned = 0;
  int         vtype;
  Herror      err;

  /* The shipped body dereferences all three without a null test, which is not
     something to reproduce: a host that passes null gets 2400 here. */
  if (target == NULL || indices == NULL || values == NULL)
    return HCT_ERR_WTYP;

  count  = indices->num;
  vcount = values->num;
  if (count != vcount && vcount != 1)
    return HREPL_ERR_COUNT;
  if (count <= 0)
    return H_MSG_OK;

  /* Indices arrive as long or double; anything else is rejected the way the
     shipped body rejects it. */
  if (indices->type != HCT_TYPE_LONG && indices->type != HCT_TYPE_DOUBLE)
    return HREPL_ERR_TYPES;
  for (i = 0; i < count; i++)
  {
    INT4_8 idx;

    if (indices->type == HCT_TYPE_LONG)
      idx = (indices->capacity == 0)
              ? indices->value.l : ((INT4_8 const*)indices->elem.p)[i];
    else
    {
      double d = (indices->capacity == 0)
                   ? indices->value.d : ((double const*)indices->elem.p)[i];
      double l = (double)(INT4_8)d;

      if (l != d)
        return HREPL_ERR_TYPES;
      idx = (INT4_8)d;
    }
    if (idx < 0)
      return HREPL_ERR_INDEX;
    if (maxidx < idx)
      maxidx = idx;
  }

  vtype = values->type;
  dst   = *target;

  if (dst == NULL)
  {
    /* The shipped body allocates the 0x30 byte tuple body itself and writes the
       pointer back through `target`. */
    if (HXAllocGeneral(proc, 4, sizeof(HProcParam), (void**)&created, NULL, 0)
        != H_MSG_OK)
      return H_MSG_FAIL;
    memset(created, 0, sizeof *created);
    created->elem.p = created;
    dst = created;
  }
  else if (HtsHctAliased(dst, indices, values))
  {
    err = HtsHctReplaceCopyTarget(proc, dst, &tmp);
    if (err != H_MSG_OK)
      return err;
    dst    = &tmp;
    cloned = 1;
  }
  else if ((dst->flags & 2) != 0 && HtsHctShared(dst) > 1)
  {
    err = HtsHctReplaceCopyTarget(proc, dst, &tmp);
    if (err != H_MSG_OK)
      return err;
    dst    = &tmp;
    cloned = 1;
  }

  if (dst->capacity == 0 && dst->num == 0 && maxidx + 1 >= 2)
  {
    err = HtsHctGrow(proc, dst, vtype, maxidx + 1, 4, 0);
    if (err != H_MSG_OK)
      goto fail;
    /* The shipped builder writes a literal 3 here rather than deriving it. */
    dst->flags = 3;
    HtsHctClearToUndef(dst, maxidx);
    dst->num = maxidx + 1;
  }
  else if (dst->capacity == 0 && dst->num == 0)
  {
    if (vtype == 0)
      vtype = HCT_TYPE_MIXED;
    dst->type  = vtype;
    dst->flags = HtsHctFlagsFor(vtype);
  }
  else if (dst->num <= maxidx)
  {
    if (vtype != HCT_TYPE_MIXED && maxidx > 0 && dst->num == 0)
      dst->type = vtype;
    err = HctResizeArray(proc, dst, dst->type, maxidx + 1, 4);
    if (err != H_MSG_OK)
      goto fail;
  }

  step = (vcount > 1) ? 1 : 0;
  for (i = 0; i < count; i++)
  {
    INT4_8 idx;
    INT4_8 vidx = (step != 0) ? i : 0;

    if (indices->type == HCT_TYPE_LONG)
      idx = (indices->capacity == 0)
              ? indices->value.l : ((INT4_8 const*)indices->elem.p)[i];
    else
      idx = (INT4_8)((indices->capacity == 0)
                       ? indices->value.d : ((double const*)indices->elem.p)[i]);
    err = HtsHctReplaceOne(proc, dst, idx, values, vidx);
    if (err != H_MSG_OK)
      goto fail;
  }

  if (created != NULL)
  {
    *target = created;
    return H_MSG_OK;
  }
  if (cloned)
  {
    HProcParam* old = *target;

    if (old->capacity != 0)
      HtsHctDropBlock(proc, old);
    memset(old, 0, sizeof *old);
    *old  = tmp;
    old->elem.p = old->capacity != 0 ? tmp.elem.p : old;
  }
  return H_MSG_OK;

fail:
  if (created != NULL)
  {
    if (created->capacity != 0)
      HtsHctDropBlock(proc, created);
    HXFreeGeneral(proc, created);
  }
  if (cloned && tmp.capacity != 0)
    HtsHctDropBlock(proc, &tmp);
  return err;
}

/* HctSetArray @0x874840 (1324 bytes to the last RET).

   Its six parameters line up exactly with HctSetArrayFromCopy, and the body
   starts by releasing whatever the destination already holds:

       proc, dst, srcType (int), srcElem (void *), srcNum (INT4_8), mode (char)

   which is why this forwards. The shipped body inlines a much larger object
   teardown -- it compares the element type table against eight shipped vtables
   and walks a free list under a process wide mutex -- because the shipped runtime
   hands out object references from a shared pool. This tree's tuples own nothing
   but their element block, so HctFreeArray plus HctSetArrayFromCopy is the same
   contract without the pool. */
HLibExport Herror HctSetArray(Hproc_handle proc, HProcParam* dst, int srcType,
                              void const* srcElem, INT4_8 srcNum, int mode)
{
  return HctSetArrayFromCopy(proc, dst, srcType, srcElem, srcNum, mode);
}
