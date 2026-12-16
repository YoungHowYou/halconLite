/*****************************************************************************
 * cpp_handle.cpp -- HHandleBase and the HalconAPI handle primitives
 *
 * Recovered from the shipped halconcpp.dll (docs/decomp/halconcpp.dll):
 *
 *   HHandleBase()                 mHandle = NULL
 *   HHandleBase(Hlong h)          if (h) { AssertType(h); mHandle = CopyHandle(h);
 *                                           ReleaseExternalOwnership(mHandle); }
 *   HHandleBase(Hphandle, bool c) if (h) { AssertType(h);
 *                                           if (c) h = CopyHandle(h); mHandle = h; }
 *   HHandleBase(const&)           if (src.mHandle) { AssertType; mHandle = CopyHandle(src.mHandle); }
 *   ~HHandleBase()                if (mHandle) ClearHandle(mHandle); mHandle = NULL;
 *   operator=(const&)             clear, then copy like the copy constructor
 *   SetHandle(Hlong)              clear, then copy like HHandleBase(Hlong)
 *   GetHandle()                   return (Hlong)mHandle;      (shares its code with
 *                                 HSmartPtr::operator-> in the shipped build, so it
 *                                 is a plain cast, not a table lookup)
 *   IsInitialized()               return HandleIsValid(mHandle);
 *   ToString()                    "H%I64X" of mHandle
 *   Clear()                       if (mHandle) ClearHandle(mHandle); mHandle = NULL;
 *   Detach()                      AcquireExternalOwnership(mHandle);
 *   InvalidateHandle()            AcquireExternalOwnership(mHandle); then clear
 *
 * Hphandle is an opaque "struct HhandleT*" and the reference counting lives
 * inside halcon.dll (HHandleCopy / HHandleClear / HExternalAcquireHandle /
 * HExternalReleaseHandle).  This tree's own halcon.dll does not export the HLI
 * entry points yet, so they are resolved from the halcon.dll that is actually
 * loaded: halconcpp imports HCreateHProc and friends from it, so it is always
 * present before any of this runs.  Recovering an equivalent in this tree's
 * halcon.dll is tracked as a separate item.
 *****************************************************************************/

/* Same three defines stubs.cpp uses: they decide which members the shipped
   headers declare, so every translation unit of this DLL must agree. */
#define HCPP_LEGACY_API 1
#define HCPP_LEGACY_HANDLE_API 1
#define _NATIVE_WCHAR_T_DEFINED 1

#include "halconcpp/HalconCpp.h"
#include "halconcpp/HalconAPI.h"

#include <cstdio>
#include <cstring>
#include <windows.h>

