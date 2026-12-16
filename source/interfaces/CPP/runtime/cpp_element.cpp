/*****************************************************************************
 * cpp_element.cpp -- HSmartPtrRef, HTupleElementData and HTupleElement
 *
 * Recovered from the shipped halconcpp.dll:
 *
 *   HSmartPtrRef @0x180015a00   mCount = 0
 *                @0x180015a40   addref: LOCK ++mCount
 *                @0x180015a80   deref : LOCK return mCount-- == 1
 *
 *   HTupleElement @0x18001f240  layout, confirmed by the raw assembly:
 *       +0x00 vftable
 *       +0x08 HTuple*        mParent
 *       +0x10 bool           mAttached      (a single byte write)
 *       +0x18 HSmartPtr<HTupleElementData>  mElement (vftable + mPtr)
 *
 * HTupleElement is only a shell; the index/read/write logic lives in the
 * reference counted HTupleElementData it points at (declared in
 * HTupleElement.h lines 103..202). That is why `t[0]` can be returned by value
 * cheaply and why writing through it edits the parent Hctuple in place.
 *****************************************************************************/

#include "halconcpp/HalconCpp.h"
#include "halconcpp/HalconAPI.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

/*****************************************************************************
 * HSmartPtrRef -- declared in HSmartPtr.h *outside* namespace HalconCpp
 *****************************************************************************/

HSmartPtrRef::HSmartPtrRef() { mCount = 0; }

void HSmartPtrRef::addref() const
{
  /* the shipped code uses a LOCK prefix; mCount is mutable */
  ++mCount;
}

bool HSmartPtrRef::deref() const
{
  unsigned int was = mCount;

  --mCount;
  return was == 1;
}

