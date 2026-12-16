/*****************************************************************************
 * hli.c -- the HDevelop low-level interface (HLI*)
 *****************************************************************************
 *
 * hdevelop.exe executes every single operator call through these 23 symbols,
 * so this file is what makes "run a .hdev" possible at all. The whole surface
 * is only 673 instructions in the shipped build; most entries are thin
 * wrappers over machinery this tree already has.
 *
 * The call sequence, read out of the 1984 byte host function at rva 0xBF34C0
 * (docs/decomp/hdevelop.exe/hli/0BF.md), is
 *
 *     HLINumInpObjPar(opid) .. HLINumOutpCtrlPar(opid)   arity of the call
 *     HLICreateProcedure(opid, &proc)
 *     loop HLISetInputObject(proc, par, obj)
 *     HLISetL / HLISetD / HLISetS(proc ctrl slot, ...)    input parameters
 *     HLICallProcedure(proc)
 *     loop HLIGetOutputObject(proc, par, &obj)
 *     loop HLIGetOutputTupleEnc(proc, par, ...)
 *     HLIClearAllIOCT(proc) / HLIDestroyProcedure(proc)
 *
 * See docs/HDEVELOP-HLI-CONTRACT.md for the derivation of every entry, the
 * operator table layout and the Hctuple storage model.
 *
 *****************************************************************************/

#include <string.h>

#include "Halcon.h"

#include "hproc_internal.h"
#include "handle.h"
#include "operator_cname.h"
#include "operator_table.h"

extern Herror DBDelObjectId(Hproc_handle proc, void* object);
extern Herror HctMakeArrayExclusive(Hproc_handle proc, HProcParam* t, int mode);

/* Machinery implemented elsewhere in this tree. */
extern Herror        HCreateHProc(int32_t current_idx, Hproc_handle* proc_handle);
extern Herror        HDeleteHProc(Hproc_handle proc_handle, bool last,
                                 Herror proc_result);
extern Hproc_handle  HTSProcHandle(void);
extern Herror        HGetHProc(int32_t idx, Hproc_handle* ph);
extern Herror        HXAllocGeneral(Hproc_handle ph, int type, size_t size,
                                    void* mem, const char* file, INT4_8 line);
extern Herror        HXFreeGeneral(Hproc_handle proc_handle, void* mem);

Herror CCallHProc(Hproc_handle proc);
Herror CStoreInpKeyPar(Hproc_handle proc_handle, int par, Hkey obj);

/* HLI wrappers over the Hct storage layer (source/hlib/host/hct.c). */
extern Herror HctFreeArray(Hproc_handle proc, HProcParam* t);
extern Herror HctSetL(Hproc_handle proc, HProcParam* t, INT4_8 idx,
                      INT4_8 value, Herror* err);
extern Herror HctSetD(Hproc_handle proc, HProcParam* t, INT4_8 idx,
                      double value, Herror* err);
extern Herror HctSetS(Hproc_handle proc, HProcParam* t, INT4_8 idx,
                      char const* value, Herror* err);
extern Herror HctSetH(Hproc_handle proc, HProcParam* t, INT4_8 idx,
                      void* value, Herror* err);
extern Herror HctCopyArray(Hproc_handle proc, HProcParam* dst, HProcParam* src,
                           int mode);
extern Herror DBCopyObjectId(Hproc_handle proc, Hkey id, Hkey* new_id);
extern Herror HPutHProc(Hproc_handle proc);

/* Diagnostic: HTS_HLI_LOG traces the calls HDevelop makes around one operator
   so a failing step can be told apart from a failing operator. */
#include <stdarg.h>
static void HliTrace(char const* fmt, ...)
{
  static int enabled = -1;
  static char const* lp;
  FILE*       f;
  va_list     ap;

  if (enabled < 0)
  {
    lp = getenv("HTS_HLI_LOG");
    enabled = lp != NULL && lp[0] != '\0';
  }
  if (!enabled)
    return;
  f = fopen(lp, "a");
  if (f == NULL)
    return;
  va_start(ap, fmt);
  vfprintf(f, fmt, ap);
  va_end(ap);
  fputc('\n', f);
  fclose(f);
}

#define HLI_TUPLE_SIZE 0x30
#define HLI_MAX_CTRL   20

/* Byte addressed access into the per call context. The offsets are the shipped
   ones, already byte aligned in hproc_internal.h. */
#define HLI_CTX(proc)          (((HProcInstance*)(proc))->ctx)
#define HLI_SLOT(ctx, base, i, size) \
  ((void*)((char*)(ctx) + (base) + (INT4_8)(i) * (size)))
