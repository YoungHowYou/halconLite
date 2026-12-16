/* Replays the dict bridge an extension package uses on its input dictionary:
 * HPGetPPar -> HTuple -> GetDictParam("keys") -> GetDictObject/GetDictTuple per
 * key -> TupleToJson. The package's seg operators answer "字典缺少 '工程路径'"
 * when a key does not survive that round trip, so this prints every step.
 *
 * Build: tests/cpp/build_dict_bridge.bat
 */
#include "HalconCpp.h"

#include <cstdio>
#include <string>

using namespace HalconCpp;

static const char* TypeName(int t)
{
  switch (t)
  {
    case eElementTypeLong:
      return "long";
    case eElementTypeDouble:
      return "double";
    case eElementTypeString:
      return "string";
    case eElementTypeHandle:
      return "handle";
    default:
      return "other";
  }
}

int main()
{
  try
  {
    HTuple keys, tuple;
    HObject obj;
    Hlong   i;

    HTuple dict;
    CreateDict(&dict);
    SetDictTuple(dict, "工程路径", "./config/AlgConfig/semseg_576_int8.xml");
    SetDictTuple(dict, "使用设备", "CPU");
    SetDictTuple(dict, "Stride", 512);

    GetDictParam(dict, "keys", HTuple(), &keys);
    printf("keys length = %lld\n", (long long)keys.Length());
    for (i = 0; i < keys.Length(); i++)
      printf("  key[%lld] = %s\n", (long long)i, keys[i].S().Text());

    for (i = 0; i < keys.Length(); i++)
    {
      const HString key = keys[i].S();

      printf("-- %s\n", key.Text());
      /* step (1) of the bridge: an object read must fail for a tuple-valued key,
         which is how the package skips to step (2) */
      try
      {
        GetDictObject(&obj, dict, key);
        printf("   get_dict_object: no error\n");
      }
      catch (HException& e)
      {
        printf("   get_dict_object: %d %s\n", (int)e.ErrorCode(),
               e.ErrorMessage().Text());
      }

      try
      {
        GetDictTuple(dict, key, &tuple);
        printf("   get_dict_tuple: length=%lld type0=%s", (long long)tuple.Length(),
               tuple.Length() > 0 ? TypeName((int)tuple[0].Type()) : "-");
        if (tuple.Length() > 0 && tuple[0].Type() == eElementTypeString)
          printf(" s0=%s", tuple[0].S().Text());
        printf("\n");
      }
      catch (HException& e)
      {
        printf("   get_dict_tuple: %d %s\n", (int)e.ErrorCode(),
               e.ErrorMessage().Text());
      }
    }
  }
  catch (HException& e)
  {
    printf("HException %d: %s\n", (int)e.ErrorCode(), e.ErrorMessage().Text());
    return 1;
  }
  return 0;
}