namespace HalconCpp
{

/*****************************************************************************
 * element access helpers
 *****************************************************************************/

static HTuple*       Owner(HTupleData* src) { return reinterpret_cast<HTuple*>(src); }
static HTuple const* OwnerC(HTupleData const* src) { return reinterpret_cast<HTuple const*>(src); }
static Hctuple const& TupleOf(HTuple const* t) { return t->GetHctupleRef(); }

struct Elem
{
  int         kind;
  INT4_8      l;
  double      d;
  char const* s;
  Hphandle    h;
};

static bool ReadElem(Hctuple const& t, Hlong i, Elem* out)
{
  out->l = 0;
  out->d = 0.0;
  out->s = "";
  out->h = NULL;
  if (i < 0 || i >= t.num)
  {
    out->kind = UNDEF_PAR;
    return false;
  }
  if (t.val.type == MIXED_PAR)
  {
    Hcpar const* e = t.elem.cpar + i;
    out->kind      = e->type;
    switch (e->type)
    {
      case INT_PAR:    out->l = e->par.l; break;
      case DOUBLE_PAR: out->d = e->par.d; break;
      case STRING_PAR: out->s = e->par.s != NULL ? e->par.s : ""; break;
      case HANDLE_PAR: out->h = e->par.h; break;
      default:         out->kind = UNDEF_PAR; break;
    }
    return out->kind != UNDEF_PAR;
  }
  out->kind = t.val.type;
  /* A scalar tuple (capacity == 0) keeps its single value in `val`, and `elem`
     may point back at the tuple itself or at nothing at all -- reading through
     elem.s[i] then walks one pointer level too far and answers an empty string,
     which made every engine-written string come back as "" (dict values such as
     AllQualitys.ID). Read the scalar case straight out of `val`. */
  if (t.capacity == 0)
  {
    switch (t.val.type)
    {
      case INT_PAR:    out->l = t.val.par.l; break;
      case DOUBLE_PAR: out->d = t.val.par.d; break;
      case STRING_PAR: out->s = t.val.par.s != NULL ? t.val.par.s : ""; break;
      case HANDLE_PAR: out->h = t.val.par.h; break;
      default:         out->kind = UNDEF_PAR; break;
    }
    return out->kind != UNDEF_PAR;
  }
  switch (t.val.type)
  {
    case INT_PAR:    out->l = t.elem.l[i]; break;
    case DOUBLE_PAR: out->d = t.elem.d[i]; break;
    case STRING_PAR: out->s = t.elem.s[i] != NULL ? t.elem.s[i] : ""; break;
    case HANDLE_PAR: out->h = t.elem.h[i]; break;
    default:         out->kind = UNDEF_PAR; break;
  }
  return out->kind != UNDEF_PAR;
}

static Elem ZeroElem(int kind)
{
  Elem e;
  e.kind = kind;
  e.l    = 0;
  e.d    = 0.0;
  e.s    = "";
  e.h    = NULL;
  return e;
}

/* Replace element `idx` of `dst`, growing with 0 / "" padding beyond the end.
   Same rules as the engine's assign_at (HANDOVER 16.6). */
static void WriteElem(Hctuple& dst, Hlong idx, Elem const& e)
{
  Hlong i;

  if (idx < 0)
    return;
  if (idx < dst.num && dst.val.type != MIXED_PAR && dst.val.type == e.kind)
  {
    switch (e.kind)
    {
      case INT_PAR:    F_set_i(&dst, e.l, idx); return;
      case DOUBLE_PAR: F_set_d(&dst, e.d, idx); return;
      case STRING_PAR: F_set_s(&dst, e.s, idx); return;
      default:         break;
    }
  }
  {
    Hlong   newnum = dst.num > idx + 1 ? dst.num : idx + 1;
    Hctuple fresh  = HCTUPLE_INITIALIZER;
    int     pad    = (dst.num > 0 && dst.val.type == STRING_PAR) ? STRING_PAR : INT_PAR;
    int     kind;
    Elem*   tmp;

    if (newnum <= 0)
      return;
    tmp = (Elem*)calloc((size_t)newnum + 1, sizeof(Elem));
    if (tmp == NULL)
      return;
    for (i = 0; i < newnum; i++)
    {
      if (i == idx)
        tmp[i] = e;
      else if (!ReadElem(dst, i, &tmp[i]))
        tmp[i] = ZeroElem(pad);
    }
    kind = tmp[0].kind;
    for (i = 1; i < newnum; i++)
      if (tmp[i].kind != kind)
      {
        kind = MIXED_PAR;
        break;
      }
    F_create_tuple_type(&fresh, (Hlong)newnum, kind);
    for (i = 0; i < newnum; i++)
    {
      switch (tmp[i].kind)
      {
        case INT_PAR:    F_set_i(&fresh, tmp[i].l, i); break;
        case DOUBLE_PAR: F_set_d(&fresh, tmp[i].d, i); break;
        case STRING_PAR: F_set_s(&fresh, tmp[i].s, i); break;
        default:         F_set_i(&fresh, 0, i); break;
      }
    }
    {
      /* A plain `dst = fresh` would be a shallow copy, and the single element
         form keeps its payload inline: F_create_tuple_type points fresh.elem at
         fresh.val, so after the copy dst.elem would still address the stack
         frame of `fresh` and reading dst[0] returned stack garbage (measured:
         `HTuple t; t[0] = 11;` answered 5046368). F_copy_tuple re-points the
         inline element at the destination, which is the whole reason
         Load(HTuple*) uses it too. */
      Hctuple old = dst;

      dst = HCTUPLE_INITIALIZER;
      F_copy_tuple(&fresh, &dst);
      F_destroy_tuple(&old);
      F_destroy_tuple(&fresh);
    }
    free(tmp);
  }
}

/* Values that stand alone (`t[1] = 5`) need a parent to point at. A small
   rotating pool keeps them alive for the duration of such an expression
   without leaking, and eight slots cover any realistic nesting. */
static HTuple* MakeValuePool(HTuple const& v)
{
  static HTuple pool[8];
  static thread_local int next = 0;
  HTuple* p = &pool[next];

  next = (next + 1) & 7;
  *p = v;
  return p;
}

static HTupleElementType KindToElementType(int kind)
{
  switch (kind)
  {
    case INT_PAR:    return eElementTypeLong;
    case DOUBLE_PAR: return eElementTypeDouble;
    case STRING_PAR: return eElementTypeString;
    case HANDLE_PAR: return eElementTypeHandle;
    case MIXED_PAR:  return eElementTypeMixed;
    default:         return eElementTypeUndef;
  }
}

/*****************************************************************************
 * HTupleElementData
 *****************************************************************************/

HTupleElementData::HTupleElementData(HTupleData* source, Hlong* index, Hlong length)
{
  mSource = source;
  mIndex  = NULL;
  mLength = 0;
  if (length > 0)
  {
    mIndex = (Hlong*)malloc((size_t)length * sizeof(Hlong));
    if (mIndex == NULL)
      return;
    if (index != NULL)
      memcpy(mIndex, index, (size_t)length * sizeof(Hlong));
    else
      mIndex[0] = 0;
    mLength = length;
  }
}

HTupleElementData::~HTupleElementData()
{
  free(mIndex);
  mIndex = NULL;
}

HTupleElementType HTupleElementData::Type(Hlong idx) const
{
  HTuple const* owner = OwnerC(mSource);
  Elem          e;

  if (owner == NULL || mIndex == NULL || idx < 0 || idx >= mLength)
    return eElementTypeUndef;
  if (!ReadElem(TupleOf(owner), mIndex[idx], &e))
    return eElementTypeUndef;
  return KindToElementType(e.kind);
}

HTupleElementType HTupleElementData::Type() const { return Type(0); }

Hlong HTupleElementData::getL(Hlong idx) const
{
  HTuple const* owner = OwnerC(mSource);
  Elem          e;

  if (owner == NULL || mIndex == NULL || idx < 0 || idx >= mLength)
    return 0;
  if (!ReadElem(TupleOf(owner), mIndex[idx], &e))
    return 0;
  if (e.kind == INT_PAR)
    return (Hlong)e.l;
  if (e.kind == DOUBLE_PAR)
    return (Hlong)e.d;
  return 0;
}

double HTupleElementData::getD(Hlong idx) const
{
  HTuple const* owner = OwnerC(mSource);
  Elem          e;

  if (owner == NULL || mIndex == NULL || idx < 0 || idx >= mLength)
    return 0.0;
  if (!ReadElem(TupleOf(owner), mIndex[idx], &e))
    return 0.0;
  if (e.kind == DOUBLE_PAR)
    return e.d;
  if (e.kind == INT_PAR)
    return (double)e.l;
  return 0.0;
}

HString HTupleElementData::getS(Hlong idx) const
{
  HTuple const* owner = OwnerC(mSource);
  Elem          e;

  if (owner == NULL || mIndex == NULL || idx < 0 || idx >= mLength)
    return HString("");
  if (!ReadElem(TupleOf(owner), mIndex[idx], &e))
    return HString("");
  return e.kind == STRING_PAR ? HString(e.s) : HString("");
}

const char* HTupleElementData::getC(Hlong idx) const
{
  HTuple const* owner = OwnerC(mSource);
  Elem          e;

  if (owner == NULL || mIndex == NULL || idx < 0 || idx >= mLength)
    return "";
  if (!ReadElem(TupleOf(owner), mIndex[idx], &e))
    return "";
  return e.kind == STRING_PAR ? e.s : "";
}

Hphandle HTupleElementData::getH(Hlong idx) const
{
  HTuple const* owner = OwnerC(mSource);
  Elem          e;

  if (owner == NULL || mIndex == NULL || idx < 0 || idx >= mLength)
    return NULL;
  if (!ReadElem(TupleOf(owner), mIndex[idx], &e))
    return NULL;
  return e.kind == HANDLE_PAR ? e.h : NULL;
}

HTuple HTupleElementData::ToTuple() const
{
  HTuple   out;
  Hctuple& dst = const_cast<Hctuple&>(out.GetHctupleRef());
  Hlong    i;

  if (mSource == NULL)
    return out;
  if (mIndex == NULL)
  {
    F_copy_tuple(&TupleOf(OwnerC(mSource)), &dst);
    return out;
  }
  for (i = 0; i < mLength; i++)
  {
    Elem e;
    if (!ReadElem(TupleOf(OwnerC(mSource)), mIndex[i], &e))
      continue;
    WriteElem(dst, dst.num, e);
  }
  return out;
}

/*****************************************************************************
 * HTupleElement
 *****************************************************************************/

void HTupleElement::CreateElement(Hlong index[], Hlong length)
{
  mElement = new HTupleElementData(reinterpret_cast<HTupleData*>(mParent),
                                   index, length);
}

HTupleElement::HTupleElement(HTuple* parent, Hlong index)
{
  mParent   = parent;
  mAttached = false;
  CreateElement(&index, 1);
}

HTupleElement::HTupleElement(HTuple* parent, Hlong index[], Hlong length)
{
  mParent   = parent;
  mAttached = false;
  CreateElement(index, length);
}

HTupleElement::HTupleElement(const HTuple* parent, Hlong index)
{
  mParent   = const_cast<HTuple*>(parent);
  mAttached = false;
  CreateElement(&index, 1);
}

HTupleElement::HTupleElement(const HTuple* parent, Hlong index[], Hlong length)
{
  mParent   = const_cast<HTuple*>(parent);
  mAttached = false;
  CreateElement(index, length);
}

HTupleElement::HTupleElement(const HTupleElement& tuple)
{
  mParent   = tuple.mParent;
  mAttached = tuple.mAttached;
  mElement  = tuple.mElement.Ref();
}

HTupleElement::HTupleElement(const HTuple& tuple)
{
  Hlong len = tuple.Length();

  mParent   = const_cast<HTuple*>(&tuple);
  mAttached = false;
  if (len <= 1)
  {
    CreateElement(NULL, len < 0 ? 0 : len);
    return;
  }
  {
    Hlong* idx = (Hlong*)malloc((size_t)len * sizeof(Hlong));
    if (idx == NULL)
      return;
    for (Hlong i = 0; i < len; i++)
      idx[i] = i;
    CreateElement(idx, len);
    free(idx);
  }
}

HTupleElement::HTupleElement(Hlong l) : HTupleElement(*MakeValuePool(l)) {}
HTupleElement::HTupleElement(int i) : HTupleElement((Hlong)i) {}
HTupleElement::HTupleElement(double d) : HTupleElement(*MakeValuePool(d)) {}
HTupleElement::HTupleElement(const HString& s) : HTupleElement(*MakeValuePool(s)) {}

/* A handle element. HTuple(HHandle) is still a placeholder body, so this keeps
   an empty tuple instead of recursing into it; the handle value is not read
   back through this route. */
HTupleElement::HTupleElement(const HHandle& h)
    : HTupleElement(*MakeValuePool(HTuple()))
{
  (void)h;
}

HTupleElement::HTupleElement(const char* s)
    : HTupleElement(*MakeValuePool(s != NULL ? s : ""))
{
}

HTupleElement::HTupleElement(const wchar_t* s)
    : HTupleElement(*MakeValuePool(s != NULL ? s : L""))
{
}

HTupleElement::~HTupleElement() {}

HTupleElement& HTupleElement::operator=(const HTupleElement& element)
{
  HTuple tmp;

  if (this == &element)
    return *this;
  tmp = element.ToTuple();
  if (mParent != NULL && mElement.Ref() != NULL && mElement->GetIndex() != NULL)
  {
    Hctuple const& src = TupleOf(&tmp);
    Hctuple&       dst = const_cast<Hctuple&>(TupleOf(mParent));
    Hlong*         idx = mElement->GetIndex();
    Hlong          n   = mElement->GetLength();
    Hlong          k;

    for (k = 0; k < n; k++)
    {
      Elem  e;
      Hlong vi = (src.num == 1) ? 0 : k;
      if (!ReadElem(src, vi, &e))
        e = ZeroElem(INT_PAR);
      WriteElem(dst, idx[k], e);
    }
  }
  return *this;
}

HTupleElementType HTupleElement::Type(Hlong idx) const
{
  return mElement.Ref() != NULL ? mElement->Type(idx) : eElementTypeUndef;
}

HTupleElementType HTupleElement::Type() const { return Type(0); }

Hlong HTupleElement::ParentLength() const
{
  return mParent != NULL ? TupleOf(mParent).num : 0;
}

bool HTupleElement::IndexInBounds() const
{
  Hlong* idx;

  if (mParent == NULL || mElement.Ref() == NULL)
    return false;
  idx = mElement->GetIndex();
  return idx != NULL && idx[0] >= 0 && idx[0] < TupleOf(mParent).num;
}

Hlong* HTupleElement::Index() const
{
  return mElement.Ref() != NULL ? mElement->GetIndex() : NULL;
}

Hlong HTupleElement::Length() const
{
  return mElement.Ref() != NULL ? mElement->GetLength() : 0;
}

int         HTupleElement::I() const { return (int)L(0); }
Hlong       HTupleElement::L(Hlong idx) const { return mElement.Ref() ? mElement->L(idx) : 0; }
Hlong       HTupleElement::L() const { return L(0); }
double      HTupleElement::D(Hlong idx) const { return mElement.Ref() ? mElement->D(idx) : 0.0; }
double      HTupleElement::D() const { return D(0); }
HString     HTupleElement::S(Hlong idx) const { return mElement.Ref() ? mElement->S(idx) : HString(""); }
HString     HTupleElement::S() const { return S(0); }
const char* HTupleElement::C(Hlong idx) const { return mElement.Ref() ? mElement->C(idx) : ""; }
const char* HTupleElement::C() const { return C(0); }
/* The shipped body hands the Hphandle over to the HHandle constructor with
   copy = true (docs/decomp/halconcpp.dll, _H@HTupleElement...QEBA_AVHHandle):
   the element keeps owning its reference, so this must copy, not adopt. */
HHandle     HTupleElement::H(Hlong idx) const
{
  if (!mElement.Ref())
    return HHandle();
  return HHandle(mElement->H(idx), true);
}
HHandle     HTupleElement::H() const { return H(0); }

HTuple HTupleElement::ToTuple() const
{
  return mElement.Ref() != NULL ? mElement->ToTuple() : HTuple();
}

/*****************************************************************************
 * HTuple::operator[], Length and Type
 *****************************************************************************/

HTupleElement HTuple::operator[](Hlong index)
{
  return HTupleElement(this, index);
}

const HTupleElement HTuple::operator[](Hlong index) const
{
  return HTupleElement(this, index);
}

HTupleElement HTuple::operator[](const HTuple& index)
{
  Hctuple const& t = index.GetHctupleRef();
  Hlong          n = t.num;

  if (n < 1)
    return HTupleElement(this, 0);
  if (n == 1)
  {
    Elem  e;
    Hlong one = 0;
    if (ReadElem(t, 0, &e))
      one = (e.kind == DOUBLE_PAR) ? (Hlong)e.d : (Hlong)e.l;
    return HTupleElement(this, one);
  }
  {
    Hlong*        idx = (Hlong*)malloc((size_t)n * sizeof(Hlong));
    HTupleElement out(this, idx, n);
    Hlong         i;

    if (idx != NULL)
    {
      for (i = 0; i < n; i++)
      {
        Elem e;
        idx[i] = ReadElem(t, i, &e)
                     ? (e.kind == DOUBLE_PAR ? (Hlong)e.d : (Hlong)e.l)
                     : 0;
      }
      free(idx);
    }
    return out;
  }
}

const HTupleElement HTuple::operator[](const HTuple& index) const
{
  return const_cast<HTuple*>(this)->operator[](index);
}

/* HTupleData is only forward declared here; GetHctupleRef() reaches it from
   cpp_types.cpp where the real definition lives. */
Hlong HTuple::Length() const
{
  return GetHctupleRef().num;
}

HTupleType HTuple::Type() const
{
  Hctuple const& t = GetHctupleRef();

  if (t.num == 0)
    return eTupleTypeEmpty;
  switch (t.val.type)
  {
    case INT_PAR:    return eTupleTypeLong;
    case DOUBLE_PAR: return eTupleTypeDouble;
    case STRING_PAR: return eTupleTypeString;
    case HANDLE_PAR: return eTupleTypeHandle;
    case MIXED_PAR:  return eTupleTypeMixed;
    default:         return eTupleTypeEmpty;
  }
}

/* tuple_string -- the shipped HTuple::TupleString is one operator call
   (halconcpp.dll 0x3fcac0: HalconAPI::PreCall(0xb6) with the tuple and the
   format, i.e. tuple_string, opid 182), so its argument is a printf conversion
   without the leading '%'. test_jit_speedup.hdev prints its timings with ".1f".
   An empty format prints each element with its own type. A long is passed
   through "%lld" so a 64 bit value does not lose its upper half to an int sized
   conversion. */
HTuple HTuple::TupleString(const HTuple& Format) const
{
  Hctuple const& src = GetHctupleRef();
  Hctuple        out = HCTUPLE_INITIALIZER;
  Hlong          n   = src.num;
  char const*    fmt = NULL;
  char           conv = 0;
  Hlong          i;

  if (Format.Length() > 0)
    fmt = Format[0].C();
  if (fmt != NULL && fmt[0] == '\0')
    fmt = NULL;
  if (fmt != NULL)
  {
    size_t k = strlen(fmt);

    while (k > 0)
    {
      char c = fmt[k - 1];
      if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
      {
        conv = c;
        break;
      }
      k--;
    }
    if (conv == 0)
      fmt = NULL;
  }
  if (n <= 0)
  {
    F_create_tuple(&out, 0);
    {
      HTuple empty;

      empty.MoveFromHctuple(out);
      return empty;
    }
  }
  F_create_tuple_type(&out, n, STRING_PAR);
  for (i = 0; i < n; i++)
  {
    Elem e;
    char buf[512];

    if (!ReadElem(src, i, &e))
    {
      F_set_s(&out, "", i);
      continue;
    }
    if (fmt == NULL)
    {
      if (e.kind == STRING_PAR)
        snprintf(buf, sizeof(buf), "%s", e.s != NULL ? e.s : "");
      else if (e.kind == INT_PAR)
        snprintf(buf, sizeof(buf), "%lld", (long long)e.l);
      else
        snprintf(buf, sizeof(buf), "%g", e.d);
    }
    else
    {
      char        spec[64];
      int         body = (int)strlen(fmt) - 1; /* everything in front of conv */
      char const* text = (e.kind == STRING_PAR && e.s != NULL) ? e.s : "";

      switch (conv)
      {
        case 'd':
        case 'i':
        case 'u':
        case 'o':
        case 'x':
        case 'X':
        case 'c':
          snprintf(spec, sizeof(spec), "%%%.*sll%c", body, fmt, conv);
          snprintf(buf, sizeof(buf), spec,
                   (long long)(e.kind == DOUBLE_PAR ? (INT4_8)e.d : e.l));
          break;
        case 's':
          snprintf(spec, sizeof(spec), "%%%.*s%c", body, fmt, conv);
          snprintf(buf, sizeof(buf), spec, text);
          break;
        default:
          snprintf(spec, sizeof(spec), "%%%.*s%c", body, fmt, conv);
          snprintf(buf, sizeof(buf), spec,
                   e.kind == DOUBLE_PAR ? e.d : (double)e.l);
          break;
      }
      if (buf[0] == '\0' && conv == 'c')
        snprintf(buf, sizeof(buf), "%c", 0);
    }
    F_set_s(&out, buf, i);
  }
  HTuple result;
  result.MoveFromHctuple(out);
  return result;
}

} // namespace HalconCpp