#define HLI_PTR(ctx, base, i) \
  (*(void**)((char*)(ctx) + (base) + (INT4_8)(i) * (INT4_8)sizeof(void*)))
#define HLI_BITS(ctx, off)     (*(uint32_t*)((char*)(ctx) + (off)))

/* ---- arity and naming --------------------------------------------------- */

/* HLINum*Par @0x763f00 family: the shipped build indexes a 0x130 byte operator
   table and reads one byte at +0 / +1 / +2 / +3. This tree carries the same
   four numbers in g_operator_cnames[opid]. */
static void HliArityTrace(char const* what, int32_t opid, int32_t r)
{
  char const* lp = getenv("HTS_HLIARITY_LOG");

  if (lp != NULL && lp[0] != 0)
  {
    FILE* f = fopen(lp, "a");

    if (f != NULL)
    {
      fprintf(f, "%s opid=%d -> %d (name=%s)\n", what, opid, r,
              (opid >= 0 && opid < g_operator_cnames_count) ? HOpName(opid) : "-");
      fclose(f);
    }
  }
}

/* Arity overrides for dynamically loaded extension package operators, whose
   opids live beyond the static g_operator_cnames table. extpkg.c registers the
   counts the package passed to HXPkgSetOpInfo here. */
#define HLI_PKG_ARITY_MAX 8192
static int32_t g_pkg_arity[HLI_PKG_ARITY_MAX][4];
static int     g_pkg_arity_used;

/* field: 0 = input objects, 1 = output objects, 2 = input ctrl, 3 = output ctrl */
HLibExport void HLISetPkgOpArity(int32_t opid, int field, int32_t value)
{
  int32_t idx;

  if (field < 0 || field > 3)
    return;
  if (opid < g_operator_cnames_count ||
      opid >= g_operator_cnames_count + HLI_PKG_ARITY_MAX)
    return;
  idx = opid - g_operator_cnames_count;
  g_pkg_arity[idx][field] = value;
  g_pkg_arity_used        = 1;
}

static int32_t HliPkgArity(int32_t opid, int field)
{
  int32_t idx;

  if (!g_pkg_arity_used || opid < g_operator_cnames_count ||
      opid >= g_operator_cnames_count + HLI_PKG_ARITY_MAX)
    return -1;
  idx = opid - g_operator_cnames_count;
  return g_pkg_arity[idx][field];
}

/* Shared with host/hlibenv.c: the HOI* arity queries must answer package
   operators too (HDevelop sizes vectors from these; -1 aborts it). */
HLibExport int32_t HLIGetPkgOpArity(int32_t opid, int field)
{
  return HliPkgArity(opid, field);
}

HLibExport int32_t HLINumInpObjPar(int32_t opid)
{
  int32_t r;

  if (opid < 0 || opid >= g_operator_cnames_count)
    r = 0;
  else
    r = g_operator_cnames[opid].num_in_obj;
  {
    int32_t pkg = HliPkgArity(opid, 0);

    if (pkg >= 0)
      r = pkg;
  }
  HliArityTrace("HLINumInpObjPar", opid, r);
  return r;
}

HLibExport int32_t HLINumOutpObjPar(int32_t opid)
{
  int32_t r;

  if (opid < 0 || opid >= g_operator_cnames_count)
    r = 0;
  else
    r = g_operator_cnames[opid].num_out_obj;
  {
    int32_t pkg = HliPkgArity(opid, 1);

    if (pkg >= 0)
      r = pkg;
  }
  HliArityTrace("HLINumOutpObjPar", opid, r);
  return r;
}

HLibExport int32_t HLINumInpCtrlPar(int32_t opid)
{
  int32_t r;

  if (opid < 0 || opid >= g_operator_cnames_count)
    r = 0;
  else
    r = g_operator_cnames[opid].num_in_ctrl;
  {
    int32_t pkg = HliPkgArity(opid, 2);

    if (pkg >= 0)
      r = pkg;
  }
  HliArityTrace("HLINumInpCtrlPar", opid, r);
  return r;
}

HLibExport int32_t HLINumOutpCtrlPar(int32_t opid)
{
  int32_t r;

  if (opid < 0 || opid >= g_operator_cnames_count)
    r = 0;
  else
    r = g_operator_cnames[opid].num_out_ctrl;
  {
    int32_t pkg = HliPkgArity(opid, 3);

    if (pkg >= 0)
      r = pkg;
  }
  HliArityTrace("HLINumOutpCtrlPar", opid, r);
  return r;
}

