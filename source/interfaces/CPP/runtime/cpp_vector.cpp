/*****************************************************************************
 * cpp_vector.cpp -- HVector, HTupleVector and HObjectVector
 *
 * Recovered from docs/decomp/halconcpp.dll.  HVector holds two things:
 *
 *   +8   Hlong      mDimension
 *   +16  Hvector*   mVector
 *
 * HVector::Dimension() shares its machine code with HSmartPtr::operator->,
 * i.e. it is a plain read of the +8 slot.  HVector::Length() is
 *
 *     if (mDimension <= 0) return 0;
 *     return (mVector->end - mVector->begin) / sizeof(void*);
 *
 * which is the layout of an MSVC std::vector.  The header only forward
 * declares "class Hvector", so this is an internal container, not the C layer
 * type of the same name ("typedef Hlong Hvector" in halconc/Hvector.h); the two
 * cannot be mixed in one translation unit.  The container therefore is a
 * std::vector of element pointers, exactly as the arithmetic above expects.
 *****************************************************************************/

/* Same three defines stubs.cpp uses. */
#define HCPP_LEGACY_API 1
#define HCPP_LEGACY_HANDLE_API 1
#define _NATIVE_WCHAR_T_DEFINED 1

#include "halconcpp/HalconCpp.h"

#include <vector>

