/*****************************************************************************
 * cpp_types.cpp -- the real HTuple / HTupleElement / HString data model
 *
 * Layouts were recovered from the shipped halconcpp.dll with REA:
 *
 *   HTuple         +0x00 vftable, +0x08 HTupleDataPtr* mData,
 *                  +0x10 HTupleData* mDataPtr
 *   HTupleData     : HSmartPtrRef at +0x08, payload Hctuple at +0x20
 *                  (polymorphic; see the class comment below)
 *   HString        +0x00 vftable, +0x08 HStringData&
 *
 * The Hctuple member uses exactly the C interface layout, so every tuple
 * operation delegates to the F_* helpers halconc already implements instead of
 * being reimplemented here. See docs/HANDOVER.md section 2 ("C1 ...").
 *****************************************************************************/

#include "halconcpp/HalconCpp.h"
#include "halconcpp/HalconAPI.h"

#include <cstring>
#include <string>

namespace HalconCpp
{

/*****************************************************************************
 * HTupleData -- reference counted container around one Hctuple
 *
 * The shipped layout is pinned by accessors that the released binaries inline
 * into callers (HTuple::Length reads mDataPtr->num DIRECTLY at HTupleData+0x20,
 * see docs/decomp _Length@HTuple; _Continue@HTuple reads val at +0x10, type at
 * +0x18, num at +0x20 through the same payload pointer):
 *
 *   +0x00 vtable            (the class IS polymorphic: shipped Clear()
 *                            destroys the old container through its first
 *                            vtable slot)
 *   +0x08 mCount            (HSmartPtrRef subobject, 4 bytes + padding)
 *   +0x10 Hctuple           (0x30 bytes, val first: par +0x10, type +0x18,
 *                            num +0x20, capacity +0x28)
 *
 * Keeping this exact shape is what makes mixed builds work: a caller compiled
 * against the released headers reads the payload through the offsets above no
 * matter which DLL constructed the tuple. */

class HTupleData : public HSmartPtrRef
{
public:
  HTupleData() { Init(); }
  virtual ~HTupleData()
  {
    if (mOwns)
      F_destroy_tuple(&mTuple);
  }

  Hctuple& Tuple() { return mTuple; }
  Hctuple const& Tuple() const { return mTuple; }

  /* Replace the payload, taking over the value of `src`. */
  void AdoptFrom(Hctuple& src)
  {
    if (mOwns)
      F_destroy_tuple(&mTuple);
    mTuple = src;
    mOwns  = true;
    src    = HCTUPLE_INITIALIZER;
  }

private:
  void Init()
  {
    mTuple = HCTUPLE_INITIALIZER;
    mOwns  = true;
  }

  Hctuple mTuple;     /* +0x10 */
  bool    mOwns;      /* +0x40 */
};

/*****************************************************************************
 * HStringData -- the wide character store behind HString
 *
 * The shipped build keeps an MSVC std::wstring here (SSO, length at +0x10 and
 * capacity at +0x18). Ours only has to be self consistent, because the two
 * DLLs of this project are always used together, so an ordinary std::wstring
 * plus a UTF-8 cache reproduces the same behaviour.
 *****************************************************************************/

class HStringData
{
public:
  HStringData() {}
  explicit HStringData(wchar_t const* s) : mText(s != NULL ? s : L"") {}
  explicit HStringData(std::wstring const& s) : mText(s) {}

  std::wstring const& Wide() const { return mText; }
  void SetWide(wchar_t const* s) { mText = (s != NULL ? s : L""); mCache.clear(); }
  void SetWide(std::wstring const& s) { mText = s; mCache.clear(); }
  void Append(std::wstring const& s) { mText += s; mCache.clear(); }

  /* UTF-8 view, built on demand and kept alive until the next change. */
  char const* Utf8() const
  {
    if (mCache.empty() && !mText.empty())
      mCache = WideToUtf8(mText);
    return mCache.c_str();
  }

