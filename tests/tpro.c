/* tpro.c test -- T_get_operator_name through the full dispatch chain
 *
 * halconc (T_ layer) -> HcPreCall -> halcon CCallHProc -> operator 1110 ->
 * output tuple bound to the caller. The operator copies the names and marks
 * the result as owned, exactly like every other string producing operator, so
 * the tuple is released with the normal destructor.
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

int main(void)
{
  Htuple pattern = HTUPLE_INITIALIZER;
  Htuple names   = HTUPLE_INITIALIZER;
  Herror err;

  F_create_tuple_s(&pattern, "threshold");
  CHECK(pattern.num == 1);

  err = T_get_operator_name(pattern, &names);
  CHECK(err == H_MSG_OK);
  CHECK(names.num >= 1);
  CHECK(names.val.type == STRING_PAR);

  {
    Hlong i;
    int   found = 0;
    for (i = 0; i < names.num; i++)
    {
      char const* s = F_get_s(&names, i);
      CHECK(s != NULL);
      if (s != NULL && strstr(s, "threshold") != NULL)
        found = 1;
    }
    CHECK(found == 1);
  }

  /* empty pattern lists every registered operator */
  F_destroy_tuple(&pattern);
  /* the operator hands its names over as an owning tuple, so the normal
     destructor releases them */
  F_destroy_tuple(&names);
  memset(&names, 0, sizeof names);

  pattern.num = 0;
  F_create_tuple_s(&pattern, "");
  err = T_get_operator_name(pattern, &names);
  CHECK(err == H_MSG_OK);
  CHECK(names.num == 2312);
  F_destroy_tuple(&names);
  F_destroy_tuple(&pattern);

  /* an unknown pattern still succeeds, just with no names */
  memset(&names, 0, sizeof names);
  pattern.num = 0;
  F_create_tuple_s(&pattern, "no_such_operator_halconlite");
  CHECK(T_get_operator_name(pattern, &names) == H_MSG_OK);
  CHECK(names.num == 0);
  F_destroy_tuple(&names);
  F_destroy_tuple(&pattern);

  if (failures == 0)
  {
    printf("tpro: OK\n");
    return 0;
  }
  printf("tpro: %d failure(s)\n", failures);
  return 1;
}
