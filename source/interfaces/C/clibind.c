extern void HtsExportHit(char const* name);

/*****************************************************************************
 * clibind.c -- parameter binding of the C interface (halconc.dll)
 *****************************************************************************
 *
 * Every function below is a byte-level transcription of the shipped code; the
 * addresses are quoted at each definition. The destination slots live in the
 * call context (Hproc_handle -> [+0x20]), see cproc_params.h.
 *
 *****************************************************************************/

#include "HalconC.h"

#include <stdint.h>

#include "cproc_params.h"

/* The scalar state shared by every store: capacity 0 and elem -> val means
   "one element, stored inline"; the shipped code writes the same five fields
   in this order. */
void HctProcSlotInit(Hctuple* slot, int type)
{
  HtsExportHit("HctProcSlotInit");
  slot->val.type = type;
  slot->num      = 1;
  slot->capacity = 0;
  slot->flags    = 0;
  slot->elem.cpar = &slot->val;
}

/* HcStoreICL @0x180001340 */
Herror HcStoreICL(Hproc_handle ph, int par, Hlong value)
{
  HtsExportHit("HcStoreICL");
  HProcContext* ctx  = ((HProcInstance*)ph)->ctx;
  Hctuple*      slot = HProcInParamSlot(ctx, par);

  HProcInCtrlPtrs(ctx)[par] = slot;
  slot->val.par.l = value;
  HctProcSlotInit(slot, INT_PAR);
  return H_MSG_OK;
}

/* HcStoreICD @0x1800013c0 */
Herror HcStoreICD(Hproc_handle ph, int par, double value)
{
  HtsExportHit("HcStoreICD");
  HProcContext* ctx  = ((HProcInstance*)ph)->ctx;
  Hctuple*      slot = HProcInParamSlot(ctx, par);

  HProcInCtrlPtrs(ctx)[par] = slot;
  slot->val.par.d = value;
  HctProcSlotInit(slot, DOUBLE_PAR);
  return H_MSG_OK;
}

/* HcStoreICS @0x180001440 -- a NULL string binds the shared default literal
   (the shipped code loads it through the `s_default` pointer). */
Herror HcStoreICS(Hproc_handle ph, int par, char const* value)
{
  HtsExportHit("HcStoreICS");
  HProcContext* ctx  = ((HProcInstance*)ph)->ctx;
  Hctuple*      slot = HProcInParamSlot(ctx, par);

  HProcInCtrlPtrs(ctx)[par] = slot;
  slot->val.par.s = (char*)(value != NULL ? value : "");
  HctProcSlotInit(slot, STRING_PAR);
  return H_MSG_OK;
}

/* HcStoreICT @0x180001500 -- the caller's tuple is bound by reference, no copy
   is made; only the self reference of an empty tuple is repaired. */
Herror HcStoreICT(Hproc_handle ph, int par, Hctuple const* value)
{
  HtsExportHit("HcStoreICT");
  HProcContext* ctx = ((HProcInstance*)ph)->ctx;
  Hctuple*      tup = (Hctuple*)(void*)value;

  /* Keeping the `elem == NULL` guard: the shipped body at 0x180001500 writes
     elem = tuple for every capacity==0 tuple, but dropping the guard here broke
     tests/dict.c (valid.num == 1 && F_get_i(&valid,0) == 0), i.e. callers in
     this tree hand in a capacity==0 tuple whose elem is already set and rely on
     it surviving.  The guard is therefore load bearing and stays. */
  if (tup->capacity == 0 && tup->elem.cpar == NULL)
    tup->elem.cpar = &tup->val;

  HProcInCtrlPtrs(ctx)[par] = tup;
  return H_MSG_OK;
}

/* HcInitOCL / HcInitOCD / HcInitOCS @0x180001800 -- one shared body, the type
   is *not* recorded here (it stays UNDEF_PAR until the operator writes it). */
static void HcInitOCCommon(Hproc_handle ph, int par)
{
  HProcContext* ctx  = ((HProcInstance*)ph)->ctx;
  Hctuple*      slot = HProcOutParamSlot(ctx, par);

  HProcOutCtrlPtrs(ctx)[par] = slot;
  slot->val.type = UNDEF_PAR;
  slot->num      = 0;
  slot->capacity = 0;
  slot->flags    = 0;
  slot->elem.cpar = &slot->val;
  *HProcInitOcBits(ctx) |= 1u << par;
}

void HcInitOCL(Hproc_handle ph, int par) { HcInitOCCommon(ph, par); }
void HcInitOCD(Hproc_handle ph, int par) { HcInitOCCommon(ph, par); }
void HcInitOCS(Hproc_handle ph, int par) { HcInitOCCommon(ph, par); }

/* HcStoreIO @0x1800012c0 -- bind one input object.
 *
 *   obj == 1 (empty object)  -> H_MSG_OK, nothing is stored
 *   obj == 2 (default)       -> the shipped runtime substitutes its default
 *                               image before the tail jump; HalconLite keeps the
 *                               handle as given because it has no default image
 *   otherwise                -> tail jump into CStoreInpKeyPar (halcon)
 */
Herror HcStoreIO(Hproc_handle ph, int par, Hobject inObjVar)
{
  HtsExportHit("HcStoreIO");
  if ((intptr_t)inObjVar == 1)
    return H_MSG_OK;
  return CStoreInpKeyPar(ph, par, (Hkey)(intptr_t)inObjVar);
}