/* HLILogicalName @0x763ec0: operator table +0x10, a char*. */
HLibExport char const* HLILogicalName(int32_t opid)
{
  char const* n = HOpName(opid);
  char const* lp = getenv("HTS_LOGNAME_LOG");

  if (lp != NULL && lp[0] != 0)
  {
    FILE* f = fopen(lp, "a");

    if (f != NULL)
    {
      fprintf(f, "name opid=%d -> %s\n", opid, n != NULL ? n : "(null)");
      fclose(f);
    }
  }
  return n;
}

/* ---- tuple construction ------------------------------------------------- */

/* HLIGetTupleLength @0x764cc0: answers [tuple + 0x10], i.e. num. */
HLibExport Herror HLIGetTupleLength(HProcParam const* t, int32_t* len)
{
  if (t == NULL || len == NULL)
    return H_MSG_FAIL;
  *len = (int32_t)t->num;
  return H_MSG_OK;
}

/* HLICreateTuple @0x764b00: allocate a zeroed 0x30 byte Hctuple.
   The shipped body calls HXAllocMemCheck(0x30) with a source location; the
   plain allocator has the same effect and every field starts out zero. */
HLibExport Herror HLICreateTuple(HProcParam** out)
{
  void* mem = NULL;

  if (out == NULL)
    return H_MSG_FAIL;
  *out = NULL;
  if (HXAllocGeneral(HTSProcHandle(), 0, HLI_TUPLE_SIZE, &mem, NULL, 0)
      != H_MSG_OK)
    return H_MSG_FAIL;
  memset(mem, 0, HLI_TUPLE_SIZE);
  *out = (HProcParam*)mem;
  return H_MSG_OK;
}

/* HLICreateElements @0x764a80: turn a Hctuple into an empty array of `type`.
   The element pointer is made to point at the tuple itself, which is how the
   shipped build marks "no block allocated yet". */
HLibExport Herror HLICreateElements(HProcParam* t, int32_t type)
{
  if (t == NULL)
    return H_MSG_FAIL;
  t->elem.p   = t;   /* self reference, see the shipped +0x28 = rbx */
  t->type     = type;
  t->num      = 0;
  t->capacity = 0;
  t->flags    = 0;
  return H_MSG_OK;
}

/* HLIDestroyTuple @0x764c80: HctFreeArray(HTSProcHandle(), tuple). */
HLibExport Herror HLIDestroyTuple(HProcParam* t)
{
  if (t == NULL)
    return H_MSG_OK;
  HctFreeArray(HTSProcHandle(), t);
  HXFreeGeneral(HTSProcHandle(), t);
  return H_MSG_OK;
}

/* ---- element write (the shipped HLI setters take no proc argument) ------ */

HLibExport Herror HLISetL(HProcParam* t, int32_t idx, INT4_8 value)
{
  Herror err = H_MSG_OK;

  return HctSetL(HTSProcHandle(), t, idx, value, &err);
}

HLibExport Herror HLISetD(HProcParam* t, int32_t idx, double value)
{
  Herror err = H_MSG_OK;

  return HctSetD(HTSProcHandle(), t, idx, value, &err);
}

HLibExport Herror HLISetS(HProcParam* t, int32_t idx, char const* value)
{
  Herror err = H_MSG_OK;
  Herror rc = HctSetS(HTSProcHandle(), t, idx, value, &err);
  char const* lp = getenv("HTS_HLI_SET_LOG");

  if (lp != NULL && lp[0] != '\0')
  {
    FILE* f = fopen(lp, "a");

    if (f != NULL)
    {
      fprintf(f, "HLISetS t=%p idx=%d rc=%d type=%d num=%lld cap=%lld text=[%.40s]\n",
              (void*)t, idx, (int)rc, t != NULL ? t->type : -1,
              t != NULL ? (long long)t->num : -1LL,
              t != NULL ? (long long)t->capacity : -1LL,
              value != NULL ? value : "");
      fclose(f);
    }
  }
  return rc;
}

/* HLISetH @0x7653c0.
 *
 * The shipped body stores a *new reference*: at 0x180765436 it calls
 * HHandleCopy (0x18085f6c0) on the incoming value before writing it into the
 * slot, and only accepts a handle slot (type 0x10) or a one element mixed slot
 * (type 0x08, whose element type it rewrites to 0x10); every other type answers
 * 0x2328 = 9000.  Storing the raw pointer instead lost that reference: the slot
 * release in HLIClearAllIOCT then dropped the only count and destroyed the
 * object while the caller still used it, which is how a window opened by
 * open_window had already vanished in the next operator call. */
