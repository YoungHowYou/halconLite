/* tpro_param_num.c test -- T_get_param_num against the dumped implementation names
 *
 * threshold -> CSIPThreshold with 1/1/2/0 parameters and kind "system",
 * gen_nurbs_interp -> CIPGetNurbsInterpCtrlData with 0/0/4/3.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "HalconC.h"

static int failures = 0;

#define CHECK(cond)                                                           \
  do                                                                          \
  {                                                                           \
    if (!(cond))                                                              \
    {                                                                         \
      printf("FAIL line %d: %s\n", __LINE__, #cond);                          \
      failures++;                                                             \
    }                                                                         \
  } while (0)

static void free_block(Htuple* t)
{
  /* the operator written tuple owns its strings now, so release it the
     same way any other tuple is released */
  F_destroy_tuple(t);
  memset(t, 0, sizeof *t);
}

static void check_op(char const* name, char const* cname, Hlong in_obj,
                     Hlong out_obj, Hlong in_ctrl, Hlong out_ctrl)
{
  Htuple op = HTUPLE_INITIALIZER;
  Htuple c  = HTUPLE_INITIALIZER;
  Htuple io = HTUPLE_INITIALIZER;
  Htuple oo = HTUPLE_INITIALIZER;
  Htuple ic = HTUPLE_INITIALIZER;
  Htuple oc = HTUPLE_INITIALIZER;
  Htuple ty = HTUPLE_INITIALIZER;

  F_create_tuple_s(&op, name);
  CHECK(T_get_param_num(op, &c, &io, &oo, &ic, &oc, &ty) == H_MSG_OK);

  CHECK(c.num == 1);
  CHECK(c.val.type == STRING_PAR);
  CHECK(strcmp(F_get_s(&c, 0), cname) == 0);

  CHECK(io.num == 1 && F_get_i(&io, 0) == in_obj);
  CHECK(oo.num == 1 && F_get_i(&oo, 0) == out_obj);
  CHECK(ic.num == 1 && F_get_i(&ic, 0) == in_ctrl);
  CHECK(oc.num == 1 && F_get_i(&oc, 0) == out_ctrl);

  CHECK(ty.num == 1);
  CHECK(strcmp(F_get_s(&ty, 0), "system") == 0);

  free_block(&c);
  free_block(&ty);
  F_destroy_tuple(&op);
}

int main(void)
{
  check_op("threshold", "CSIPThreshold", 1, 1, 2, 0);
  check_op("gen_nurbs_interp", "CIPGetNurbsInterpCtrlData", 0, 0, 4, 3);
  check_op("get_param_num", "CProcInfo2", 0, 0, 1, 6);

  if (failures == 0)
  {
    printf("tpro_param_num: OK\n");
    return 0;
  }
  printf("tpro_param_num: %d failure(s)\n", failures);
  return 1;
}