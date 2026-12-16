// halconcpp link acceptance test.
//
// This is a *link* test. It references a representative set of exported C++
// symbols so a missing one fails the build, but it must not actually call
// them: most bodies are still generated placeholders (see the header of
// source/interfaces/CPP/generated/stubs.cpp). Taking the address of a symbol is
// enough to make the linker resolve it.
#include "halconcpp/HalconCpp.h"

#include <cstdio>

using namespace HalconCpp;

int main()
{
  /* out of line class members, including the int overloads that only exist
     with HCPP_INT_OVERLOADS and the wide char accessor from
     _NATIVE_WCHAR_T_DEFINED */
  (void)&HImage::ReadImage;
  (void)&HRegion::GenRectangle1;
  (void)&HRegion::AreaCenter;
  (void)&HObjectBase::SetKey;
  (void)&HObjectBase::Key;
  (void)&HString::TextW;

  /* namespace level procedural operators */
  (void)&AccessChannel;
  (void)&AbsDiffImage;

  /* static data member with an out of class definition */
  (void)&HObjectBase::UNDEF;

  printf("halconcpp link ok\n");
  return 0;
}