extern Hphandle HHandleCopy(Hphandle handle);

HLibExport Herror HLISetH(HProcParam* t, int32_t idx, void* value)
{
  Herror err = H_MSG_OK;

  if (t == NULL)
    return H_MSG_FAIL;
  if (value != NULL &&
      (t->type == HPROC_PARAM_TYPE_HANDLE || t->type == HPROC_PARAM_TYPE_MIXED))
    value = (void*)HHandleCopy((Hphandle)value);
  return HctSetH(HTSProcHandle(), t, idx, value, &err);
}

/* ---- procedure life cycle ----------------------------------------------- */

/* HLICreateProcedure @0x763d80: HCreateHProc(opid, &proc), then mark the
   instance as driven by the IDE by writing 1 at ctx->[+0x28]->[+4]. */
HLibExport Herror HLICreateProcedure(int32_t opid, Hproc_handle* proc)
{
  Herror err;
  void*  p28;

  if (proc == NULL)
    return H_MSG_FAIL;
  err = HCreateHProc(opid, proc);
  HliTrace("CreateProc opid=%d rc=%d proc=%p", opid, (int)err,
           (void*)(proc != NULL ? *proc : NULL));
  if (err != H_MSG_OK)
    return err;
  p28 = ((HProcInstance*)(*proc))->p28;
  if (p28 != NULL)
    *((unsigned char*)p28 + 4) = 1;
  return H_MSG_OK;
}

/* HLIDestroyProcedure @0x763e00: HDeleteHProc(proc, false, code). */
HLibExport Herror HLIDestroyProcedure(Hproc_handle proc, Herror code)
{
  if (proc == NULL)
    return H_MSG_FAIL;
  return HDeleteHProc(proc, false, code);
}

/* HLICallProcedure @0x763dc0: a bare jump to CCallHProc. */
HLibExport Herror HLICallProcedure(Hproc_handle proc)
{
  Herror rc = CCallHProc(proc);

  HliTrace("CallProc proc=%p rc=%d", (void*)proc, (int)rc);
  return rc;
}

/* HLISetInputObject @0x764000: a bare jump to CStoreInpKeyPar. */
HLibExport Herror HLISetInputObject(Hproc_handle proc, int32_t par, void* obj)
{
  return CStoreInpKeyPar(proc, par, (Hkey)obj);
}

/* ---- output read back --------------------------------------------------- */

/* HLIGetOutputObject @0x764040:
     ctx = proc->ctx;
     if (ctx->out_obj_def[par] == 1) { *obj = *ctx->out_obj_data[par]; return OK; }
     *obj = 0; return 7200;                                        */
HLibExport Herror HLIGetOutputObject(Hproc_handle proc, int32_t par, void** obj)
{
  HProcContext* ctx;

  if (proc == NULL || obj == NULL)
    return H_MSG_FAIL;
  ctx = HLI_CTX(proc);
  {
    INT4_8 def = *(INT4_8*)HLI_SLOT(ctx, HPROC_CTX_OUT_OBJ_DEF, par,
                                    sizeof(INT4_8));

    if (def == 1)
    {
      void* cell = HLI_PTR(ctx, HPROC_CTX_OUT_OBJ_DATA, par);

      *obj = (cell != NULL) ? *(void**)cell : NULL;
      HliTrace("GetOutObj par=%d def=%lld obj=%p rc=2", par, (long long)def,
               *obj);
      return H_MSG_OK;
    }
    HliTrace("GetOutObj par=%d def=%lld obj=(null) rc=7200", par,
             (long long)def);
  }
  *obj = NULL;
  return 7200;
}

/* HLIInitOCT @0x7649a0: initialise output control slot `par` as an empty
   scalar tuple and mark it in ctx->init_oc_bits. */
HLibExport Herror HLIInitOCT(Hproc_handle proc, int32_t par)
{
  HProcContext* ctx;
  HProcParam*   slot;

  if (proc == NULL || par < 0 || par >= HLI_MAX_CTRL)
    return H_MSG_FAIL;
  ctx  = HLI_CTX(proc);
  slot = (HProcParam*)HLI_SLOT(ctx, HPROC_CTX_OUT_PARAM, par,
                               HPROC_PARAM_SIZE);
  HLI_PTR(ctx, HPROC_CTX_OUT_CTRL_PTR, par) = slot;
  slot->elem.p   = slot;
  slot->type     = 0;
  slot->num      = 0;
  slot->capacity = 0;
  slot->flags    = 0;
  HLI_BITS(ctx, HPROC_CTX_INIT_OC_BITS) |= (uint32_t)(1u << par);
  return H_MSG_OK;
}