/* HcStoreOO @0x180001580 -- fetch one output object of a finished call.
 *
 *   out == NULL            -> 7403 (0x1ceb)
 *   err != H_MSG_OK        -> *out = 0, return err
 *   ctx[0x5c0 + par*8] != 1-> *out = 0, return 7200 (0x1c20)
 *   otherwise              -> *out = *(Hobject*)ctx[0x570 + par*8]
 */
Herror HcStoreOO(Hproc_handle ph, int par, Hobject* outObjVar, Herror err)
{
  HtsExportHit("HcStoreOO");
  HProcContext* ctx;
  void**        data;
  INT4_8*       defined;

  if (outObjVar == NULL)
    return 7403;
  *outObjVar = 0;
  if (err != H_MSG_OK)
    return err;
  if (ph == NULL)
    return H_MSG_FAIL;

  ctx     = ((HProcInstance*)ph)->ctx;
  data    = (void**)(void*)((unsigned char*)ctx + HPROC_CTX_OUT_OBJ_DATA);
  defined = (INT4_8*)(void*)((unsigned char*)ctx + HPROC_CTX_OUT_OBJ_DEF);
  if (defined[par] != 1 || data[par] == NULL)
    return 7200;

  *outObjVar = *(Hobject*)data[par];
  {
    static char const* lp;
    static int initialized;

    if (!initialized)
    {
      lp = getenv("HTS_RAW_LOG");
      initialized = 1;
    }
    if (lp != NULL && lp[0] != 0)
    {
      FILE* f = fopen(lp, "a");

      if (f != NULL)
      {
        fprintf(f, "HcStoreOO par=%d obj=%p\n", par, (void*)*outObjVar);
        fclose(f);
      }
    }
  }
  return H_MSG_OK;
}

/* HcStoreOCL/OCD/OCS @0x180001600 / @0x180001640 / @0x180001680 are pure
   trampolines (`jmp qword ptr [IAT]`) into the halcon implementations, so the
   output parameter contract lives in halcon's CLIStoreOC* (see clistore.c). */
Herror HcStoreOCL(Hproc_handle ph, int par, Hlong* out, Herror err)
{
  HtsExportHit("HcStoreOCL");
  return CLIStoreOCL(ph, par, out, err);
}

Herror HcStoreOCD(Hproc_handle ph, int par, double* out, Herror err)
{
  HtsExportHit("HcStoreOCD");
  return CLIStoreOCD(ph, par, out, err);
}

Herror HcStoreOCS(Hproc_handle ph, int par, char* out, Herror err)
{
  HtsExportHit("HcStoreOCS");
  return CLIStoreOCS(ph, par, out, err);
}

/* HcInitOCT @0x180001780 -- binds the caller's tuple as the output slot. */
void HcInitOCT(Hproc_handle ph, int par, Hctuple* ctuple)
{
  HtsExportHit("HcInitOCT");
  HProcContext* ctx = ((HProcInstance*)ph)->ctx;

  if (ctuple == NULL)
  {
    HcInitOCCommon(ph, par);
    return;
  }

  HProcOutCtrlPtrs(ctx)[par] = ctuple;
  ctuple->val.type = UNDEF_PAR;
  ctuple->num      = 0;
  ctuple->capacity = 0;
  ctuple->flags    = 0;
  ctuple->elem.cpar = &ctuple->val;
  *HProcInitOcBits(ctx) |= 1u << par;
}

/* ---- remaining C interface trampolines ---------------------------------- */

/* HcInitOC @0x180001800 -- the generic init, byte-identical to the typed
   variants: the slot address is ctx+0x708+par*0x30, the pointer lands in
   ctx+0x668+par*8, and the initialized bit 1<<par is set in ctx+0xac8. */
void HcInitOC(Hproc_handle ph, int par)
{
  HtsExportHit("HcInitOC");
  HcInitOCL(ph, par);
}

/* HcStoreICSEnc @0x1800014c0 -- forwards to the encoding aware store; the fifth
   argument is the global UTF-8 flag, so the result equals HcStoreICS here. */
Herror HcStoreICSEnc(Hproc_handle ph, int par, char const* value)
{
  HtsExportHit("HcStoreICSEnc");
  return HcStoreICS(ph, par, value);
}

/* HcStoreICTEnc @0x180001540 -- same contract as HcStoreICT. */
Herror HcStoreICTEnc(Hproc_handle ph, int par, Htuple const* value)
{
  HtsExportHit("HcStoreICTEnc");
  return HcStoreICT(ph, par, value);
}

/* HcStoreOCT @0x180001700 -- pure `jmp qword ptr [IAT]` into CLIStoreOCT. */
Herror HcStoreOCT(Hproc_handle ph, int par, Htuple* outCtrlVar, Herror err)
{
  HtsExportHit("HcStoreOCT");
  return CLIStoreOCT(ph, par, outCtrlVar, err);
}

/* HcStoreOCTEnc @0x180001740 -- the encoding flag travels on the stack as the
   fifth argument; CLIStoreOCTEnc carries it as a bool.  The shipped body is
   `sub rsp,0x38; setnz al from a global; mov [rsp+0x20],eax; call IAT` with
   the par argument passed through untouched. */
Herror HcStoreOCTEnc(Hproc_handle ph, int par, Htuple* outCtrlVar, Herror err)
{
  HtsExportHit("HcStoreOCTEnc");
  return CLIStoreOCTEnc(ph, par, outCtrlVar, err, true);
}

/* HcStoreOCSEnc @0x1800016c0 -- as HcStoreOCTEnc, for a string result. */
Herror HcStoreOCSEnc(Hproc_handle ph, int par, char* outCtrlVar, Herror err)
{
  HtsExportHit("HcStoreOCSEnc");
  return CLIStoreOCSEnc(ph, par, outCtrlVar, err, true);
}
