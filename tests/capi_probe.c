/* probe plain-C halconc introspection functions against the shipped DLL */
#include <stdio.h>
#include "HalconC.h"

extern int get_operator_id(char const* name);
extern Herror get_operator_info(char const* op, char const* slot,
                                char* info);
extern Herror get_param_info(char const* op, char const* par,
                             char const* slot, char* info);
extern Herror test_equal_obj(Hobject o1, Hobject o2, Hlong* equal);

int main(void)
{
  static char buf[4096];
  Herror err;
  Hlong eq = -1;

  setvbuf(stdout, NULL, _IONBF, 0);
  printf("id(get_image_size)=%d\n", get_operator_id("get_image_size"));
  printf("id(tuple_length)=%d\n", get_operator_id("tuple_length"));
  printf("id(no_such_op_xyz)=%d\n", get_operator_id("no_such_op_xyz"));
  printf("id(empty)=%d\n", get_operator_id(""));

  err = get_operator_info("get_image_size", "signature", buf);
  printf("opinfo signature err=%d '%s'\n", (int)err, buf);
  err = get_operator_info("get_image_size", "num_output_ctrl", buf);
  printf("opinfo num_output_ctrl err=%d '%s'\n", (int)err, buf);

  err = get_param_info("get_image_size", "Width", "signature", buf);
  printf("paraminfo Width signature err=%d '%s'\n", (int)err, buf);

  err = test_equal_obj((Hobject)0, (Hobject)0, &eq);
  printf("test_equal_obj err=%d eq=%lld\n", (int)err, (long long)eq);
  return 0;
}