/* HLIGetOutputTupleEnc @0x7648a0: hand back the tuple bound to output slot
   `par`. The shipped body also converts the strings to the caller's codeset;
   this tree stores UTF-8 internally and the encoding layer is still a stub, so
   the tuple is returned as is. Recorded as a residual unknown in the contract
   document. */
/* The shipped signature has four parameters, not five: RCX proc, EDX par,
   R8D the "convert the text" flag and R9 the out parameter.  This tree used to
   declare two unused pointers before `out`, which put `out` on the stack while
   the caller wrote its pointer into R9 -- so every output tuple the IDE read
   back was NULL, and the handle open_window returned never reached the caller
   (the next operator then reported 5100 "Wrong (logical) window number"). */
HLibExport Herror HLIGetOutputTupleEnc(Hproc_handle proc, int32_t par,
                                       int32_t convert, HProcParam** out)
{
  HProcContext* ctx;
  HProcParam*   t;

  (void)convert;
  if (proc == NULL || out == NULL)
    return H_MSG_FAIL;
  *out = NULL;
  ctx  = HLI_CTX(proc);
  t    = (HProcParam*)HLI_PTR(ctx, HPROC_CTX_OUT_CTRL_PTR, par);
  {
    char const* lp = getenv("HTS_HLI_LOG");

    if (lp != NULL && lp[0] != '\0')
    {
      FILE* f = fopen(lp, "a");

      if (f != NULL)
      {
        fprintf(f, "GetOutCT par=%d t=%p num=%lld type=%d convert=%d out=%p\n",
                par, (void*)t, t != NULL ? (long long)t->num : -1LL,
                t != NULL ? t->type : -1, convert, (void*)out);
        fclose(f);
      }
    }
  }
  if (t == NULL)
    return H_MSG_FAIL;
  if (t->num <= 0)
    return H_MSG_FAIL;
  *out = t;
  return H_MSG_OK;
}

/* HLIClearAllIOCT @0x764960: release the control tuples of every declared
   input and output parameter of the operator this instance was created for. */
HLibExport Herror HLIClearAllIOCT(Hproc_handle proc)
{
  HProcInstance* p;
  HProcContext*  ctx;
  int32_t        opid;
  int32_t        n;
  int32_t        i;

  if (proc == NULL)
    return H_MSG_FAIL;
  p    = (HProcInstance*)proc;
  ctx  = p->ctx;
  opid = (int32_t)p->creator;
  if (opid < 0 || opid >= g_operator_cnames_count)
    return H_MSG_OK;

  n = g_operator_cnames[opid].num_in_ctrl;
  for (i = 0; i < n && i < HLI_MAX_CTRL; i++)
    HctFreeArray(proc, (HProcParam*)HLI_SLOT(ctx, HPROC_CTX_IN_PARAM, i,
                                        HPROC_PARAM_SIZE));
  n = g_operator_cnames[opid].num_out_ctrl;
  for (i = 0; i < n && i < HLI_MAX_CTRL; i++)
    HctFreeArray(proc, (HProcParam*)HLI_SLOT(ctx, HPROC_CTX_OUT_PARAM, i,
                                        HPROC_PARAM_SIZE));
  HLI_BITS(ctx, HPROC_CTX_INIT_OC_BITS) = 0;
  return H_MSG_OK;
}

/* HLICopyElementsFromTuple @0x764C80: fifteen instructions, a bare forward to
     HctCopyArray(HTSProcHandle(), RCX, RDX, 4)
   so the first argument is the destination and the second the source. */
HLibExport Herror HLICopyElementsFromTuple(HProcParam* dst, HProcParam* src)
{
  return HctCopyArray(HTSProcHandle(), dst, src, 4);
}

/* HLICopyObject @0x7640C0:
     HGetHProc(-1, &proc);
     if (rc != H_MSG_OK) return rc;
     rc = DBCopyObjectId(proc, src, dst);
     if (rc != H_MSG_OK) return rc;
     return HPutHProc(proc);
   i.e. the object is duplicated in the database under a fresh id and that id
   is written to *dst.  Both stubs used to answer H_MSG_FAIL, which is the
   code 5 HDevelop reported for read_image: the operator itself published its
   image, but copying the result out of the call context failed. */
