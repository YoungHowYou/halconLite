/* db_image.c -- DBImage store/fetch/retain/delete.
 *
 * Verified against halcon.dll:
 *   DBStoreImage  @0x18076d8c0  copies the Himage (0x40 bytes), counter = 0,
 *                               CountImage (DBHandle+0xb8) and NumImgObjs
 *                               (DBHandle+0xc8) incremented
 *   DBFetchImage  @0x18076db60  returns &node->image, no counting
 *   DBRetainImage @0x18076eb40  lock xadd counter, +1
 *   DBDelImage    @0x18076df80  counter--; retires at <= 0 with magic
 *                               DB_MAGIC_CLEARED + IMAGE_ID (0x767932b2)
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

int main(void)
{
  Hproc_handle ph = NULL;
  Himage       img;
  Himage*      out = NULL;
  DBImage*     node = NULL;
  Hkey         key = NULL;
  INT4_8       n = -1;
  size_t       himage_size = sizeof(Himage);

  CHECK(himage_size == 0x40);
  CHECK(HGetHProc(4, &ph) == H_MSG_OK);
  CHECK(DBInitRoots(ph) == H_MSG_OK);
  CHECK(DBCountImage(&n) == H_MSG_OK && n == 0);

  memset(&img, 0, sizeof img);
  img.width = 640;

  CHECK(DBStoreImage(ph, &img, &key) == H_MSG_OK);
  CHECK(key != NULL);
  CHECK(DBCountImage(&n) == H_MSG_OK && n == 1);

  node = (DBImage*)key;
  CHECK(node->magic == DB_MAGIC_IMAGE);
  CHECK(node->counter == 0);
  CHECK(node->creator == 4);
  CHECK(node->image.width == 640);
  CHECK(node->list != NULL);

  /* the Himage is copied: changing the source must not affect the stored one */
  img.width = 1;
  CHECK(node->image.width == 640);

  /* fetch returns the stored Himage without counting */
  CHECK(DBFetchImage(ph, key, &out) == H_MSG_OK);
  CHECK(out == &node->image);
  CHECK(node->counter == 0);

  /* storing leaves the counter at 0, so two retains are needed before a
     delete keeps the node alive */
  CHECK(DBRetainImage(ph, node) == H_MSG_OK);
  CHECK(DBRetainImage(ph, node) == H_MSG_OK);
  CHECK(node->counter == 2);
  CHECK(DBDelImage(ph, node) == H_MSG_OK);
  CHECK(node->counter == 1);
  CHECK(DBCountImage(&n) == H_MSG_OK && n == 1);
  CHECK(DBFetchImage(ph, key, &out) == H_MSG_OK);

  /* dropping the last reference retires it */
  CHECK(DBDelImage(ph, node) == H_MSG_OK);
  CHECK(DBCountImage(&n) == H_MSG_OK && n == 0);
  CHECK(node->magic == (Herror)(DB_MAGIC_CLEARED + IMAGE_ID));
  CHECK(DBFetchImage(ph, key, &out) == 0xfdb);
  CHECK(DBRetainImage(ph, node) == 0xfdb);

  /* bad arguments */
  CHECK(DBDelImage(ph, NULL) == 0xfd8);
  CHECK(DBRetainImage(ph, NULL) == 0xfd8);
  CHECK(DBStoreImage(ph, NULL, &key) != H_MSG_OK);

  CHECK(HPutHProc(ph) == H_MSG_OK);
  CHECK(HDeleteHProc(ph, true, H_MSG_OK) == H_MSG_OK);

  if (failures == 0)
  {
    printf("db_image: OK\n");
    return 0;
  }
  printf("db_image: %d failure(s)\n", failures);
  return 1;
}