/* db_xld.c -- DBXLD store/fetch/delete.
 *
 * Verified against halcon.dll:
 *   DBStoreXLD @0x18076fe80  magic = DB_MAGIC_OK + type, counter starts at 1,
 *                            payload and DBFreeProc stored, uses array copied
 *                            with each referenced XLD counted, CountXLD++
 *   DBDelXLD   @0x18076ac40  counter--, retires at <= 0 calling the clear
 *                            callback and dropping the uses references
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static int  freed = 0;
static void* freed_ptr = NULL;

static Herror free_payload(Hproc_handle proc_handle, void* mem)
{
  (void)proc_handle;
  freed++;
  freed_ptr = mem;
  free(mem);
  return H_MSG_OK;
}

static Herror no_free(Hproc_handle proc_handle, void* mem)
{
  (void)proc_handle;
  (void)mem;
  return H_MSG_OK;
}

int main(void)
{
  Hproc_handle ph = NULL;
  Hkey         key = NULL;
  Hkey         dependant = NULL;
  Hkey*        uses_out = NULL;
  void*        data_out = NULL;
  int          type_out = -1;
  int32_t      num_out = -1;
  INT4_8       n = -1;
  int32_t*     contour = NULL;
  int32_t*     dep = NULL;

  CHECK(HGetHProc(2, &ph) == H_MSG_OK);
  CHECK(DBInitRoots(ph) == H_MSG_OK);
  CHECK(DBCountXLD(&n) == H_MSG_OK && n == 0);

  contour = (int32_t*)malloc(4 * sizeof(int32_t));
  contour[0] = 17; /* number of points, used as the datasize hint */

  CHECK(DBStoreXLD(ph, contour, XLD_CONTOUR_ID, NULL, 0, free_payload, &key) == H_MSG_OK);
  CHECK(key != NULL);
  CHECK(DBCountXLD(&n) == H_MSG_OK && n == 1);
  CHECK(((DBXLD*)key)->magic == (uint32_t)(DB_MAGIC_OK + XLD_CONTOUR_ID));
  CHECK(((DBXLD*)key)->counter == 1); /* XLDs are born referenced */
  CHECK(((DBXLD*)key)->datasize == 17);

  CHECK(DBFetchXLD(ph, key, &type_out, &data_out, &uses_out, &num_out) == H_MSG_OK);
  CHECK(type_out == XLD_CONTOUR_ID);
  CHECK(data_out == contour);
  CHECK(num_out == 0);
  CHECK(uses_out == NULL);

  /* a dependant payload references the first one */
  dep = (int32_t*)malloc(4 * sizeof(int32_t));
  dep[0] = 3;
  dependant = NULL;
  CHECK(DBStoreXLD(ph, dep, XLD_POLYGON_ID, &key, 1, no_free, &dependant) == H_MSG_OK);
  CHECK(DBCountXLD(&n) == H_MSG_OK && n == 2);
  CHECK(((DBXLD*)key)->counter == 2); /* counted through `uses` */

  CHECK(DBFetchXLD(ph, dependant, &type_out, &data_out, &uses_out, &num_out) == H_MSG_OK);
  CHECK(type_out == XLD_POLYGON_ID);
  CHECK(num_out == 1);
  CHECK(uses_out == NULL || uses_out[0] == key);

  /* deleting the dependant releases the reference it held */
  CHECK(DBDelXLD(ph, dependant) == H_MSG_OK);
  CHECK(((DBXLD*)key)->counter == 1);
  CHECK(DBCountXLD(&n) == H_MSG_OK && n == 1);
  CHECK(freed == 0);

  /* the last reference retires the payload through its clear callback */
  CHECK(DBDelXLD(ph, key) == H_MSG_OK);
  CHECK(freed == 1);
  CHECK(freed_ptr == contour);
  CHECK(DBCountXLD(&n) == H_MSG_OK && n == 0);
  CHECK(DBFetchXLD(ph, key, &type_out, &data_out, NULL, NULL) == 0xcbb);

  /* bad arguments */
  CHECK(DBFetchXLD(ph, NULL, NULL, NULL, NULL, NULL) == 0xcb8);
  CHECK(DBDelXLD(ph, NULL) == 0xcb8);
  CHECK(DBStoreXLD(ph, contour, 99, NULL, 0, no_free, &key) == 0xcb2);
  CHECK(DBStoreXLD(ph, NULL, XLD_CONTOUR_ID, NULL, 0, no_free, &key) != H_MSG_OK);

  free(dep);
  CHECK(HPutHProc(ph) == H_MSG_OK);
  CHECK(HDeleteHProc(ph, true, H_MSG_OK) == H_MSG_OK);

  if (failures == 0)
  {
    printf("db_xld: OK\n");
    return 0;
  }
  printf("db_xld: %d failure(s)\n", failures);
  return 1;
}