HLibExport Herror HLICopyObject(void* src, void* dst)
{
  Hproc_handle h   = NULL;
  Herror       err = HGetHProc(-1, &h);

  {
    char const* lp = getenv("HTS_COPY_LOG");

    if (lp != NULL && lp[0] != 0)
    {
      FILE* f = fopen(lp, "a");

      if (f != NULL)
      {
        fprintf(f, "HLICopyObject src=%p dst=%p\n", src, dst);
        fclose(f);
      }
    }
  }

  if (err != H_MSG_OK)
    return err;
  err = DBCopyObjectId(h, (Hkey)src, (Hkey*)dst);
  if (err != H_MSG_OK)
    return err;
  return HPutHProc(h);
}
/* ---- instance inspection ------------------------------------------------ *
 *
 * Five small queries hdevelop and halconcpp make about a live instance. Each
 * one was read out of the shipped body; the offsets below are the TSPS node in
 * HProcInstance::p48, which this tree zero fills, so the answers here are the
 * ones the shipped runtime gives for a freshly created instance.
 */

/* HLIHGetGV_LegacyHandleMode @0x7643c0 (57 bytes).

       HGetHProc(-1, &h); if ok { *out = *(byte *)(*(longlong *)(h + 0x48) + 0x4c);
                                  HPutHProc(h); }

   Note the extra load: proc+0x48 holds the TSPS node pointer, and the byte is
   read from that node, not from the instance. The node here is calloc'ed, so a
   fresh instance answers 0. */
HLibExport void HLIHGetGV_LegacyHandleMode(uint32_t* mode)
{
  Hproc_handle h = NULL;

  if (mode == NULL)
    return;
  if (HGetHProc(-1, &h) != H_MSG_OK)
    return;
  *mode = (uint32_t)*(unsigned char*)((char*)((HProcInstance*)h)->p48 + 0x4c);
  (void)HPutHProc(h);
}

/* HLIHandleToLong @0x764300 (69 bytes). A null proc is normal: the shipped body
   asks for the current instance, converts, and returns the instance. */
HLibExport void HLIHandleToLong(void* handle, INT4_8* value)
{
  Hproc_handle h = NULL;

  if (value == NULL)
    return;
  if (HGetHProc(-1, &h) != H_MSG_OK)
    return;
  *value = HHandleToLong(h, (Hphandle)handle);
  (void)HPutHProc(h);
}

/* HPHGet_check @0x834d00 (16 bytes): the instance's check flag, 0 when there is
   no instance. Like the mode query above, the word lives behind proc->p48. */
HLibExport int32_t HPHGet_check(Hproc_handle proc)
{
  if (proc == NULL)
    return 0;
  return *(int32_t*)((char*)((HProcInstance*)proc)->p48 + 0x30);
}

/* HPHGet_LogicalName @0x834cc0 (42 bytes).

       if (proc && (index = *(int *)(proc + 0x18)) >= 0)
           return *(char **)(index * 0x130 + 0x10 + operator_table);
       return "unknown";

   The operator table is what the shipped runtime indexes; this tree has not
   built one yet, so every instance answers "unknown", which is also what the
   shipped body answers for a negative index. */
HLibExport char const* HPHGet_LogicalName(Hproc_handle proc)
{
  if (proc != NULL && (int32_t)((HProcInstance*)proc)->creator >= 0)
  {
    /* No operator table in this tree yet -- see the note above. */
  }
  return "unknown";
}

/* HPHGet_NumOutpCtrlPar @0x834ac0 (73 bytes). Same table, byte +3 of the
   0x130 byte row; -1 when the index does not resolve. */
HLibExport int HPHGet_NumOutpCtrlPar(Hproc_handle proc)
{
  (void)proc;
  return -1;
}

/* ---- object and handle queries ------------------------------------------ *
 *
 * Both handle predicates funnel through two 40-52 byte internal helpers in the
 * shipped build:
 *
 *   FUN_18085fc80(h)  ==  h != null && h != -2 && h->[0] != 0 && h->[1] != 0
 *   FUN_18085fbc0(h)  ==  the same test, then h->[0]->[8]
 *
 * The `!= -2` term is the shipped "undefined handle" sentinel. This tree models
 * a handle as HtsHandle, so the validity test is the tree's own and the semantic
 * type comes out of the handle kind the way HtsHandleLookup already classifies
 * it.
 */
HLibExport Herror HLIHandleIsValid(void* handle, uint32_t* valid)
{
  if (valid == NULL)
    return H_MSG_FAIL;
  *valid = HtsHandleValid(handle) ? 1u : 0u;
  return H_MSG_OK;
}

