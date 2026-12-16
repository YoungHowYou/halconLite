/* db_tuple.c -- DBObjectTuple store/fetch/delete round trip.
 *
 * Verifies the semantics recovered from halcon.dll:
 *   DBStoreTuple  @0x180770e40  takes a node from the recycle list (or
 *                               allocates 0x38), stamps DB_MAGIC_OBJECT_TUPLE,
 *                               copies the ids and bumps CountObjectTuple
 *   DBFetchTuple  @0x1807710c0  returns the stored ids/num for a valid magic
 *   DBDelTuple    @0x180771500  frees the ids, retires the node with
 *                               DB_MAGIC_CLEARED + TUPLE_ID (0x767932b4)
 *
 * Build:
 *   cl /nologo /W4 /MT /I include tests\db_tuple.c ^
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
  Hkey         ids[3];
  Hkey         key = NULL;
  Hkey         key2 = NULL;
  Hkey*        out_ids = NULL;
  INT4_8       out_num = 0;
  INT4_8       count = -1;
  int          i;

  CHECK(HGetHProc(3, &ph) == H_MSG_OK);
  CHECK(DBInitRoots(ph) == H_MSG_OK);
  CHECK(DBCountObjectTuple(&count) == H_MSG_OK && count == 0);

  for (i = 0; i < 3; i++)
    ids[i] = (Hkey)(size_t)(0x1000 + i);

  /* store a three element tuple */
  CHECK(DBStoreTuple(ph, ids, 3, &key) == H_MSG_OK);
  CHECK(key != NULL);
  CHECK(DBCountObjectTuple(&count) == H_MSG_OK && count == 1);

  /* fetch returns the same ids and length */
  CHECK(DBFetchTuple(ph, key, &out_ids, &out_num) == H_MSG_OK);
  CHECK(out_num == 3);
  CHECK(out_ids != NULL);
  CHECK(out_ids[0] == ids[0] && out_ids[1] == ids[1] && out_ids[2] == ids[2]);
  CHECK(out_ids != ids); /* the ids were copied, not referenced */

  /* an empty tuple is legal */
  CHECK(DBStoreTuple(ph, NULL, 0, &key2) == H_MSG_OK);
  CHECK(DBCountObjectTuple(&count) == H_MSG_OK && count == 2);
  CHECK(DBFetchTuple(ph, key2, &out_ids, &out_num) == H_MSG_OK);
  CHECK(out_num == 0);

  /* deleting retires the key */
  CHECK(DBDelTuple(ph, key) == H_MSG_OK);
  CHECK(DBCountObjectTuple(&count) == H_MSG_OK && count == 1);
  CHECK(DBFetchTuple(ph, key, NULL, NULL) == 0xfd6); /* cleared magic */

  /* the retired node is recycled by the next store */
  CHECK(DBStoreTuple(ph, ids, 1, &key) == H_MSG_OK);
  CHECK(DBCountObjectTuple(&count) == H_MSG_OK && count == 2);
  CHECK(DBFetchTuple(ph, key, &out_ids, &out_num) == H_MSG_OK);
  CHECK(out_num == 1 && out_ids[0] == ids[0]);

  /* bad arguments use the shipped error codes */
  CHECK(DBFetchTuple(ph, NULL, &out_ids, &out_num) == 0xfd8);
  CHECK(DBDelTuple(ph, NULL) == 0xfd8);

  CHECK(DBDelTuple(ph, key) == H_MSG_OK);
  CHECK(DBDelTuple(ph, key2) == H_MSG_OK);
  CHECK(DBCountObjectTuple(&count) == H_MSG_OK && count == 0);

  CHECK(HPutHProc(ph) == H_MSG_OK);
  CHECK(HDeleteHProc(ph, true, H_MSG_OK) == H_MSG_OK);

  if (failures == 0)
  {
    printf("db_tuple: OK\n");
    return 0;
  }
  printf("db_tuple: %d failure(s)\n", failures);
  return 1;
}