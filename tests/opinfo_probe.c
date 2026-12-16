/* probe: T_get_param_names / T_get_operator_info answers for get_image_size,
 * through the halconc.dll that is first on the loader path. */
#include <stdio.h>
#include "HalconC.h"

int main(void)
{
  Htuple name, slot, a, b, c, d, info;
  Herror err;

  setvbuf(stdout, NULL, _IONBF, 0);
  name = (Htuple)HCTUPLE_INITIALIZER;
  slot = (Htuple)HCTUPLE_INITIALIZER;
  a = (Htuple)HCTUPLE_INITIALIZER;
  b = (Htuple)HCTUPLE_INITIALIZER;
  c = (Htuple)HCTUPLE_INITIALIZER;
  d = (Htuple)HCTUPLE_INITIALIZER;
  info = (Htuple)HCTUPLE_INITIALIZER;
  F_create_tuple_s(&name, "get_image_size");

  err = T_get_param_names(name, &a, &b, &c, &d);
  printf("param_names err=%d inpobj=%lld outpobj=%lld inpctrl=%lld outpctrl=%lld\n",
         (int)err, (long long)a.num, (long long)b.num, (long long)c.num,
         (long long)d.num);
  if (a.num > 0) printf("  inpobj[0]=%s\n", a.elem.s[0]);
  if (d.num > 0) printf("  outpctrl[0]=%s\n", d.elem.s[0]);

  F_create_tuple_i(&slot, 0);
  err = T_get_operator_info(name, slot, &info);
  printf("opinfo slot0 err=%d num=%lld", (int)err, (long long)info.num);
  if (info.num > 0)
    printf(" [0]=%s", info.elem.s != NULL ? info.elem.s[0] : "?");
  printf("\n");
  F_destroy_tuple(&info);

  F_create_tuple_i(&slot, 1);
  err = T_get_operator_info(name, slot, &info);
  printf("opinfo slot1 err=%d num=%lld", (int)err, (long long)info.num);
  if (info.num > 0)
    printf(" [0]=%s", info.elem.s != NULL ? info.elem.s[0] : "?");
  printf("\n");

  F_destroy_tuple(&name);
  F_destroy_tuple(&slot);
  F_destroy_tuple(&a);
  F_destroy_tuple(&b);
  F_destroy_tuple(&c);
  F_destroy_tuple(&d);
  F_destroy_tuple(&info);
  return 0;
}