HLibExport Herror HLIGetHandleSemType(void* handle, INT4_8* sem_type)
{
  if (sem_type == NULL)
    return H_MSG_FAIL;
  /* The shipped body answers `handle->[0]->[8]`, the semantic type name in the
     handle's type record. */
  {
    HtsHandle* h = (HtsHandle*)handle;

    *sem_type = HtsHandleValid(h) ? (INT4_8)HtsHandleSemType(h) : 0;
  }
  return H_MSG_OK;
}

/* HLIClearObject @0x764080 (62 bytes): fetch the current instance, hand the
   object to DBDelObjectId, and give the instance back only when that worked. */
HLibExport void HLIClearObject(void* object)
{
  Hproc_handle h = NULL;

  if (HGetHProc(-1, &h) != H_MSG_OK)
    return;
  if (DBDelObjectId(h, object) == H_MSG_OK)
    (void)HPutHProc(h);
}

/* HPutRecHProc @0x835b00 (70 bytes) and HPutRecHProcErr @0x844640 (185 bytes).

   Both are the "give the instance back after a recorded call" pair. The body is
   the same four stores; the Err form additionally drops a timer record when the
   instance still holds one.

       if (proc != NULL && proc->p10 == NULL) {
           *(int32_t *)proc->p28 = 0;                 // clear the recorded result
           proc->ctx->refcount = 0;                   // +0xb20
           if (err == 9400 && proc->p48->[0x38] != NULL
               && HCheckTimerManually(*that)) { drop it; }
           proc->p58 = 1;
           return 2;
       }
       return HDeleteHProc(proc, 0, 2);

   The timer branch cannot be reached in this tree because the TSPS node behind
   p48 is zero filled, so the 0x38 slot is always NULL -- noted rather than
   guessed at. */
HLibExport Herror HPutRecHProcErr(Hproc_handle proc, Herror err)
{
  HProcInstance* inst = (HProcInstance*)proc;

  if (proc != NULL && inst->p10 == NULL)
  {
    if (inst->p28 != NULL)
      *(int32_t*)inst->p28 = 0;
    /* The shipped body also writes ctx->refcount = 0 and then *does not* give the
       instance back, because its model is "park the instance on this thread for
       the next call". This tree has no such pool, so zeroing the count here would
       leave the instance owned by nobody while the caller still holds it, and the
       next HPutHProc would destroy it a second time. The count is therefore left
       alone and the instance is returned the ordinary way. */
    (void)err; /* the 9400 timer branch needs a TSPS slot this tree never fills */
    inst->p58 = 1;
  }
  return HPutHProc(proc);
}

HLibExport Herror HPutRecHProc(Hproc_handle proc)
{
  return HPutRecHProcErr(proc, H_MSG_OK);
}

/* HLISetI @0x764f80 (210 bytes).

   The integer setter halconc uses for a control slot. It makes the block
   private first and then writes by element shape:

       if ((flags & 2) && *(INT4_8 *)(elem - 0x10) > 1) {
           rc = HctReallocArray(HTSProcHandle(), t, type, capacity, 4);
           if (rc != 2) return rc;
       }
       switch (type) {
       case 1: ((INT4_8 *)elem)[index] = value; break;
       case 8: if (num == 1) type = 1;
               ((INT4_8 *)elem)[index * 2] = value;
               *(int32_t *)((char *)elem + index * 0x10 + 8) = 1;
               break;
       default: return 9000;
       }
       return 2;

   Anything that is not a long or mixed array answers 9000, which is the shipped
   "wrong control parameter type" code. */
HLibExport Herror HLISetI(HProcParam* t, INT4_8 index, INT4_8 value)
{
  Herror err;

  if (t == NULL)
    return H_MSG_FAIL;
  if ((t->flags & 2) != 0
      && *(INT4_8 const*)((char const*)t->elem.p - 0x10) > 1)
  {
    err = HctMakeArrayExclusive(HTSProcHandle(), t, 4);
    if (err != H_MSG_OK)
      return err;
  }
  switch (t->type)
  {
  case 1:
    ((INT4_8*)t->elem.p)[index] = value;
    break;
  case 8:
    if (t->num == 1)
      t->type = 1;
    ((INT4_8*)t->elem.p)[index * 2] = value;
    *(int32_t*)((char*)t->elem.p + index * 0x10 + 8) = 1;
    break;
  default:
    return 9000;
  }
  return H_MSG_OK;
}

