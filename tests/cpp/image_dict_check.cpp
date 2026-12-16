/* gen_image1 -> set_dict_object -> get_dict_object -> get_image_pointer1
 *
 * The engine driver puts its cv::Mat into a HALCON image with GenImage1 and the
 * script later stores that image in a dict; the extension package then reads it
 * back and asks for the pixel pointer. This walks exactly that chain and prints
 * the pointer/size at every step.
 *
 * Build: tests/cpp/build_pkg_boundary_checks.bat
 */
#include "HalconCpp.h"

#include <cstdio>
#include <cstring>
#include <vector>

using namespace HalconCpp;

int main()
{
  const int w = 640, h = 480;
  std::vector<unsigned char> pixels((size_t)w * h, 128);

  try
  {
    HObject img, back;
    HTuple  dict;

    GenImage1(&img, "byte", w, h,
              HTuple((Hlong)(intptr_t)pixels.data()));
    {
      HTuple ptr, type, ww, hh;

      GetImagePointer1(img, &ptr, &type, &ww, &hh);
      printf("gen_image1     : ptr-same=%d type=%s %lldx%lld\n",
             (void*)(intptr_t)ptr[0].L() == (void*)pixels.data(),
             type[0].S().Text(), (long long)ww[0].L(), (long long)hh[0].L());
    }

    CreateDict(&dict);
    SetDictObject(img, dict, "InputImage");

    GetDictObject(&back, dict, "InputImage");
    {
      HTuple ptr, type, ww, hh;

      GetImagePointer1(back, &ptr, &type, &ww, &hh);
      printf("dict round trip: ptr-same=%d type=%s %lldx%lld\n",
             (void*)(intptr_t)ptr[0].L() == (void*)pixels.data(),
             type[0].S().Text(), (long long)ww[0].L(), (long long)hh[0].L());
    }

    /* the package's HalconImageToMat picks the accessor from count_channels */
    {
      HTuple ch;

      CountChannels(back, &ch);
      printf("count_channels : %lld\n", (long long)ch[0].L());
    }
  }
  catch (HException& e)
  {
    printf("HException %d: %s\n", (int)e.ErrorCode(), e.ErrorMessage().Text());
    return 1;
  }
  return 0;
}
