/* cpp_probe -- our halconcpp basics: HString/HTuple/HSystem */
#include <cstdio>
#include "halconcpp/HalconCpp.h"
#include "HalconC.h"

int main()
{
  try
  {
    HalconCpp::HString s("hello");
    std::printf("HString TextA=[%s] Length=%lld IsEmpty=%d\n", s.TextA(),
                (long long)s.Length(), (int)s.IsEmpty());
    HalconCpp::HTuple t(42);
    std::printf("HTuple len=%lld L=%lld\n", (long long)t.Length(),
                (long long)t[0].L());
    HalconCpp::HTuple u("world");
    std::printf("HTuple str=%s\n", u[0].S().TextA());
    HalconCpp::HSystem::SetSystem("width", HalconCpp::HTuple(640));
    HalconCpp::HTuple v;
    HalconCpp::GetSystem("width", &v);
    std::printf("GetSystem width=%lld\n", (long long)v[0].L());
    {
      Hctuple raw = HCTUPLE_INITIALIZER;
      F_create_tuple_i(&raw, 1);
      HalconCpp::HTuple value(raw, true);
      HalconCpp::HTuple const& t = value;
      Hlong n = t.Length();
      std::printf("dump n=%lld: ", (long long)n);
      if (n > 0)
      {
        HalconCpp::HTupleElement e = t[0];
        std::printf("type=%d ", (int)e.Type());
        switch (e.Type())
        {
          case HalconCpp::eElementTypeString:
            std::printf("str[%s]", e.S().TextA());
            break;
          case HalconCpp::eElementTypeDouble:
            std::printf("d[%g]", e.D());
            break;
          case HalconCpp::eElementTypeHandle:
            std::printf("h");
            break;
          default:
            std::printf("l[%lld]", (long long)e.L());
            break;
        }
      }
      std::printf("\n");
      F_destroy_tuple(&raw);
    }
    {
      HalconCpp::HTuple w(42);
      unsigned char raw[64];
      memcpy(raw, &w, 64);
      std::printf("HTuple bytes:");
      for (int i = 0; i < 48; i++) std::printf(" %02x", raw[i]);
      std::printf("\n");
      void* dp;
      memcpy(&dp, raw + 0x10, 8);
      std::printf("mDataPtr=%p bytes:", dp);
      unsigned char d[96];
      memcpy(d, dp, 96);
      for (int i = 0; i < 80; i++) std::printf(" %02x", d[i]);
      std::printf("\n");
    }
    {
      HalconCpp::HTuple a(5);
      HalconCpp::HTuple b;
      b = a;
      std::printf("assign: len=%lld L=%lld a.len=%lld\n", (long long)b.Length(),
                  (long long)b[0].L(), (long long)a.Length());
      HalconCpp::HTuple c = a;
      std::printf("copyctor: len=%lld L=%lld a.len=%lld\n", (long long)c.Length(),
                  (long long)c[0].L(), (long long)a.Length());
    }
    {
      HalconCpp::HTuple row(0), col(0), w(415), h(411);
      std::printf("open args: row=%lld col=%lld width=%lld height=%lld\n",
                  (long long)row[0].L(), (long long)col[0].L(),
                  (long long)w[0].L(), (long long)h[0].L());
      HalconCpp::HTuple width2 = w / 2;
      std::printf("w/2=%s -> %lld\n", width2.ToString().TextA(),
                  (long long)width2[0].L());
    }
    std::printf("PROBE-OK\n");
  }
  catch (HalconCpp::HException& e)
  {
    std::printf("HException %d: %s\n", (int)e.ErrorCode(),
                e.ErrorMessage().TextA());
  }
  return 0;
}
