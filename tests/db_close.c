/* db_close.c -- shutdown path.
 *
 * DBCloseRoots  @0x180768bc0 walks the management lists and disposes of the
 *               remaining objects; DBCloseHandle releases the handle itself.
 * Payloads owned by other domains are not touched here.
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
  Himage       img;
  Hkey         tkey = NULL;
  Hkey         rkey = NULL;
  Hkey         ikey = NULL;
  Hkey         okey = NULL;
  Hkey         xkey = NULL;
  Hkey         ids[1];
  Hkey         image_ids[1];
  int32_t*     xld_data = NULL;
  INT4_8       n = -1;
  bool         initial = false;

  CHECK(HGetHProc(1, &ph) == H_MSG_OK);
  CHECK(DBInitRoots(ph) == H_MSG_OK);

  ids[0] = NULL;
  CHECK(DBStoreTuple(ph, ids, 1, &tkey) == H_MSG_OK);

  payload = (Hrlregion*)calloc(1, 32);
  CHECK(DBStoreRegion(ph, payload, &rkey) == H_MSG_OK);

  memset(&img, 0, sizeof img);
  CHECK(DBStoreImage(ph, &img, &ikey) == H_MSG_OK);

  image_ids[0] = ikey;
  CHECK(DBStoreObject(ph, rkey, image_ids, 1, true, &okey) == H_MSG_OK);

  xld_data = (int32_t*)malloc(4 * sizeof(int32_t));
  xld_data[0] = 5;
  CHECK(DBStoreXLD(ph, xld_data, XLD_CONTOUR_ID, NULL, 0, NULL, &xkey) == H_MSG_OK);

  CHECK(DBCountObjectTuple(&n) == H_MSG_OK && n == 1);
  CHECK(DBCountRegion(&n) == H_MSG_OK && n == 1);
  CHECK(DBCountImage(&n) == H_MSG_OK && n == 1);
  CHECK(DBCountObject(&n) == H_MSG_OK && n == 1);
  CHECK(DBCountXLD(&n) == H_MSG_OK && n == 1);

  /* closing the roots drops every object but keeps the handle alive */
  CHECK(DBCloseRoots(ph) == H_MSG_OK);
  CHECK(HDBIsInitial(&initial) == H_MSG_OK && initial == true);

  CHECK(DBCountObjectTuple(&n) == H_MSG_OK && n == 0);
  CHECK(DBCountRegion(&n) == H_MSG_OK && n == 0);
  CHECK(DBCountImage(&n) == H_MSG_OK && n == 0);
  CHECK(DBCountObject(&n) == H_MSG_OK && n == 0);
  CHECK(DBCountXLD(&n) == H_MSG_OK && n == 0);

  /* closing the handle resets the initialisation state */
  CHECK(DBCloseHandle(ph) == H_MSG_OK);
  CHECK(HDBIsInitial(&initial) == H_MSG_OK && initial == false);

  /* and the database can be brought back up */
  CHECK(DBInitRoots(ph) == H_MSG_OK);
  CHECK(HDBIsInitial(&initial) == H_MSG_OK && initial == true);
  CHECK(DBCountRegion(&n) == H_MSG_OK && n == 0);

  free(payload);
  free(xld_data);
  CHECK(HPutHProc(ph) == H_MSG_OK);
  CHECK(HDeleteHProc(ph, true, H_MSG_OK) == H_MSG_OK);

  if (failures == 0)
  {
    printf("db_close: OK\n");
    return 0;
  }
  printf("db_close: %d failure(s)\n", failures);
  return 1;
}