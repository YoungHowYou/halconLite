/* dispatch_smoke.c -- HcPreCall / HcPostCall (halconc.dll)
 *
 * Recovered behaviour (see source/interfaces/C/dispatch.c):
 *   HcPreCall  @0x180001100  HCreateHProc, mark the call as running
 *   HcPostCall @0x1800011c0  HDeleteHProc, then collapse OK results
 *
 * A NULL instance must hand the incoming error straight back, and a non-OK
 * error has to survive the post call because 5 + 2 > 4.
 */

#include <stdio.h>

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
  Hproc_handle ph = NULL;
  Herror       err;

  /* 1110 is the operator behind T_get_operator_name; any valid id works here */
  err = HcPreCall(1110, &ph);
  CHECK(err == H_MSG_OK);
  CHECK(ph != NULL);

  err = HcPostCall(ph, H_MSG_OK);
  CHECK(err == H_MSG_OK);

  /* a non-OK operator result must be visible to the caller */
  ph = NULL;
  CHECK(HcPreCall(1110, &ph) == H_MSG_OK);
  CHECK(ph != NULL);
  CHECK(HcPostCall(ph, H_MSG_FAIL) == H_MSG_FAIL);

  /* NULL instance: the incoming error is returned unchanged */
  CHECK(HcPostCall(NULL, H_MSG_FAIL) == H_MSG_FAIL);
  CHECK(HcPostCall(NULL, H_MSG_OK) == H_MSG_OK);

  if (failures == 0)
  {
    printf("dispatch_smoke: OK\n");
    return 0;
  }
  printf("dispatch_smoke: %d failure(s)\n", failures);
  return 1;
}