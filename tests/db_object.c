/* db_object.c -- DBObject store/fetch with region and image references.
 *
 * Verified against halcon.dll:
 *   DBStoreObject @0x18076ee40
 *     magic DB_MAGIC_OBJECT, CountObject (DBHandle+0xa8) incremented,
 *     region reference ALWAYS counted (lock xadd [region+0x18], 1),
 *     copy=true duplicates the image id array and counts each image
 *     (lock xadd [image+0x50], 1), copy=false only references the array.
 *   DBFetchObject @0x18076f400 returns the three fields without touching any
 *     counter.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"
#include "hlib/DBNew.h"
#include "hlib/HInstance.h"
#include "hproc_internal.h"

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
  Hkey         region_key = NULL;
  DBRegion*    region = NULL;
  DBImage*     image0 = NULL;
  DBImage*     image1 = NULL;
  Hkey         image_ids[2];
  Hkey*        image_ids2 = NULL;
  Hkey         obj_key = NULL;
  Hkey         obj_key2 = NULL;
  Hkey         obj_key3 = NULL;
  Hkey         out_region = NULL;
  Hkey*        out_images = NULL;
  int          out_num = -1;
  INT4_8       n = -1;
  Hrlregion*   fallback_payload;
  Hkey         fallback_region = NULL;
  Hkey         fallback_a = NULL;
  Hkey         fallback_b = NULL;
  Hkey         fallback_copy = NULL;
  HProcInstance other;
  HProcContext  other_ctx;

  CHECK(HGetHProc(9, &ph) == H_MSG_OK);
  CHECK(DBInitRoots(ph) == H_MSG_OK);

  payload = (Hrlregion*)calloc(1, 32);
  CHECK(DBStoreRegion(ph, payload, &region_key) == H_MSG_OK);
  region = (DBRegion*)region_key;

  image0 = (DBImage*)calloc(1, sizeof(DBImage));
  image1 = (DBImage*)calloc(1, sizeof(DBImage));
  image0->magic = DB_MAGIC_IMAGE;
  image1->magic = DB_MAGIC_IMAGE;
  image_ids[0] = (Hkey)image0;
  image_ids[1] = (Hkey)image1;

  /* storing an object counts the region once, unconditionally */
  CHECK(DBStoreObject(ph, region_key, NULL, 0, false, &obj_key) == H_MSG_OK);
  CHECK(obj_key != NULL);
  CHECK(region->counter == 1);
  CHECK(DBCountObject(&n) == H_MSG_OK && n == 1);

  CHECK(DBFetchObject(ph, obj_key, &out_region, &out_images, &out_num) == H_MSG_OK);
  CHECK(out_region == region_key);
  CHECK(out_num == 0);
  CHECK(region->counter == 1); /* fetching does not count */

  /* copy=true duplicates the array and counts every image */
  CHECK(DBStoreObject(ph, region_key, image_ids, 2, true, &obj_key2) == H_MSG_OK);
  CHECK(region->counter == 2);
  CHECK(image0->counter == 1);
  CHECK(image1->counter == 1);
  CHECK(DBCountObject(&n) == H_MSG_OK && n == 2);

  CHECK(DBFetchObject(ph, obj_key2, &out_region, &out_images, &out_num) == H_MSG_OK);
  CHECK(out_num == 2);
  CHECK(out_images != NULL);
  CHECK(out_images[0] == (Hkey)image0 && out_images[1] == (Hkey)image1);
  CHECK(out_images != image_ids); /* duplicated, not the caller's array */
  CHECK(image0->counter == 1);

  /* copy=false keeps the caller's array; DBDelObject frees it later, so this
     object gets an array of its own that the caller never touches again */
  /* copy == false means "the caller already holds a reference": the store
     does not count the images but the delete still decrements them, so the
     caller must retain them first (otherwise the counters go negative and the
     images retire underneath the other object). */
  CHECK(DBRetainImage(ph, image0) == H_MSG_OK);
  CHECK(DBRetainImage(ph, image1) == H_MSG_OK);
  image_ids2 = (Hkey*)malloc(2 * sizeof(Hkey));
  image_ids2[0] = (Hkey)image0;
  image_ids2[1] = (Hkey)image1;
  CHECK(DBStoreObject(ph, region_key, image_ids2, 2, false, &obj_key3) == H_MSG_OK);
  {
    CHECK(DBFetchObject(ph, obj_key3, NULL, &out_images, NULL) == H_MSG_OK);
    CHECK(out_images == image_ids2);
    CHECK(image0->counter == 2); /* retained by the caller, not by the store */
    CHECK(region->counter == 3);
  }

  /* deleting the object releases the region and every image it counted.
     The third object only referenced the caller's array, so it is removed
     first to keep that array alive for the free() inside DBDelObject. */
  CHECK(DBDelObject(ph, obj_key3) == H_MSG_OK);
  CHECK(DBCountObject(&n) == H_MSG_OK && n == 2);

  CHECK(DBDelObject(ph, obj_key2) == H_MSG_OK);
  CHECK(DBCountObject(&n) == H_MSG_OK && n == 1);
  CHECK(region->counter == 1); /* one reference from obj_key remains */
  CHECK(image0->magic == (Herror)(DB_MAGIC_CLEARED + IMAGE_ID));
  CHECK(image1->magic == (Herror)(DB_MAGIC_CLEARED + IMAGE_ID));

  CHECK(DBDelObject(ph, obj_key) == H_MSG_OK);
  CHECK(DBCountObject(&n) == H_MSG_OK && n == 0);
  CHECK(region->magic == (Herror)(DB_MAGIC_CLEARED + REGION_ID));
  CHECK(DBFetchObject(ph, obj_key, NULL, NULL, NULL) == 0xfd4);

  fallback_payload = (Hrlregion*)calloc(1, 32);
  CHECK(DBStoreRegion(ph, fallback_payload, &fallback_region) == H_MSG_OK);
  CHECK(DBStoreObject(NULL, fallback_region, NULL, 0, true, &fallback_a) == H_MSG_OK);
  CHECK(DBStoreObject(NULL, fallback_region, NULL, 0, true, &fallback_b) == H_MSG_OK);
  CHECK(DBDelObject(NULL, fallback_a) == H_MSG_OK);
  memset(&other, 0, sizeof(other));
  memset(&other_ctx, 0, sizeof(other_ctx));
  other.ctx = &other_ctx;
  CHECK(DBInitHandle(&other, false) == H_MSG_OK);
  CHECK(DBCopyObjectId(&other, fallback_b, &fallback_copy) == H_MSG_OK);
  CHECK(fallback_copy == fallback_a);
  CHECK(DBDelObjectId(&other, fallback_copy) == H_MSG_OK);
  CHECK(DBDelObject(NULL, fallback_b) == H_MSG_OK);
  CHECK(((DBRegion*)fallback_region)->magic ==
        (Herror)(DB_MAGIC_CLEARED + REGION_ID));
  CHECK(DBCloseHandle(&other) == H_MSG_OK);
  free(fallback_payload);

  /* bad ids */
  CHECK(DBFetchObject(ph, NULL, NULL, NULL, NULL) == 0xfd8);
  CHECK(DBFetchObject(ph, region_key, NULL, NULL, NULL) == 0xfd4);

  free(payload); /* the image nodes are owned by the database now */
  CHECK(HPutHProc(ph) == H_MSG_OK);
  CHECK(HDeleteHProc(ph, true, H_MSG_OK) == H_MSG_OK);

  if (failures == 0)
  {
    printf("db_object: OK\n");
    return 0;
  }
  printf("db_object: %d failure(s)\n", failures);
  return 1;
}