namespace HalconCpp
{

namespace
{

typedef Herror (*FnCopyHandle)(Hphandle, Hphandle*);
typedef Herror (*FnClearHandle)(Hphandle);
typedef Herror (*FnHandleIsValid)(Hphandle, int*);
typedef Herror (*FnHandleToLong)(Hphandle, Hlong*);
typedef Herror (*FnGetHandleSemType)(Hphandle, char const**);
typedef Herror (*FnAcquireExt)(Hphandle, Hlong*);
typedef Herror (*FnReleaseExt)(Hphandle);

/* Resolved once.  names match the shipped halcon.dll exports (verified with
   tools/iat_map.py on the shipped halconcpp import table). */
struct HandleApi
{
  FnCopyHandle       copy;
  FnClearHandle      clear;
  FnHandleIsValid    valid;
  FnHandleToLong     to_long;
  FnGetHandleSemType sem_type;
  FnAcquireExt       acquire;
  FnReleaseExt       release;
};

HandleApi const& Api()
{
  static HandleApi api = [] {
    HandleApi a;
    /* The HLI handle primitives live in the kernel next to this DLL.  The
       shipped pair resolves them from "halcon.dll" by name; here the kernel
       is litecore.dll, which is always in the process because litecpp links
       it statically -- so resolving by that name keeps the renamed runtime
       free of any halcon-named module (with the old name this call silently
       found only the bridge, and found nothing at all in a standalone drop). */
    HMODULE  kernel = GetModuleHandleA("litecore.dll");

    std::memset(&a, 0, sizeof a);
    if (kernel == NULL)
      kernel = LoadLibraryA("litecore.dll");
    if (kernel != NULL)
    {
      a.copy     = (FnCopyHandle)GetProcAddress(kernel, "HLICopyHandle");
      a.clear    = (FnClearHandle)GetProcAddress(kernel, "HLIClearHandle");
      a.valid    = (FnHandleIsValid)GetProcAddress(kernel, "HLIHandleIsValid");
      a.to_long  = (FnHandleToLong)GetProcAddress(kernel, "HLIHandleToLong");
      a.sem_type =
          (FnGetHandleSemType)GetProcAddress(kernel, "HLIGetHandleSemType");
      a.acquire  = (FnAcquireExt)GetProcAddress(kernel, "HLIAcquireExternalOwnership");
      a.release  = (FnReleaseExt)GetProcAddress(kernel, "HLIReleaseExternalOwnership");
    }
    return a;
  }();
  return api;
}

} // namespace

/*****************************************************************************
 * HalconAPI handle primitives
 *****************************************************************************/

Hphandle HalconAPI::CopyHandle(Hphandle key)
{
  Hphandle out = NULL;

  if (Api().copy != NULL && Api().copy(key, &out) == H_MSG_OK)
    return out;
  return NULL;
}

void HalconAPI::ClearHandle(Hphandle key)
{
  if (Api().clear != NULL)
    Api().clear(key);
}

Hlong HalconAPI::AcquireExternalOwnership(Hphandle handle)
{
  Hlong out = 0;

  if (Api().acquire != NULL && Api().acquire(handle, &out) == H_MSG_OK)
    return out;
  return 0;
}

void HalconAPI::ReleaseExternalOwnership(Hphandle handle)
{
  if (Api().release != NULL)
    Api().release(handle);
}

bool HalconAPI::HandleIsValid(Hphandle handle)
{
  int out = 0;

  if (Api().valid != NULL && Api().valid(handle, &out) == H_MSG_OK)
    return out != 0;
  return false;
}

const char* HalconAPI::GetHandleSemType(Hphandle handle)
{
  char const* out = NULL;

  if (Api().sem_type != NULL && Api().sem_type(handle, &out) == H_MSG_OK)
    return out;
  return "";
}

bool HalconAPI::TestEqualHandle(Hphandle handle1, Hphandle handle2)
{
  Hlong a = -1;
  Hlong b = -2;

  if (handle1 == handle2)
    return true;
  if (Api().to_long == NULL)
    return false;
  Api().to_long(handle1, &a);
  Api().to_long(handle2, &b);
  return a == b;
}

/*****************************************************************************
 * HHandleBase
 *****************************************************************************/

const Hphandle HHandleBase::HANDLE_INVALID = NULL;

HHandleBase::HHandleBase() : mHandle(NULL) {}

HHandleBase::HHandleBase(Hlong handle) : mHandle(NULL)
{
  if (handle != 0)
  {
    AssertType((Hphandle)handle);
    mHandle = HalconAPI::CopyHandle((Hphandle)handle);
    HalconAPI::ReleaseExternalOwnership(mHandle);
  }
}

HHandleBase::HHandleBase(Hphandle handle, bool copy) : mHandle(NULL)
{
  if (handle != NULL)
  {
    AssertType(handle);
    if (copy)
      handle = HalconAPI::CopyHandle(handle);
    mHandle = handle;
  }
}

HHandleBase::HHandleBase(const HHandleBase& handle) : mHandle(NULL)
{
  if (handle.mHandle != NULL)
  {
    AssertType(handle.mHandle);
    mHandle = HalconAPI::CopyHandle(handle.mHandle);
  }
}

HHandleBase::~HHandleBase()
{
  if (mHandle != NULL)
    HalconAPI::ClearHandle(mHandle);
  mHandle = NULL;
}

HHandleBase& HHandleBase::operator=(const HHandleBase& obj)
{
  if (this == &obj)
    return *this;
  if (mHandle != NULL)
    HalconAPI::ClearHandle(mHandle);
  mHandle = NULL;
  if (obj.mHandle != NULL)
  {
    AssertType(obj.mHandle);
    mHandle = HalconAPI::CopyHandle(obj.mHandle);
  }
  return *this;
}

void HHandleBase::SetHandle(Hlong handle)
{
  if (mHandle != NULL)
    HalconAPI::ClearHandle(mHandle);
  mHandle = NULL;
  if (handle != 0)
  {
    AssertType((Hphandle)handle);
    mHandle = HalconAPI::CopyHandle((Hphandle)handle);
  }
}

Hlong HHandleBase::GetHandle() const { return (Hlong)mHandle; }

bool HHandleBase::IsInitialized() const
{
  return HalconAPI::HandleIsValid(mHandle);
}

HString HHandleBase::ToString() const
{
  char buf[64];

  std::snprintf(buf, sizeof buf, "H%I64X", (unsigned long long)mHandle);
  return HString(buf);
}

void HHandleBase::Clear()
{
  if (mHandle != NULL)
    HalconAPI::ClearHandle(mHandle);
  mHandle = NULL;
}

bool HHandleBase::operator==(const HHandleBase& obj) const
{
  return HalconAPI::TestEqualHandle(mHandle, obj.mHandle);
}

bool HHandleBase::operator!=(const HHandleBase& obj) const
{
  return !HalconAPI::TestEqualHandle(mHandle, obj.mHandle);
}

HHandleBase::operator Hlong() const { return GetHandle(); }

HHandleBase::operator HTuple() const { return HTuple(GetHandle()); }

void HHandleBase::Load(Hproc_handle proc, int par_index, Herror err) const
{
  /* The shipped body reads the handle back out of the finished call.  It needs
     HLIInitOCT / the output slot layout of hproc_internal.h; that path is not
     exercised by either caller yet, so it is left as a no-op for now. */
  (void)proc;
  (void)par_index;
  (void)err;
}

Herror HHandleBase::Store(Hproc_handle proc, int par_index) const
{
  (void)proc;
  (void)par_index;
  return mHandle != NULL ? H_MSG_OK : H_MSG_FAIL;
}

void HHandleBase::Detach()
{
  HalconAPI::AcquireExternalOwnership(mHandle);
}

void HHandleBase::InvalidateHandle()
{
  HalconAPI::AcquireExternalOwnership(mHandle);
  if (mHandle != NULL)
    HalconAPI::ClearHandle(mHandle);
  mHandle = NULL;
}

Hphandle HHandleBase::GetHandleInternal() const { return mHandle; }

void HHandleBase::SetHandleInternal(Hphandle handle, bool copy)
{
  if (mHandle != NULL)
    HalconAPI::ClearHandle(mHandle);
  mHandle = NULL;
  if (handle == NULL)
    return;
  AssertType(handle);
  if (copy)
    handle = HalconAPI::CopyHandle(handle);
  mHandle = handle;
}

void HHandleBase::AssertType(Hphandle handle) const { (void)handle; }

void HHandleBase::AssertType() const { AssertType(mHandle); }

} // namespace HalconCpp