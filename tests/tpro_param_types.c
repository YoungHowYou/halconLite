/* tpro_param_types.c test -- T_get_param_types against the dumped metadata
 *
 * threshold has two real control parameters, so the shipped runtime answers
 * ["real tuple", "real tuple"] with no outputs; gen_contour_nurbs_xld mixes
 * both cases ("FFSSiff") and also has output types.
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

static int check_types(char const* name, char const* const* in, int nin,
                       char const* const* out, int nout)
{
  Htuple op = HTUPLE_INITIALIZER;
  Htuple ic = HTUPLE_INITIALIZER;
  Htuple oc = HTUPLE_INITIALIZER;
  Herror err;
  int    i;

  F_create_tuple_s(&op, name);
  err = T_get_param_types(op, &ic, &oc);
  CHECK(err == H_MSG_OK);
  CHECK(ic.num == nin);
  CHECK(oc.num == nout);
  for (i = 0; i < nin && i < ic.num; i++)
  {
    CHECK(ic.val.type == STRING_PAR);
    CHECK(strcmp(F_get_s(&ic, i), in[i]) == 0);
  }
  for (i = 0; i < nout && i < oc.num; i++)
  {
    CHECK(strcmp(F_get_s(&oc, i), out[i]) == 0);
  }
  free_block(&ic);
  free_block(&oc);
  F_destroy_tuple(&op);
  return 0;
}

int main(void)
{
  static char const* t_in[]  = {"real tuple", "real tuple"};
  static char const* t_out[] = {NULL};
  static char const* g_in[]  = {"real tuple", "real tuple", "string tuple",
                                "string tuple", "integer", "real", "real"};
  static char const* q_in[]  = {"real tuple", "real tuple", "real tuple",
                               "integer"};
  static char const* q_out[] = {"real tuple", "real tuple", "real tuple"};
  static char const* p_in[]  = {"real", "real", "real", "real", "real", "real",
                               "integer", "integer", "integer", "integer"};
  int rc = 0;

  rc |= check_types("threshold", t_in, 2, t_out, 0);
  rc |= check_types("gen_contour_nurbs_xld", g_in, 7, t_out, 0);
  rc |= check_types("polar_trans_contour_xld_inv", p_in, 10, t_out, 0);
  rc |= check_types("gen_nurbs_interp", q_in, 4, q_out, 3);

  if (failures == 0)
  {
    printf("tpro_param_types: OK\n");
    return 0;
  }
  printf("tpro_param_types: %d failure(s)\n", failures);
  return 1;
}