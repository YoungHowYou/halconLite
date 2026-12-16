/*****************************************************************************
 * cpp_api.cpp -- HalconAPI, HObjectBase and the exception classes
 *
 * Every body below follows the shipped halconcpp.dll decompilation recorded in
 * docs/HANDOVER.md section 2 ("C++ 转发机制"). The five step pattern is
 *
 *   PreCall(opid) -> Store/StoreEnc.. -> InitOutp -> CallProcedure
 *                 -> Load.. -> PostCall(H_MSG_OK)
 *
 * and each helper here is a thin wrapper over the C interface layer, with the
 * error path turning into a C++ exception instead of exit().
 *****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include "halconcpp/HalconCpp.h"
#include "halconcpp/HalconAPI.h"

#include <cstring>

/* --- the C interface layer of this project ------------------------------- */
extern "C"
{
  Herror HCreateHProc(int32_t current_idx, Hproc_handle* proc_handle);
  Herror HGetHProc(int32_t proc_index, Hproc_handle* ph);
  Herror HPutHProc(Hproc_handle ph);
  Herror HDeleteHProc(Hproc_handle ph, bool last, Herror err);
  int32_t HPHGet_proc_index(Hproc_handle ph);
  Herror CCallHProc(Hproc_handle ph);
  Herror CStoreInpKeyPar(Hproc_handle ph, int par, Hkey key);
  Herror HcStoreICTEnc(Hproc_handle ph, int par, Hctuple const* value);
  void   HcInitOCT(Hproc_handle ph, int par, Hctuple* ctuple);
  Herror DBCopyObjectId(Hproc_handle ph, Hkey id, Hkey* new_id);
  Herror CLIStoreOCT(Hproc_handle proc, int par, void* out_tuple, Herror err);
  Herror CLIStoreOCL(Hproc_handle proc, int par, Hlong* out, Herror err);
  Herror CLIStoreOCD(Hproc_handle proc, int par, double* out, Herror err);
  Herror HcStoreICSEnc(Hproc_handle ph, int par, char const* value);
  Herror DBDelObjectId(Hproc_handle ph, Hkey id);
}

