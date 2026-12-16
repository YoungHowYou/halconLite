/* db_region.c -- DBRegion store/fetch/request/delete with reference counting.
 *
 * Verified against halcon.dll:
 *   DBStoreRegion   @0x18076e240  stores with counter = 0
 *   DBFetchRegion   @0x18076e580  returns the payload, counter untouched
 *   DBRequestRegion @0x18076eac0  lock xadd counter, +1
 *   DBDelRegion     @0x18076ea00  counter--; retires the node at <= 0 and
 *                                 stamps DB_MAGIC_CLEARED + REGION_ID
 *                                 (0x767932b1)
 */

#include <stdio.h>
#include <stdlib.h>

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
  Hrlregion*   payload = NULL;
  Hrlregion*   out = NULL;
  DBRegion*    node = NULL;
  Hkey         key = NULL;
  INT4_8       count = -1;

  CHECK(HGetHProc(5, &ph) == H_MSG_OK);
  CHECK(DBInitRoots(ph) == H_MSG_OK);
  CHECK(DBCountRegion(&count) == H_MSG_OK && count == 0);

  payload = (Hrlregion*)calloc(1, 64);

  CHECK(DBStoreRegion(ph, payload, &key) == H_MSG_OK);
  CHECK(key != NULL);
  CHECK(DBCountRegion(&count) == H_MSG_OK && count == 1);

  node = (DBRegion*)key;
  CHECK(node->magic == DB_MAGIC_REGION);
  CHECK(node->counter == 0);      /* storing does not take a reference */
  CHECK(node->creator == 5);
  CHECK(node->region == payload); /* ownership moved, not copied */

  CHECK(DBFetchRegion(ph, key, &out) == H_MSG_OK);
  CHECK(out == payload);
  CHECK(node->counter == 0);      /* fetching does not take a reference */

  /* two references keep the node alive across one delete */
  CHECK(DBRequestRegion(ph, node) == H_MSG_OK);
  CHECK(DBRequestRegion(ph, node) == H_MSG_OK);
  CHECK(node->counter == 2);

  CHECK(DBDelRegion(ph, node) == H_MSG_OK);
  CHECK(node->counter == 1);
  CHECK(DBCountRegion(&count) == H_MSG_OK && count == 1);
  CHECK(DBFetchRegion(ph, key, &out) == H_MSG_OK);

  /* the last delete retires it */
  CHECK(DBDelRegion(ph, node) == H_MSG_OK);
  CHECK(DBCountRegion(&count) == H_MSG_OK && count == 0);
  CHECK(node->magic == (Herror)(DB_MAGIC_CLEARED + REGION_ID));
  CHECK(DBFetchRegion(ph, key, &out) == 0xfdd);
  CHECK(DBRequestRegion(ph, node) == 0xfdd);

  /* bad arguments use the shipped codes */
  CHECK(DBDelRegion(ph, NULL) == 0xfd8);
  CHECK(DBRequestRegion(ph, NULL) == 0xfd8);

  free(payload);
  CHECK(HPutHProc(ph) == H_MSG_OK);
  CHECK(HDeleteHProc(ph, true, H_MSG_OK) == H_MSG_OK);

  if (failures == 0)
  {
    printf("db_region: OK\n");
    return 0;
  }
  printf("db_region: %d failure(s)\n", failures);
  return 1;
}