  static std::string WideToUtf8(std::wstring const& w)
  {
    std::string out;
    out.reserve(w.size());
    for (size_t i = 0; i < w.size(); i++)
    {
      unsigned int cp = (unsigned int)w[i];
      if (cp < 0x80)
        out.push_back((char)cp);
      else if (cp < 0x800)
      {
        out.push_back((char)(0xC0 | (cp >> 6)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
      }
      else
      {
        out.push_back((char)(0xE0 | (cp >> 12)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
      }
    }
    return out;
  }

  static std::wstring Utf8ToWide(char const* s)
  {
    std::wstring out;
    if (s == NULL)
      return out;
    while (*s != '\0')
    {
      unsigned char c = (unsigned char)*s++;
      unsigned int cp;
      if (c < 0x80)
        cp = c;
      else if ((c & 0xE0) == 0xC0)
      {
        cp = (unsigned int)(c & 0x1F) << 6;
        if (*s != '\0')
          cp |= (unsigned int)((unsigned char)*s++) & 0x3F;
      }
      else if ((c & 0xF0) == 0xE0)
      {
        cp = (unsigned int)(c & 0x0F) << 12;
        if (*s != '\0')
          cp |= (unsigned int)((unsigned char)*s++) << 6 & 0xFC0;
        if (*s != '\0')
          cp |= (unsigned int)((unsigned char)*s++) & 0x3F;
      }
      else
        cp = '?';
      out.push_back((wchar_t)cp);
    }
    return out;
  }

private:
  std::wstring         mText;
  mutable std::string  mCache;
};

/*****************************************************************************
 * HTuple
 *****************************************************************************/

void HTuple::InitFromTupleData(HTupleData* data)
{
  mData    = NULL;
  mDataPtr = data;
}

HTuple::HTuple()
{
  mData    = NULL;
  mDataPtr = new HTupleData();
}

/* HTuple(const Hctuple&, bool copy) -- wraps a C tuple.
 *
 * copy == true takes a deep copy, copy == false takes the payload over without
 * copying so the caller's Hctuple is left empty. The generated stub answered an
 * empty HTuple, which made HDevEngineCpp::GetCtrlVarTuple hand out a tuple with
 * no data and crashed the caller on the first element access. */
extern "C" Hproc_handle HTSProcHandle(void);
extern "C" Herror HXAllocGeneral(Hproc_handle ph, int type, size_t size,
                              void* mem, const char* file, INT4_8 line);

HTuple::HTuple(const Hctuple& tuple, bool copy)
{
  mData    = NULL;
  mDataPtr = new HTupleData();
  if (copy)
  {
    F_copy_tuple(&tuple, &mDataPtr->Tuple());
    /* F_copy_tuple shares the element block copy-on-write, and for a scalar
       tuple the string lives in `val` rather than in a block, so the copy
       still points at the source's string. The source is a temporary in
       every caller (HTuple(tmp, true) around an engine result), so its
       destruction left the copy dangling and every engine-written string
       read back as "". Give scalar strings storage of their own. */
    Hctuple& dst = mDataPtr->Tuple();

    if (dst.capacity == 0 && dst.val.type == STRING_PAR &&
        dst.val.par.s != NULL)
    {
      size_t n   = strlen(dst.val.par.s) + 1;
      void*  mem = NULL;

      if (HXAllocGeneral(HTSProcHandle(), 0, n, &mem, NULL, 0) == H_MSG_OK &&
          mem != NULL)
      {
        memcpy(mem, dst.val.par.s, n);
        dst.val.par.s = (char*)mem;
        dst.elem.s    = (char**)&dst;
      }
    }
  }
  else
  {
    Hctuple& src = const_cast<Hctuple&>(tuple);

    if (src.num > 0)
      F_copy_tuple(&src, &mDataPtr->Tuple());
  }
}

HTuple::HTuple(HTupleData* data)
{
  mData    = NULL;
  mDataPtr = data;
}

HTuple::HTuple(HTuple const& tuple)
{
  mData    = NULL;
  mDataPtr = new HTupleData();
  F_copy_tuple(&tuple.mDataPtr->Tuple(), &mDataPtr->Tuple());
}

HTuple::~HTuple()
{
  delete mData;
  delete mDataPtr;
}

HTuple& HTuple::operator=(HTuple const& tuple)
{
  if (this == &tuple)
    return *this;
  if (mDataPtr == NULL)
    mDataPtr = new HTupleData();
  else
    F_destroy_tuple(&mDataPtr->Tuple());
  F_copy_tuple(&tuple.mDataPtr->Tuple(), &mDataPtr->Tuple());
  return *this;
}

/* HTuple(const HHandle&) -- a handle travels as a HANDLE_PAR element, which is
 * what the runtime stores for every handle control parameter. The generated
 * stub left the tuple empty, so a caller that passed a dict handle through
 * HDevProcedureCall::SetInputCtrlParamTuple crashed on the first access. */
HTuple::HTuple(const HHandle& h)
{
  mData    = NULL;
  mDataPtr = new HTupleData();
  F_create_tuple_h(&mDataPtr->Tuple(), (Hphandle)(intptr_t)h.GetHandle());
}

/* HTuple(const HTupleElement&) -- the element form the generated stub left
 * empty, which crashed every caller that read a tuple element into an HTuple
 * (`HTuple key = keys[i]`, the shape the dict API returns keys in). */
HTuple::HTuple(const HTupleElement& element)
{
  mData    = NULL;
  mDataPtr = new HTupleData();
  switch (element.Type())
  {
    case eElementTypeLong:
      F_create_tuple_i(&mDataPtr->Tuple(), element.L());
      break;
    case eElementTypeDouble:
      F_create_tuple_d(&mDataPtr->Tuple(), element.D());
      break;
    case eElementTypeString:
      F_create_tuple_s_from_utf8(&mDataPtr->Tuple(), element.S().Text());
      break;
    case eElementTypeHandle:
      F_create_tuple_h(&mDataPtr->Tuple(),
                     (Hphandle)(intptr_t)element.H().GetHandle());
      break;
    default:
      break; /* empty / undefined element: leave the tuple empty */
  }
}

HTuple::HTuple(Hlong l)
{
  mData    = NULL;
  mDataPtr = new HTupleData();
  F_create_tuple_i(&mDataPtr->Tuple(), (Hlong)l);
}

HTuple::HTuple(int i)
{
  mData    = NULL;
  mDataPtr = new HTupleData();
  F_create_tuple_i(&mDataPtr->Tuple(), (Hlong)i);
}

HTuple::HTuple(double d)
{
  mData    = NULL;
  mDataPtr = new HTupleData();
  F_create_tuple_d(&mDataPtr->Tuple(), d);
}

HTuple::HTuple(float f)
{
  mData    = NULL;
  mDataPtr = new HTupleData();
  F_create_tuple_d(&mDataPtr->Tuple(), (double)f);
}

HTuple::HTuple(char const* s)
{
  mData    = NULL;
  mDataPtr = new HTupleData();
  F_create_tuple_s_from_utf8(&mDataPtr->Tuple(), s != NULL ? s : "");
}

HTuple::HTuple(wchar_t const* s)
{
  mData    = NULL;
  mDataPtr = new HTupleData();
  F_create_tuple_s_from_wcs(&mDataPtr->Tuple(), s != NULL ? s : L"");
}

HTuple::HTuple(HString const& s)
{
  mData    = NULL;
  mDataPtr = new HTupleData();
  F_create_tuple_s_from_utf8(&mDataPtr->Tuple(), s.Text());
}

/* HTuple(Hcpar*, Hlong) -- the array form of a HALCON parameter block, which is
 * how an operator body reads its mixed-typed input (HPGetPPar hands out Hcpar)
 * and in particular how an extension package turns its dict parameter into a
 * handle: HDictObj::NativeDict builds `HalconCpp::HTuple(pars, 1)` and then asks
 * the dict API for the keys. The generated stub left the tuple empty, so the
 * package saw no handle at all -- the operator then either answered through a
 * cleared dict or crashed on the first access.
 *
 * A mixed element block is used even for one element: Hcpar is a (value, type)
 * pair per element, which is exactly what HCT's MIXED_PAR layout stores. */
HTuple::HTuple(Hcpar* p, Hlong num)
{
  Hctuple* dst;
  Hlong    i;

  mData    = NULL;
  mDataPtr = new HTupleData();
  dst      = &mDataPtr->Tuple();
  if (p == NULL || num <= 0)
    return;
  F_create_tuple_type(dst, num, MIXED_PAR);
  for (i = 0; i < num; i++)
  {
    switch (p[i].type)
    {
      case DOUBLE_PAR:
        F_set_d(dst, p[i].par.d, i);
        break;
      case STRING_PAR:
        F_set_s_from_utf8(dst, p[i].par.s != NULL ? p[i].par.s : "", i);
        break;
      case HANDLE_PAR:
        F_set_h(dst, p[i].par.h, i);
        break;
      default: /* LONG_PAR and anything else travels as an integer */
        F_set_i(dst, p[i].par.l, i);
        break;
    }
  }
}

/* HTuple(const <element>*, Hlong) -- the array forms. The generated stubs left
 * the members uninitialised, so the destructor deleted garbage: an extension
 * package builds its multi-element outputs with them (JsonToTuple turns a dict
 * array into HTuple(v.data(), v.size())), which crashed on the return path.
 *
 * A one element list stays a scalar tuple -- F_create_tuple_type always allocates
 * an element block, while the rest of this tree (and the shipped runtime) treat
 * `capacity == 0` as "the single value lives in val". */
HTuple::HTuple(const Hlong* l, Hlong num)
{
  Hlong i;

  mData    = NULL;
  mDataPtr = new HTupleData();
  if (l == NULL || num <= 0)
    return;
  if (num == 1)
  {
    F_create_tuple_i(&mDataPtr->Tuple(), l[0]);
    return;
  }
  F_create_tuple_type(&mDataPtr->Tuple(), num, LONG_PAR);
  for (i = 0; i < num; i++)
    F_set_i(&mDataPtr->Tuple(), l[i], i);
}

HTuple::HTuple(const int* i, Hlong num)
{
  Hlong i2;
  int   n = (int)(num < 0 ? 0 : num);

  mData    = NULL;
  mDataPtr = new HTupleData();
  if (i == NULL || n <= 0)
    return;
  if (n == 1)
  {
    F_create_tuple_i(&mDataPtr->Tuple(), (Hlong)i[0]);
    return;
  }
  F_create_tuple_type(&mDataPtr->Tuple(), n, LONG_PAR);
  for (i2 = 0; i2 < n; i2++)
    F_set_i(&mDataPtr->Tuple(), (Hlong)i[i2], i2);
}

HTuple::HTuple(const double* d, Hlong num)
{
  Hlong i;

  mData    = NULL;
  mDataPtr = new HTupleData();
  if (d == NULL || num <= 0)
    return;
  if (num == 1)
  {
    F_create_tuple_d(&mDataPtr->Tuple(), d[0]);
    return;
  }
  F_create_tuple_type(&mDataPtr->Tuple(), num, DOUBLE_PAR);
  for (i = 0; i < num; i++)
    F_set_d(&mDataPtr->Tuple(), d[i], i);
}

HTuple::HTuple(const float* f, Hlong num)
{
  Hlong i;

  mData    = NULL;
  mDataPtr = new HTupleData();
  if (f == NULL || num <= 0)
    return;
  if (num == 1)
  {
    F_create_tuple_d(&mDataPtr->Tuple(), (double)f[0]);
    return;
  }
  F_create_tuple_type(&mDataPtr->Tuple(), num, DOUBLE_PAR);
  for (i = 0; i < num; i++)
    F_set_d(&mDataPtr->Tuple(), (double)f[i], i);
}

Hctuple const& HTuple::GetHctupleRef() const
{
  return mDataPtr->Tuple();
}

void HTuple::GetHctuple(Hctuple& tuple, bool copy) const
{
  if (copy)
    F_copy_tuple(&mDataPtr->Tuple(), &tuple);
  else
    tuple = mDataPtr->Tuple();
}

/* MoveFromHctuple -- take over the payload of `src` without copying, then reset
   `src` to an empty UNDEF tuple. This is what the shipped
   HalconAPI::Load(HTuple*) uses to hand an output slot to the caller
   (0x1800337c0; its tail clears type/num/capacity/flags and points elem back at
   the source). */
void HTuple::MoveFromHctuple(Hctuple& src)
{
  if (mDataPtr == NULL)
    mDataPtr = new HTupleData();
  else
    F_destroy_tuple(&mDataPtr->Tuple());

  mDataPtr->Tuple() = src;
  src               = HCTUPLE_INITIALIZER;
}

void HTuple::Clear()
{
  if (mDataPtr != NULL)
    F_destroy_tuple(&mDataPtr->Tuple());
}

/*****************************************************************************
 * HString
 *****************************************************************************/

HString::HString() : mText(*new HStringData()) {}

HString::HString(char const* text)
    : mText(*new HStringData(HStringData::Utf8ToWide(text)))
{
}

HString::HString(wchar_t const* text) : mText(*new HStringData(text)) {}

HString::HString(HString const& string)
    : mText(*new HStringData(string.mText.Wide()))
{
}

HString::HString(HStringData const& text) : mText(*new HStringData(text.Wide())) {}

HString::~HString() { delete &mText; }

HString& HString::operator=(HString const& string)
{
  if (this != &string)
    mText.SetWide(string.mText.Wide());
  return *this;
}

/* Text() is inline in the header and forwards to TextA(). */
char const* HString::TextA() const { return mText.Utf8(); }

const wchar_t* HString::TextW() const { return mText.Wide().c_str(); }

size_t HString::LengthA() const { return strlen(mText.Utf8()); }

size_t HString::LengthW() const { return mText.Wide().length(); }

bool HString::IsEmpty() const { return mText.Wide().empty(); }

char const* HString::ToUtf8() const { return mText.Utf8(); }

/*****************************************************************************
 * HTuple::ToString / TupleString -- the shipped hrun -d dump prints these
 * strings verbatim, so the empty generated placeholder made every dumped
 * value come out blank.
 *
 * Format (measured on the shipped hrun -d output): one element loses its
 * brackets, a longer tuple is bracketed and comma separated, strings are
 * double quoted, doubles print with %g, handles print as H<uppercase hex>.
 *****************************************************************************/

static void HtsAppendElemText(std::string& out, Hctuple const& t, Hlong i)
{
  int    type;
  Hpar par;

  if (t.val.type == MIXED_PAR)
  {
    Hcpar const* e = t.elem.cpar + i;
    type = e->type;
    par = e->par;
  }
  else
  {
    type = t.val.type;
    if (t.capacity == 0)
      par = t.val.par;
    else if (type == DOUBLE_PAR)
      par.d = t.elem.d[i];
    else if (type == STRING_PAR)
      par.s = t.elem.s[i];
    else if (type == HANDLE_PAR)
      par.h = t.elem.h[i];
    else
      par.l = t.elem.l[i];
  }

  char buf[64];

  switch (type)
  {
    case STRING_PAR:
      out += '"';
      out += par.s != NULL ? par.s : "";
      out += '"';
      break;
    case DOUBLE_PAR:
      snprintf(buf, sizeof(buf), "%g", par.d);
      out += buf;
      break;
    case HANDLE_PAR:
      snprintf(buf, sizeof(buf), "H%llX",
               (unsigned long long)(uintptr_t)par.h);
      out += buf;
      break;
    case LONG_PAR:
    default:
      snprintf(buf, sizeof(buf), "%lld", (long long)par.l);
      out += buf;
      break;
  }
}

HString HTuple::ToString() const
{
  Hctuple const& t = GetHctupleRef();
  Hlong          n = t.num;
  std::string    s;

  if (n == 0)
    s = "[]";
  else
  {
    if (n > 1)
      s = "[";
    for (Hlong i = 0; i < n; i++)
    {
      if (i > 0)
        s += ", ";
      HtsAppendElemText(s, t, i);
    }
    if (n > 1)
      s += "]";
  }
  return HString(s.c_str());
}
bool HString::operator==(const HString& string) const
{
  return mText.Wide() == string.mText.Wide();
}

bool HString::operator!=(const HString& string) const
{
  return !(*this == string);
}

bool HString::operator==(const char* string) const
{
  const char* mine = mText.Utf8();
  if (string == NULL)
    return mine[0] == '\0';
  return strcmp(mine, string) == 0;
}

bool HString::operator!=(const char* string) const
{
  return !(*this == string);
}

bool HString::operator==(const wchar_t* string) const
{
  const std::wstring& mine = mText.Wide();
  if (string == NULL)
    return mine.empty();
  return mine == string;
}

bool HString::operator!=(const wchar_t* string) const
{
  return !(*this == string);
}

HString HString::operator+(const HString& string)
{
  return HString((std::string(mText.Utf8()) + string.mText.Utf8()).c_str());
}

} // namespace HalconCpp