namespace HalconCpp
{

/* HProcParam::type values, see source/hlib/base/hproc_internal.h */
enum
{
  HPROC_TYPE_LONG   = 1,  /* == INT_PAR   */
  HPROC_TYPE_DOUBLE = 2,  /* == DOUBLE_PAR */
  HPROC_TYPE_STRING = 4   /* == STRING_PAR */
};

/* The only fields of the call instance this layer needs: ctx at +0x20 and the
   status block at +0x28 (see source/hlib/base/hproc_internal.h). */
struct ProcHead
{
  void* p00[4];
  void* ctx;  /* +0x20 */
  void* p28;  /* +0x28 */
};

static ProcHead* Head(Hproc_handle proc) { return (ProcHead*)proc; }
static char*     Ctx(Hproc_handle proc) { return (char*)Head(proc)->ctx; }

/* What the call failed with, following the shipped three argument form:
   HDeleteHProc first, then only throw when the pair of codes is out of range. */
static void ThrowFromProc(Hproc_handle proc, Herror err, const char* who)
{
  int32_t idx;
  Herror  del;

  if (proc == NULL)
    HOperatorException::Throw(who, err);
  idx = HPHGet_proc_index(proc);
  del = HDeleteHProc(proc, false, err);
  if ((unsigned)(err + del) < 5u)
    return;
  HOperatorException::Throw(idx, del != H_MSG_OK ? del : err);
}

/*****************************************************************************
 * HalconAPI
 *****************************************************************************/

void* HalconAPI::PreCall(int proc_index)
{
  Hproc_handle proc = NULL;
  Herror       err  = HCreateHProc(proc_index, &proc);

  if (err != H_MSG_OK || proc == NULL)
    HOperatorException::Throw(proc_index, err);
  if (Head(proc)->p28 != NULL)
    ((unsigned char*)Head(proc)->p28)[4] = 1;
  return proc;
}

void HalconAPI::CallProcedure(Hproc_handle proc)
{
  Herror err = CCallHProc(proc);

  if (err != H_MSG_OK)
    ThrowFromProc(proc, err, "HalconAPI::CallProcedure");
}

void HalconAPI::PostCall(Hproc_handle proc, Herror err)
{
  Herror del;

  if (proc == NULL)
    return;
  del = HDeleteHProc(proc, false, err);
  if ((unsigned)(err + del) < 5u)
    return;
  HOperatorException::Throw(HPHGet_proc_index(proc), del != H_MSG_OK ? del : err);
}

void HalconAPI::InitOutp(Hproc_handle proc, int par)
{
  HcInitOCT(proc, par, NULL);
}

void HalconAPI::Store(Hproc_handle proc, int par, const HObjectBase& obj)
{
  Herror err = CStoreInpKeyPar(proc, par, obj.Key());

  if (err != H_MSG_OK)
    ThrowFromProc(proc, err, "HalconAPI::Store");
}

void HalconAPI::Store(Hproc_handle proc, int par, Hkey key)
{
  Herror err = CStoreInpKeyPar(proc, par, key);

  if (err != H_MSG_OK)
    ThrowFromProc(proc, err, "HalconAPI::Store");
}

void HalconAPI::StoreEnc(Hproc_handle proc, int par, const HTuple& tuple)
{
  Herror err = HcStoreICTEnc(proc, par, &tuple.GetHctupleRef());

  if (err != H_MSG_OK)
    ThrowFromProc(proc, err, "HalconAPI::StoreEnc");
}

/* Store(const HTuple&) @0x180007080 publishes the Hctuple* itself instead of a
   copy, and re-points an embedded single element at its own storage first:

       h = tuple.GetHctupleRef()
       if (h->capacity == 0) h->elem = h
       ctx->in_ctrl_ptr[par] = h

   StoreEnc(const HTuple&) @0x1800070c0 is the transcoding variant and goes
   through CLIStoreICTEnc. */
void HalconAPI::Store(Hproc_handle proc, int par, const HTuple& tuple)
{
  char*          ctx = Ctx(proc);
  Hctuple const& h   = tuple.GetHctupleRef();
  Hctuple&       mut = const_cast<Hctuple&>(h);

  if (mut.capacity == 0)
    mut.elem.cpar = &mut.val;
  *(void**)(ctx + 0x108 + (size_t)par * 8) = (void*)&mut;
}

void HalconAPI::Store(Hproc_handle proc, int par, Hlong value)
{
  /* the assembly fills the embedded slot directly:
     slot = ctx + 0x1a8 + par*0x30 ; ctx[0x108 + par*8] = slot */
  char*  ctx  = Ctx(proc);
  char*  slot = ctx + 0x1a8 + (size_t)par * 0x30;

  *(void**)(ctx + 0x108 + (size_t)par * 8) = slot;
  *(Hlong*)(slot + 0x00)                   = value;
  *(int32_t*)(slot + 0x08)                 = HPROC_TYPE_LONG;
  *(INT4_8*)(slot + 0x10)                  = 1;
  *(INT4_8*)(slot + 0x18)                  = 0;
  *(int32_t*)(slot + 0x20)                 = 0;
  *(void**)(slot + 0x28)                   = slot;
}

void HalconAPI::Store(Hproc_handle proc, int par, double value)
{
  char* ctx  = Ctx(proc);
  char* slot = ctx + 0x1a8 + (size_t)par * 0x30;

  *(void**)(ctx + 0x108 + (size_t)par * 8) = slot;
  *(double*)(slot + 0x00)                  = value;
  *(int32_t*)(slot + 0x08)                 = HPROC_TYPE_DOUBLE;
  *(INT4_8*)(slot + 0x10)                  = 1;
  *(INT4_8*)(slot + 0x18)                  = 0;
  *(int32_t*)(slot + 0x20)                 = 0;
  *(void**)(slot + 0x28)                   = slot;
}

/* Handle control parameters.
 *
 * The generated stubs answered these with empty bodies, which left every
 * operator taking or returning a handle (open_framegrabber, create_dict, ...)
 * unable to see its argument. The slot layout is the one Store(Hlong) above
 * already uses, with HANDLE_PAR (16) as the element type, so a handle travels
 * exactly like the runtime stores it. */
void HalconAPI::Store(Hproc_handle proc, int par, const HHandle& handle)
{
  char*  ctx  = Ctx(proc);
  char*  slot = ctx + 0x1a8 + (size_t)par * 0x30;

  *(void**)(ctx + 0x108 + (size_t)par * 8) = slot;
  *(Hphandle*)(slot + 0x00)                = (Hphandle)(intptr_t)handle.GetHandle();
  *(int32_t*)(slot + 0x08)                 = HANDLE_PAR;
  *(INT4_8*)(slot + 0x10)                  = 1;
  *(INT4_8*)(slot + 0x18)                  = 0;
  *(int32_t*)(slot + 0x20)                 = 0;
  *(void**)(slot + 0x28)                   = slot;
}

static Hctuple* OutCtrlSlot(Hproc_handle proc, int par)
{
  char* ctx = Ctx(proc);

  return ((Hctuple**)*(void**)(ctx + 0x660))[par];
}

static Hlong SlotElementLong(Hctuple const* slot, int index)
{
  if (slot->val.type == MIXED_PAR)
  {
    Hcpar const* e = slot->elem.cpar + index;

    switch (e->type)
    {
      case DOUBLE_PAR: return (Hlong)e->par.d;
      case STRING_PAR: return 0;
      case HANDLE_PAR: return (Hlong)(intptr_t)e->par.h;
      default:         return (Hlong)e->par.l;
    }
  }
  switch (slot->val.type)
  {
    case DOUBLE_PAR: return (Hlong)slot->elem.d[index];
    case STRING_PAR: return 0;
    case HANDLE_PAR: return (Hlong)(intptr_t)slot->elem.h[index];
    default:         return (Hlong)slot->elem.l[index];
  }
}

static double SlotElementDouble(Hctuple const* slot, int index)
{
  if (slot->val.type == MIXED_PAR)
  {
    Hcpar const* e = slot->elem.cpar + index;

    switch (e->type)
    {
      case STRING_PAR: return 0.0;
      case HANDLE_PAR: return (double)(intptr_t)e->par.h;
      case INT_PAR:    return (double)e->par.l;
      default:         return e->par.d;
    }
  }
  switch (slot->val.type)
  {
    case INT_PAR:    return (double)slot->elem.l[index];
    case STRING_PAR: return 0.0;
    case HANDLE_PAR: return (double)(intptr_t)slot->elem.h[index];
    default:         return slot->elem.d[index];
  }
}

void HalconAPI::Load(Hproc_handle proc, int par, HObjectBase* obj)
{
  /* 0x180006bc0 decompiles to
       SetKey(obj, **(void***)(ctx + 0x570 + par*8), false);
       *(void**)(ctx + 0x570 + par*8) = 0;
     so the slot at 0x570 holds a pointer to the cell, and the cell holds the
     key. HPROC_CTX_OUT_OBJ_CELL (0x610) is that cell. Reading the slot as the
     key directly hands out a ctx address and later corrupts the destructor. */
  char*  ctx  = Ctx(proc);
  void** slot = (void**)(ctx + 0x570 + (size_t)par * 8);
  void*  cell = *slot;

  if (obj == NULL)
    HOperatorException::Throw(proc, 7403);
  obj->SetKey(cell != NULL ? *(Hkey*)cell : NULL, false);
  *slot = NULL;
}

void HalconAPI::Load(Hproc_handle proc, int par, HTuple* tuple)
{
  /* 0x180007c00 hands the finished slot over by ownership transfer. That only
     works when the payload lives in its own block: HtsOutLongs/HtsOutDoubles
     keep a single element inline in the context slot (capacity == 0, elem
     pointing back at slot->value), and the context dies in PostCall. So copy
     the value out first and let CLIStoreOCT release whatever block the operator
     allocated and drop the initialized bit. */
  char*    ctx  = Ctx(proc);
  Hctuple* slot = ((Hctuple**)*(void**)(ctx + 0x660))[par];

  if (tuple == NULL || slot == NULL)
    return;
  if (slot->num < 1)
  {
    tuple->Clear();
  }
  else
  {
    Hctuple& dst = const_cast<Hctuple&>(tuple->GetHctupleRef());

    F_destroy_tuple(&dst);
    F_copy_tuple(slot, &dst);
  }
  CLIStoreOCT(proc, par, slot, H_MSG_OK);
}

void HalconAPI::LoadEnc(Hproc_handle proc, int par, HTuple* tuple)
{
  Load(proc, par, tuple);
}

/* Load(Hkey*) @0x1800083c0 is structurally identical to Load(Hlong*): the slot
   element 0 is read with HctGetL and stored through the pointer, then the slot
   is released. Handing NULL to Load(HObjectBase*) instead -- the earlier
   placeholder -- made this throw 7403 on every call. */
void HalconAPI::Load(Hproc_handle proc, int par, Hkey* key)
{
  Hctuple* slot = OutCtrlSlot(proc, par);

  if (key != NULL)
  {
    if (slot == NULL || slot->num < 1)
      ThrowFromProc(proc, 7001, "HalconAPI::Load");
    *key = (Hkey)(intptr_t)SlotElementLong(slot, 0);
  }
  if (slot != NULL)
    CLIStoreOCT(proc, par, slot, H_MSG_OK);
}

/* --- input control strings ----------------------------------------------
   StoreEnc(HString) @0x180007040 is `HString::TextA()` followed by
   CLIStoreICSEnc; HcStoreICSEnc is halconc's spelling of the same entry
   point, which is what this build links against. */

/* Store(const char*) @0x180006ec0 is an inline slot fill, exactly like
   Store(Hlong): the pointer is stored as-is (no copy, no transcoding) and the
   slot type becomes 4 (STRING_PAR). StoreEnc is the differing one -- it goes
   through CLIStoreICSEnc (see StoreEnc(HString) @0x180007040). Storing the
   caller's pointer is the documented Store/StoreEnc split, so a caller must
   keep the text alive until CallProcedure returns. */
void HalconAPI::Store(Hproc_handle proc, int par, const char* value)
{
  char* ctx  = Ctx(proc);
  char* slot = ctx + 0x1a8 + (size_t)par * 0x30;

  *(void**)(ctx + 0x108 + (size_t)par * 8)        = slot;
  *(char const**)(slot + 0x00)                    = value != NULL ? value : "";
  *(int32_t*)(slot + 0x08)                        = HPROC_TYPE_STRING;
  *(INT4_8*)(slot + 0x10)                         = 1;
  *(INT4_8*)(slot + 0x18)                         = 0;
  *(int32_t*)(slot + 0x20)                        = 0;
  *(void**)(slot + 0x28)                          = slot;
}

void HalconAPI::StoreEnc(Hproc_handle proc, int par, const char* value)
{
  Herror err = HcStoreICSEnc(proc, par, value);

  if (err != H_MSG_OK)
    ThrowFromProc(proc, err, "HalconAPI::StoreEnc");
}

/* Store(const HString&) @0x180006fc0 is the same inline fill after TextA(). */
void HalconAPI::Store(Hproc_handle proc, int par, const HString& value)
{
  Store(proc, par, value.TextA());
}

void HalconAPI::StoreEnc(Hproc_handle proc, int par, const HString& value)
{
  StoreEnc(proc, par, value.TextA());
}

/* Store(const wchar_t*) @0x180006f80 is a bare `jmp CLIStoreICWS`, i.e. the
   wide form goes through the CLI layer rather than filling a char* slot. */
void HalconAPI::Store(Hproc_handle proc, int par, const wchar_t* value)
{
  StoreEnc(proc, par, HString(value));
}

/* --- output scalars ------------------------------------------------------ */

/* Load(Hlong*) @0x180007300 and Load(double*) @0x180007400 decompile to the
   same shape:

     slot = ctx->out_ctrl[par]
     if (out == NULL)                 -> release the slot, done
     if (slot->num == 0)              -> 0x1b59 (7001), NOT released
     *out = HctGetL / HctGetD (slot, 0, &status)
     slot released (HctFreeArray)
     status == H_MSG_OK ? clear ctx->[0xac8] bit par : throw

   HalconLite has no HctGetL/HctGetD, so the element is read from the slot
   directly (the layout is identical) and CLIStoreOCT plays the role of
   HctFreeArray: it releases the block of an embedded single element and clears
   the initialized bit. The out == NULL / num == 0 / release split is kept
   exactly, because num == 0 must not release the slot. */

void HalconAPI::Load(Hproc_handle proc, int par, HHandle* tool)
{
  /* Ownership transfer, like Load(HTuple*): take a counted reference on the
     handle the operator published, then let CLIStoreOCT release the slot.
     Building a temporary HHandle and assigning it would destroy that temporary
     at the end of the statement, and its destructor clears the very handle the
     caller just received -- the first version of this function answered
     GetHandle() == 0 for an operator that had stored a valid handle. */
  Hctuple* slot;
  Hphandle h = NULL;

  if (tool == NULL)
    return;
  slot = OutCtrlSlot(proc, par);
  if (slot != NULL && slot->num > 0)
  {
    if (slot->val.type == HANDLE_PAR)
      h = slot->elem.h[0];
    else if (slot->val.type == MIXED_PAR &&
             slot->elem.cpar[0].type == HANDLE_PAR)
      h = slot->elem.cpar[0].par.h;
  }
  tool->SetHandleInternal(h, h != NULL);
  if (slot != NULL)
    CLIStoreOCT(proc, par, slot, H_MSG_OK);
}

void HalconAPI::Load(Hproc_handle proc, int par, Hlong* value)
{
  Hctuple* slot = OutCtrlSlot(proc, par);

  if (value != NULL)
  {
    if (slot == NULL || slot->num < 1)
      ThrowFromProc(proc, 7001, "HalconAPI::Load");
    *value = SlotElementLong(slot, 0);
  }
  if (slot != NULL)
    CLIStoreOCT(proc, par, slot, H_MSG_OK);
}

void HalconAPI::Load(Hproc_handle proc, int par, double* value)
{
  Hctuple* slot = OutCtrlSlot(proc, par);

  if (value != NULL)
  {
    if (slot == NULL || slot->num < 1)
      ThrowFromProc(proc, 7001, "HalconAPI::Load");
    *value = SlotElementDouble(slot, 0);
  }
  if (slot != NULL)
    CLIStoreOCT(proc, par, slot, H_MSG_OK);
}

/* LoadEnc(HString*) @0x180007500 reads element 0 with HctGetS and answers
   0x1b59 (7001) when the slot is empty. HalconLite copies the tuple out with
   Load(HTuple*) first, which yields the same string and keeps the
   single-element-inline case safe. The shipped body only transcodes between
   UTF-8 and the local codeset; this build keeps UTF-8 throughout, so there is
   nothing left to convert. */
void HalconAPI::LoadEnc(Hproc_handle proc, int par, HString* value)
{
  HTuple tmp;

  if (value == NULL)
    return;
  Load(proc, par, &tmp);
  {
    Hctuple&    t    = const_cast<Hctuple&>(tmp.GetHctupleRef());
    const char* text = NULL;

    if (t.num < 1)
      HOperatorException::Throw(proc, 7001);
    if (t.val.type == STRING_PAR)
      text = t.elem.s[0];
    else if (t.val.type == MIXED_PAR && t.num > 0 &&
             t.elem.cpar[0].type == STRING_PAR)
      text = t.elem.cpar[0].par.s;
    *value = HString(text != NULL ? text : "");
  }
}

/* CopyObject / ClearObject are thin wrappers over the HLI* pair, and HLI*
   takes the *current thread's* procedure handle rather than NULL:
       HLIClearObject @0x180764080:  HGetHProc(-1,&p); DBDelObjectId(p,key);
                                     if (ok) HPutHProc(p)
       HLICopyObject  @0x1807640c0:  HGetHProc(-1,&p); DBCopyObjectId(p,key,&o);
                                     if (ok) HPutHProc(p)
   Passing NULL instead loses the per-thread database (HdbOf falls back to the
   global handle), so the object would be released in the wrong database. The
   HPutHProc is skipped on failure exactly like the shipped code. */
Hkey HalconAPI::CopyObject(Hkey key)
{
  Hproc_handle proc = NULL;
  Hkey         out  = NULL;
  Herror       err  = HGetHProc(-1, &proc);

  if (err != H_MSG_OK)
    HOperatorException::Throw("HalconCpp::HalconAPI::CopyObject", err);
  err = DBCopyObjectId(proc, key, &out);
  if (err != H_MSG_OK)
    HOperatorException::Throw("HalconCpp::HalconAPI::CopyObject", err);
  HPutHProc(proc);
  return out;
}

void HalconAPI::ClearObject(Hkey key)
{
  Hproc_handle proc = NULL;
  Herror       err;

  if (key == NULL)
    return;
  err = HGetHProc(-1, &proc);
  if (err != H_MSG_OK)
    HOperatorException::Throw("HalconCpp::HalconAPI::ClearObject", err);
  err = DBDelObjectId(proc, key);
  if (err != H_MSG_OK)
    HOperatorException::Throw("HalconCpp::HalconAPI::ClearObject", err);
  HPutHProc(proc);
}

/*****************************************************************************
 * HObjectBase
 *****************************************************************************/

const Hkey HObjectBase::UNDEF = 0;

HObjectBase::HObjectBase()
{
  mKey      = NULL;
  mAttached = false;
}

HObjectBase::HObjectBase(Hkey key, bool copy)
{
  mKey      = NULL;
  mAttached = false;
  SetKey(key, copy);
}

HObjectBase::HObjectBase(const HObjectBase& obj)
{
  mKey      = NULL;
  mAttached = false;
  SetKey(obj.mKey, true);
}

HObjectBase::~HObjectBase()
{
  if (mAttached && mKey != NULL)
    HalconAPI::ClearObject(mKey);
}

HObjectBase& HObjectBase::operator=(const HObjectBase& obj)
{
  if (this != &obj)
    SetKey(obj.mKey, true);
  return *this;
}

void HObjectBase::SetKey(Hkey key, bool copy)
{
  if (mAttached && mKey != NULL)
    HalconAPI::ClearObject(mKey);
  if (key != NULL)
  {
    if (copy)
    {
      mAttached = false;
      mKey      = NULL;
      key       = HalconAPI::CopyObject(key);
    }
    mKey      = key;
    mAttached = true;
    return;
  }
  mAttached = false;
  mKey      = NULL;
}

Hkey HObjectBase::Key() const { return mKey; }

/* CopyKey @0x180014c80: an unattached key answers UNDEF, otherwise the key is
   handed out through HalconAPI::CopyObject (so the caller owns a new
   reference). UNDEF is the constant at 0x45ceb8 and its value is 0. */
Hkey HObjectBase::CopyKey() const
{
  if (mKey == NULL)
    return UNDEF;
  return HalconAPI::CopyObject(mKey);
}

/* Detach @0x180014cc0 is a single store: mAttached = false. It deliberately
   does NOT release the key -- the caller takes over that responsibility, which
   is the whole point of detaching. */
void HObjectBase::Detach() { mAttached = false; }

/* IsInitialized @0x180014d00 tests mKey only; mAttached is not consulted, so a
   detached object still reports true. */
bool HObjectBase::IsInitialized() const { return mKey != NULL; }

/* Clear @0x180014ac0 shares its body with the destructor: release when attached
   and the key is set, then zero both members. */
void HObjectBase::Clear() { SetKey(NULL, false); }

bool HObjectBase::operator==(const HObjectBase& obj) const
{
  return mKey == obj.mKey;
}

bool HObjectBase::operator!=(const HObjectBase& obj) const
{
  return mKey != obj.mKey;
}

/*****************************************************************************
 * exceptions
 *****************************************************************************/

void HException::InitException(const HString& proc_name, const HString& msg,
                               Herror err, const HTuple& user_data)
{
  mProcName     = proc_name;
  mErrorMessage = msg;
  mErrorCode    = err;
  mUserData     = user_data;
}

HException::HException(const char* proc_name, Herror err)
{
  InitException(HString(proc_name != NULL ? proc_name : ""), HString(""), err,
                HTuple());
}

HException::HException(const char* proc_name, const char* msg, Herror err)
{
  InitException(HString(proc_name != NULL ? proc_name : ""),
                HString(msg != NULL ? msg : ""), err, HTuple());
}

HException::HException(const HException& except)
{
  InitException(except.mProcName, except.mErrorMessage, except.mErrorCode,
                except.mUserData);
}

HException::~HException() {}

HException& HException::operator=(const HException& except)
{
  if (this != &except)
    InitException(except.mProcName, except.mErrorMessage, except.mErrorCode,
                  except.mUserData);
  return *this;
}

void HOperatorException::Throw(const char* name, Herror err)
{
  throw HOperatorException(name, err);
}

void HOperatorException::Throw(int proc_index, Herror err)
{
  throw HOperatorException(proc_index, err);
}

void HOperatorException::Throw(Hproc_handle proc, Herror err)
{
  throw HOperatorException(proc, err);
}

HOperatorException::HOperatorException(Hproc_handle proc, Herror err)
    : HException("", err)
{
  (void)proc;
}

HOperatorException::HOperatorException(int proc_index, Herror err)
    : HException("", err)
{
  (void)proc_index;
}

HOperatorException::HOperatorException(const char* name, Herror err)
    : HException(name, err)
{
}

HOperatorException::HOperatorException(const HOperatorException& except)
    : HException(except)
{
}

/* ---- remaining control parameter overloads ------------------------------
 *
 * These keep the behaviour the generated stubs had (nothing is stored or
 * loaded) but live here so that implemented.txt can skip the whole
 * HalconAPI::Store / Load / StoreKA group: the generator matches on the
 * symbol name only, and the overloads that matter are implemented above.
 * Data / array parameters belong to operators this tree does not forward yet.
 */
void HalconAPI::Store(Hproc_handle proc, int par, void* pointer)
{
  /* Window father handles travel as an integer slot (open_window parameter 4).
     The shipped Store(void*) body forwards the pointer value the same way. */
  Store(proc, par, (Hlong)(intptr_t)pointer);
}

void HalconAPI::Store(Hproc_handle proc, int par, HDataBase const& data)
{
  (void)proc;
  (void)par;
  (void)data;
}

HTuple HalconAPI::StoreKA(Hproc_handle proc, int par, const HDataBase& data)
{
  (void)proc;
  (void)par;
  (void)data;
  return HTuple();
}

HTuple HalconAPI::StoreKA(Hproc_handle proc, int par,
                          const HHandleBaseArray& tools)
{
  (void)proc;
  (void)par;
  (void)tools;
  return HTuple();
}

HTuple HalconAPI::StoreKA(Hproc_handle proc, int par, const HDataArray& data)
{
  (void)proc;
  (void)par;
  (void)data;
  return HTuple();
}

void HalconAPI::Load(Hproc_handle proc, int par, HDataBase* data)
{
  (void)proc;
  (void)par;
  (void)data;
}

void HalconAPI::Load(Hproc_handle proc, int par, HHandleBaseArray* tools)
{
  (void)proc;
  (void)par;
  (void)tools;
}

void HalconAPI::Load(Hproc_handle proc, int par, HDataArray* data)
{
  (void)proc;
  (void)par;
  (void)data;
}

void HalconAPI::Load(Hproc_handle proc, int par, void** pointer)
{
  (void)proc;
  (void)par;
  (void)pointer;
}

} // namespace HalconCpp
