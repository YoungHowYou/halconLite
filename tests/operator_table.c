/* operator_table.c -- registry surface.
 *
 * Verified against halcon.dll:
 *   HGVGet_NumOp    @0x180834080  returns the operator count
 *   HGVGet_NumSysOp @0x180834040  returns the system operator count
 *   HOpIdIsValid    @0x1808346c0  opid in [0, count) and the slot populated
 *
 * The table itself is generated from baseline/operators.txt, which was dumped
 * from the shipped runtime via T_get_operator_name("") (2312 names, the same
 * relative order as the T_* declarations in include/HProto.h).
 */

#include <stdio.h>
#include <string.h>

#include "Halcon.h"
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
  int count = HGVGet_NumOp();
  int i;
  int invalid = 0;

  /* 2312 operators, matching T_get_operator_name("") of the shipped runtime */
  CHECK(count == 2312);
  /* After halconc.reset_obj_db the shipped runtime reports the same 2312 here;
     HDevelop compares that number with the help index line count. */
  CHECK(HGVGet_NumSysOp() == count);

  /* every id in range is valid, everything else is not */
  for (i = 0; i < count; i++)
    if (!HOpIdIsValid(i))
      invalid++;
  CHECK(invalid == 0);
  CHECK(!HOpIdIsValid(-1));
  CHECK(!HOpIdIsValid(count));
  CHECK(!HOpIdIsValid(count + 100));

  /* spot checks against the dumped table order */
  CHECK(HOpIdIsValid(0));
  CHECK(HOpIdIsValid(count - 1));
  CHECK(strcmp(HOIGet_LogicalName(0), "union_cotangential_contours_xld") == 0);
  CHECK(strcmp(HOIGet_LogicalName(count - 1), "write_deep_matching_3d") == 0);
  /* out-of-range ids yield the empty string literal, never NULL (@0x180834700) */
  CHECK(HOIGet_LogicalName(-1) != NULL && HOIGet_LogicalName(-1)[0] == '\0');
  CHECK(HOIGet_LogicalName(count) != NULL && HOIGet_LogicalName(count)[0] == '\0');

  /* HFindProcNumber returns 2 with the id on a hit and 8000 otherwise
     (@0x182e56a40); the first argument is not read by the original. */
  {
    int id = -1;
    CHECK(HFindProcNumber(NULL, "threshold", &id) == 2);
    CHECK(id >= 0);
    CHECK(strcmp(HOIGet_LogicalName(id), "threshold") == 0);
    id = -1;
    CHECK(HFindProcNumber(NULL, "no_such_operator_hallite", &id) == 8000);
    CHECK(id == -1);
    CHECK(HFindProcNumber(NULL, "", &id) == 8000);
  }

  if (failures == 0)
  {
    printf("operator_table: OK (%d operators)\n", count);
    return 0;
  }
  printf("operator_table: %d failure(s)\n", failures);
  return 1;
}