/* db_init.c -- database handle initialisation and usage counters.
 *
 * Verifies the semantics recovered from halcon.dll:
 *   HDBIsInitial   reads the ready flag that DBInitRoots sets (@0x180775840)
 *   DBInitRoots    is idempotent and creates the five management lists
 *                  (@0x180774f80)
 *   DBCount*       report the DBHandle counters, which start at zero and do
 *                  not count the management roots (@0x180770d80)
 *
 * Build:
 *   cl /nologo /W4 /MT /I include tests\db_init.c ^
 *      /link /LIBPATH:build\vs2019-x64\out\lib\Release halcon.lib
 */

#include <stdio.h>

#include "Halcon.h"
#include "hlib/DBNew.h"
#include "hlib/HInstance.h"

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
  bool         initial = true;
  INT4_8       n;

  /* 1. fresh library: the database is not initialised yet */
  CHECK(HDBIsInitial(&initial) == H_MSG_OK);
  CHECK(initial == false);

  CHECK(DBCountObjectTuple(&n) == H_MSG_OK && n == 0);
  CHECK(DBCountObject(&n) == H_MSG_OK && n == 0);
  CHECK(DBCountRegion(&n) == H_MSG_OK && n == 0);
  CHECK(DBCountImage(&n) == H_MSG_OK && n == 0);
  CHECK(DBCountXLD(&n) == H_MSG_OK && n == 0);

  /* 2. an instance carries the creator index that the roots inherit */
  CHECK(HGetHProc(7, &ph) == H_MSG_OK);
  CHECK(ph != NULL);

  /* 3. initialisation creates the five lists */
  CHECK(DBInitRoots(ph) == H_MSG_OK);
  CHECK(HDBIsInitial(&initial) == H_MSG_OK);
  CHECK(initial == true);

  /* the management roots are not counted as objects */
  CHECK(DBCountObjectTuple(&n) == H_MSG_OK && n == 0);
  CHECK(DBCountObject(&n) == H_MSG_OK && n == 0);
  CHECK(DBCountRegion(&n) == H_MSG_OK && n == 0);
  CHECK(DBCountImage(&n) == H_MSG_OK && n == 0);
  CHECK(DBCountXLD(&n) == H_MSG_OK && n == 0);

  /* 4. repeated initialisation is a no-op that still succeeds */
  CHECK(DBInitRoots(ph) == H_MSG_OK);
  CHECK(DBInitHandle(ph, true) == H_MSG_OK);
  CHECK(DBInitHandle(ph, false) == H_MSG_OK);
  CHECK(HDBIsInitial(&initial) == H_MSG_OK && initial == true);

  /* 5. cache release does not disturb the handle */
  CHECK(DBFreeCaches() == H_MSG_OK);
  CHECK(HDBIsInitial(&initial) == H_MSG_OK && initial == true);

  CHECK(HPutHProc(ph) == H_MSG_OK);
  CHECK(HDeleteHProc(ph, true, H_MSG_OK) == H_MSG_OK);

  if (failures == 0)
  {
    printf("db_init: OK\n");
    return 0;
  }
  printf("db_init: %d failure(s)\n", failures);
  return 1;
}