namespace HalconCpp
{

/* The forward declared container.  Deriving from std::vector keeps the
   _Myfirst / _Mylast pair at offset 0, which is what Length() walks. */
class Hvector : public std::vector<HVector*>
{
public:
  ~Hvector()
  {
    for (size_t i = 0; i < size(); i++)
      delete (*this)[i];
  }

private:
  /* elements are owned by the container; copying one would double free */
  Hvector(const Hvector&);
  Hvector& operator=(const Hvector&);

public:
  Hvector() {}
  Hvector(size_t n) : std::vector<HVector*>(n, (HVector*)0) {}
};

/*****************************************************************************
 * HVector
 *****************************************************************************/

/* The container starts empty: mDimension only says how many index levels a
   sub vector has.  Measured: HCenCreateTupleVector(1) answers length 0 right
   after creation, and only HCenSetTupleVectorElementTuple grows it. */
HVector::HVector(Hlong dimension) : mDimension(dimension), mVector(NULL)
{
  if (dimension > 0)
    mVector = new Hvector();
}

HVector::HVector(const HVector& vector)
  : mDimension(vector.mDimension), mVector(NULL)
{
  if (vector.mVector == NULL)
    return;
  mVector = new Hvector();
  for (size_t i = 0; i < vector.mVector->size(); i++)
    mVector->push_back((*vector.mVector)[i] != NULL
                           ? (*vector.mVector)[i]->Clone()
                           : (HVector*)0);
}

HVector::~HVector()
{
  delete mVector;
  mVector = NULL;
}

Hlong HVector::Length() const
{
  if (mDimension <= 0 || mVector == NULL)
    return 0;
  return (Hlong)mVector->size();
}


/*****************************************************************************
 * HTupleVector / HObjectVector
 *
 * HTupleVector(Hlong) is inline in the header and already forwards the
 * dimension.  HObjectVector(Hlong) is out of line and the generated
 * placeholder forwarded 0 instead, which is why HCenGetObjectVectorDimension
 * answered 0 for a vector created with dimension 1.
 *****************************************************************************/

HObjectVector::HObjectVector(Hlong dimension) : HVector(dimension) {}

/* implemented.txt skips every overload of the name, so the copy
   constructor has to be here too or the DLL loses that export
   (measured: omitting it made hrun fail with STATUS_ENTRYPOINT_NOT_FOUND). */
HObjectVector::HObjectVector(const HObjectVector& vector) : HVector(vector) {}

/*****************************************************************************
 * HVector family: the parts the shipped header declares out of line
 *****************************************************************************
 *
 * The generated placeholders answered every one of these with "return *this",
 * which makes indexing silently do nothing. use_vector_variables.cpp writes
 *
 *     g_object_vector[1].O() = image_1;   g_tuple_vector[1][0].T() = 3.0;
 *
 * so indexing has to grow the vector and hand back a reference to the element,
 * and the leaf accessors have to reach the stored object / tuple.
 *
 * Element storage is the same std::vector<HVector*> the Length() arithmetic
 * walks. An index beyond the end is filled with default elements, which is the
 * documented non-const behaviour ("the vector will be enlarged to accommodate
 * the index").
 *****************************************************************************/

void HVector::AssertDimension(Hlong dimension) const
{
  if (mDimension != dimension)
    throw HVectorAccessException("vector dimension mismatch");
}

/* A vector of dimension 0 is a leaf: it holds one object or one tuple and has
   no elements to index. Growing one anyway leaves mDimension and the element
   count disagreeing, which is what made the first GetIconicVarVector crash with
   a heap error. The recorded behaviour of the shipped class is to raise. */
void HVector::AssertSize(Hlong index)
{
  if (mDimension <= 0)
    throw HVectorAccessException("vector of dimension 0 has no elements");
  if (index < 0)
    throw HVectorAccessException("vector index out of range");
  if (mVector == NULL)
    mVector = new Hvector();
  while ((Hlong)mVector->size() <= index)
    mVector->push_back(GetDefaultElement());
}

void HVector::ClearImpl() {}

HVector& HVector::Clear()
{
  if (mVector != NULL)
  {
    for (size_t i = 0; i < mVector->size(); i++)
      delete (*mVector)[i];
    mVector->clear();
  }
  ClearImpl();
  return *this;
}

HVector& HVector::Remove(Hlong index)
{
  if (mVector != NULL && index >= 0 && index < (Hlong)mVector->size())
  {
    delete (*mVector)[(size_t)index];
    mVector->erase(mVector->begin() + index);
  }
  return *this;
}

HVector& HVector::Insert(Hlong index, const HVector& vector)
{
  if (mVector != NULL && index >= 0 && index <= (Hlong)mVector->size())
    mVector->insert(mVector->begin() + index, vector.Clone());
  return *this;
}

HVector& HVector::operator[](Hlong index)
{
  AssertSize(index);
  return *(*mVector)[(size_t)index];
}

const HVector& HVector::operator[](Hlong index) const
{
  if (mVector == NULL || index < 0 || index >= (Hlong)mVector->size() ||
      (*mVector)[(size_t)index] == NULL)
    throw HVectorAccessException("vector index out of range");
  return *(*mVector)[(size_t)index];
}

HVector& HVector::operator=(const HVector& vector)
{
  if (this == &vector)
    return *this;
  Clear();
  mDimension = vector.mDimension;
  if (vector.mVector != NULL)
  {
    if (mVector == NULL)
      mVector = new Hvector();
    for (size_t i = 0; i < vector.mVector->size(); i++)
      mVector->push_back((*vector.mVector)[i] != NULL
                             ? (*vector.mVector)[i]->Clone()
                             : (HVector*)0);
  }
  return *this;
}

bool HVector::EqualImpl(const HVector& vector) const
{
  Hlong n = Length();

  if (n != vector.Length())
    return false;
  for (Hlong i = 0; i < n; i++)
    if ((*this)[i] != vector[i])
      return false;
  return true;
}

bool HVector::operator==(const HVector& vector) const
{
  if (mDimension != vector.mDimension)
    return false;
  return EqualImpl(vector);
}

bool HVector::operator!=(const HVector& vector) const
{
  return !(*this == vector);
}

/* HObjectVector and HTupleVector narrow the parameter type of the comparison
   HVector already implements. implemented.txt hands both classes to this file,
   so without these four bodies the generated placeholders disappear and the
   shipped symbol names go missing from the export table. */
bool HObjectVector::operator==(const HObjectVector& vector) const
{
  return HVector::operator==(vector);
}

bool HObjectVector::operator!=(const HObjectVector& vector) const
{
  return !HVector::operator==(vector);
}

bool HTupleVector::operator==(const HTupleVector& vector) const
{
  return HVector::operator==(vector);
}

bool HTupleVector::operator!=(const HTupleVector& vector) const
{
  return !HVector::operator==(vector);
}

HVector* HVector::Clone() const
{
  return CloneImpl();
}

HVector* HVector::ConcatImpl(const HVector& vector) const
{
  HVector* out = CloneImpl();

  if (out == NULL)
    return NULL;
  for (Hlong i = 0; i < vector.Length(); i++)
    out->Insert(out->Length(), vector[i]);
  return out;
}

HString HVector::ToString() const
{
  HString s("[");

  for (Hlong i = 0; i < Length(); i++)
  {
    if (i > 0)
      s += ",";
    s += "?";
  }
  s += "]";
  return s;
}

/*****************************************************************************
 * HTupleVector
 *****************************************************************************/

HTupleVector::HTupleVector(const HTuple& tuple, Hlong block_size) : HVector(1)
{
  Hlong n = tuple.Length();
  Hlong at = 0;

  if (block_size < 1)
    block_size = 1;
  while (at < n)
  {
    Hlong take = n - at < block_size ? n - at : block_size;
    HTuple part;

    for (Hlong k = 0; k < take; k++)
      part = part.TupleConcat(tuple[at + k]);
    Insert(Length(), HTupleVector(part));
    at += take;
  }
}

HTupleVector::HTupleVector(const HTupleVector& vector)
  : HVector(vector), mTuple(vector.mTuple)
{
}

const HTuple& HTupleVector::T() const { return mTuple; }

HTuple& HTupleVector::T() { return mTuple; }

HTupleVector& HTupleVector::operator=(const HTupleVector& vector)
{
  if (this == &vector)
    return *this;
  HVector::operator=(vector);
  mTuple = vector.mTuple;
  return *this;
}

HTupleVector& HTupleVector::operator[](Hlong index)
{
  return static_cast<HTupleVector&>(HVector::operator[](index));
}

const HTupleVector& HTupleVector::operator[](Hlong index) const
{
  return static_cast<const HTupleVector&>(HVector::operator[](index));
}

HTupleVector& HTupleVector::Clear()
{
  mTuple.Clear();
  HVector::Clear();
  return *this;
}

HTupleVector& HTupleVector::Remove(Hlong index)
{
  HVector::Remove(index);
  return *this;
}

HTupleVector& HTupleVector::Insert(Hlong index, const HTupleVector& vector)
{
  HVector::Insert(index, vector);
  return *this;
}

HTupleVector HTupleVector::Concat(const HTupleVector& vector)
{
  HTupleVector out(0);

  out.Clear();
  for (Hlong i = 0; i < Length(); i++)
    out.Insert(out.Length(), (*this)[i]);
  for (Hlong i = 0; i < vector.Length(); i++)
    out.Insert(out.Length(), vector[i]);
  return out;
}

bool HTupleVector::EqualImpl(const HVector& vector) const
{
  if (mTuple != static_cast<const HTupleVector&>(vector).mTuple)
    return false;
  return HVector::EqualImpl(vector);
}

HVector* HTupleVector::CloneImpl() const
{
  HTupleVector* out = new HTupleVector(*this);

  return out;
}

HVector* HTupleVector::GetDefaultElement() const
{
  /* A gap in a dimension-n vector is a dimension-(n-1) sub vector, not a leaf:
     HTupleVector tv(2); tv[0][1].T() = 0.5 has to reach two levels down. */
  if (mDimension > 1)
    return new HTupleVector(mDimension - 1);
  return new HTupleVector(HTuple());
}

HString HTupleVector::ToString() const
{
  if (mDimension == 0)
    return mTuple.ToString();
  return HVector::ToString();
}

HTuple HTupleVector::ConvertVectorToTuple() const
{
  HTuple out;

  for (Hlong i = 0; i < Length(); i++)
    out = out.TupleConcat((*this)[i].ConvertVectorToTuple());
  if (mDimension == 0)
    out = out.TupleConcat(mTuple);
  return out;
}

/*****************************************************************************
 * HObjectVector
 *****************************************************************************/

const HObject& HObjectVector::O() const { return mObject; }

HObject& HObjectVector::O() { return mObject; }

HObjectVector& HObjectVector::operator=(const HObjectVector& vector)
{
  if (this == &vector)
    return *this;
  HVector::operator=(vector);
  mObject = vector.mObject;
  return *this;
}

HObjectVector& HObjectVector::operator[](Hlong index)
{
  return static_cast<HObjectVector&>(HVector::operator[](index));
}

const HObjectVector& HObjectVector::operator[](Hlong index) const
{
  return static_cast<const HObjectVector&>(HVector::operator[](index));
}

HObjectVector& HObjectVector::Clear()
{
  HVector::Clear();
  mObject = HObject();
  return *this;
}

HObjectVector& HObjectVector::Remove(Hlong index)
{
  HVector::Remove(index);
  return *this;
}

HObjectVector& HObjectVector::Insert(Hlong index, const HObjectVector& vector)
{
  HVector::Insert(index, vector);
  return *this;
}

HObjectVector HObjectVector::Concat(const HObjectVector& vector)
{
  HObjectVector out(0);

  out.Clear();
  for (Hlong i = 0; i < Length(); i++)
    out.Insert(out.Length(), (*this)[i]);
  for (Hlong i = 0; i < vector.Length(); i++)
    out.Insert(out.Length(), vector[i]);
  return out;
}

bool HObjectVector::EqualImpl(const HVector& vector) const
{
  if (mObject != static_cast<const HObjectVector&>(vector).mObject)
    return false;
  return HVector::EqualImpl(vector);
}

HVector* HObjectVector::CloneImpl() const
{
  HObjectVector* out = new HObjectVector(*this);

  return out;
}

HVector* HObjectVector::GetDefaultElement() const
{
  if (mDimension > 1)
    return new HObjectVector(mDimension - 1);
  return new HObjectVector(HObject());
}

HString HObjectVector::ToString() const
{
  if (mDimension == 0)
    return HString("object");
  return HVector::ToString();
}

} // namespace HalconCpp