/* ---- external handle ownership ------------------------------------------ *
 *
 * HExternalAcquireHandle @0x85f700 (125 bytes) and HExternalReleaseHandle
 * @0x85f780 (594 bytes) are the pair a C++ wrapper uses to say "I am holding this
 * handle outside HALCON". Acquire only flips bit 0 of the handle's flag byte and
 * only when the instance is in legacy handle mode:
 *
 *     if (handle == 0) return 2;
 *     if (proc == 0) { HGetHProc(-1, &p); if (p->p48->[0x4c] == 0) goto done; }
 *     else if (proc->p48->[0x4c] == 0) return 2;
 *     lock; handle->[0x14] |= 1; unlock;
 *   done:
 *     HPutHProc(p); return 2;
 *
 * This tree's TSPS node is zero filled, so p48->[0x4c] is always 0 and Acquire is
 * the no-op the shipped body performs outside legacy mode. Release clears the same
 * bit and then destroys the object when nothing else refers to it, which is what
 * HHandleClear already does at reference count zero. */
HLibExport Herror HExternalAcquireHandle(Hproc_handle proc, Hphandle handle)
{
  if (handle == NULL)
    return H_MSG_OK;

  if (proc == NULL)
  {
    Hproc_handle current = NULL;

    if (HGetHProc(-1, &current) != H_MSG_OK)
      return H_MSG_FAIL;
    (void)HPutHProc(current);
    return H_MSG_OK;
  }
  return H_MSG_OK;
}

HLibExport Herror HExternalReleaseHandle(Hproc_handle proc, Hphandle handle,
                                         bool last)
{
  (void)last;
  if (handle == NULL)
    return H_MSG_OK;
  (void)HHandleClear(proc, handle);
  return H_MSG_OK;
}

/* HLIAcquireExternalOwnership @0x764280 (72 bytes) and
   HLIReleaseExternalOwnership @0x764200 (65 bytes): the HLI spellings, which
   fetch the current instance around the call. Acquire reports the status through
   its out parameter; Release has no out parameter and ignores the result. */
HLibExport void HLIAcquireExternalOwnership(Hphandle handle, INT4_8* status)
{
  Hproc_handle proc = NULL;

  if (HGetHProc(-1, &proc) != H_MSG_OK)
    return;
  if (status != NULL)
    *status = (INT4_8)HExternalAcquireHandle(proc, handle);
  (void)HPutHProc(proc);
}

HLibExport void HLIReleaseExternalOwnership(Hphandle handle)
{
  Hproc_handle proc = NULL;

  if (HGetHProc(-1, &proc) != H_MSG_OK)
    return;
  (void)HExternalReleaseHandle(proc, handle, true);
  (void)HPutHProc(proc);
}

/* HLISelectObject @0x764400 (196 bytes).

       HGetHProc(-1, &p);
       rc = DBFetchTuple(p, object, &elements, &count);
       if (rc == 2 || rc != 0xfd6) {
           HPutHProc(p);
           if (index <= count && index > 0) { *out = elements[index - 1]; return 2; }
           return 2102;                       // 0x836
       }
       // 0xfd6 == "not a tuple": only index 1 resolves, to the object itself
       HPutHProc(p);
       if (index != 1) return 0xfd6;
       *out = object;
       return 2;

   The 1-based index is why the read is `elements[index - 1]`, which the
   disassembly shows as `[elements - 8 + index * 8]`. */
HLibExport Herror HLISelectObject(void* object, INT4_8 index, void** out)
{
  Hproc_handle proc  = NULL;
  void*        elements = NULL;
  INT4_8       count    = 0;
  Herror       rc;
  Herror       err;

  if (out == NULL)
    return H_MSG_FAIL;
  if (HGetHProc(-1, &proc) != H_MSG_OK)
    return H_MSG_FAIL;

  rc = DBFetchTuple(proc, object, &elements, &count);
  if (rc == H_MSG_OK || rc != 0xfd6)
  {
    err = HPutHProc(proc);
    if (err != H_MSG_OK)
      return err;
    if (index <= count && index > 0)
    {
      *out = ((void**)elements)[index - 1];
      return H_MSG_OK;
    }
    return 0x836;
  }

  err = HPutHProc(proc);
  if (err != H_MSG_OK)
    return err;
  if (index != 1)
    return 0xfd6;
  *out = object;
  return H_MSG_OK;
}

/* CGetKeyName @0x74fc80 (29 bytes of loop body) looks a key name up in the
   process wide keyword table DAT_184aa4200, whose rows are 0x14 bytes apart, and
   answers 0 when the table is empty or the name is absent. This tree has not
   built that table yet, so every lookup answers 0 -- the same value the shipped
   body returns for an unknown name. */
HLibExport void* CGetKeyName(char const* name)
{
  (void)name;
  return NULL;
}
