/* Checks the HTuple(Hcpar*, Hlong) construction against the dict API.
 *
 * An extension package receives its control parameters as Hcpar (HPGetPPar) and
 * rebuilds a tuple from them; the dict handle arrives that way. The shipped
 * HTuple keeps a homogeneous parameter list homogeneous -- one handle stays a
 * plain handle tuple -- while a mixed element block is only used when the types
 * really differ. Everything downstream (get_dict_param and the whole dict API)
 * distinguishes those two layouts, so this compares both shapes.
 *
 * Build: tests/cpp/build_dict_bridge.bat
 */
#include "HalconCpp.h"

#include <cstdio>

using namespace HalconCpp;

static void TryKeys(const char* who, const HTuple& handle)
{
  try
  {
    HTuple keys;

    GetDictParam(handle, "keys", HTuple(), &keys);
    printf("%s: ok, %lld keys\n", who, (long long)keys.Length());
  }
  catch (HException& e)
  {
    printf("%s: %d %s\n", who, (int)e.ErrorCode(), e.ErrorMessage().Text());
  }
}

int main()
{
  HTuple dict;

  try
  {
    CreateDict(&dict);
    SetDictTuple(dict, "工程路径", "./config/AlgConfig/semseg_576_int8.xml");
    SetDictTuple(dict, "使用设备", "CPU");

    TryKeys("plain handle tuple", dict);

    /* the shape HPGetPPar hands an operator body for a handle parameter */
    Hcpar par;
    HTuple from_cpar;

    par.par.h = (Hphandle)(intptr_t)dict[0].H().GetHandle();
    par.type  = HANDLE_PAR;
    from_cpar = HTuple(&par, 1);
    printf("from Hcpar: length=%lld type=%d\n", (long long)from_cpar.Length(),
           (int)from_cpar[0].Type());
    TryKeys("HTuple(Hcpar)", from_cpar);
  }
  catch (HException& e)
  {
    printf("HException %d: %s\n", (int)e.ErrorCode(), e.ErrorMessage().Text());
    return 1;
  }
  return 0;
}
