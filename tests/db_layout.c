/* db_layout.c -- layout assertions for the HALCON database structures.
 *
 * The offsets are not guesses: the shipped halcon.dll initialises a
 * DBObjectTuple root in DBInitRoots (0x180774fee..0x18077510b) and touches
 * exactly these fields:
 *
 *   +0x08 object    <- 0
 *   +0x10 num       <- 0
 *   +0x14 creator   <- (uint16) proc_handle[0x18]
 *   +0x18 pred      <- 0
 *   +0x20 succ      <- 0
 *   +0x30 filed     <- 0
 *   magic           <- 0x499602d6 == DB_MAGIC_OBJECT_TUPLE
 *
 * DBInitRoots also allocates 0xE8 bytes for the DBHandle. If this test ever
 * fails, either include/hlib/DBNew.h or the compiler settings changed and the
 * internal database ABI no longer matches the shipped one.
 */

#include <stddef.h>
#include <stdio.h>

#include "Halcon.h"
#include "hlib/DBNew.h"

static int failures = 0;

#define CHECK_OFF(type, field, want)                                          \
  do                                                                          \
  {                                                                           \
    size_t got = offsetof(type, field);                                       \
    if (got != (want))                                                        \
    {                                                                         \
      printf("FAIL offsetof(%s, %s) = 0x%zx, expected 0x%zx\n", #type, #field, got, \
             (size_t)(want));                                                 \
      failures++;                                                             \
    }                                                                         \
  } while (0)

#define CHECK_VAL(label, got, want)                                           \
  do                                                                          \
  {                                                                           \
    volatile long long want_ = (long long)(want);                             \
    if ((long long)(got) != want_)                                            \
    {                                                                         \
      printf("FAIL %s = 0x%llx, expected 0x%llx\n", label,                    \
             (unsigned long long)(got), (unsigned long long)want_);           \
      failures++;                                                             \
    }                                                                         \
  } while (0)

/* The image and region structures are published in include/IPType.h; these
   offsets are the ones the shipped runtime relies on (DBImage copies exactly
   0x40 bytes of an Himage, and Hrlregion is allocated with the variable tail
   formula from HMacro.h:554). */
typedef char layout_check_image_size[(sizeof(Himage) == 0x40) ? 1 : -1];
typedef char layout_check_region_size[(sizeof(Hrlregion) == 0x120) ? 1 : -1];
typedef char layout_check_run_size[(sizeof(Hrun) == 6) ? 1 : -1];

int main(void)
{
  CHECK_OFF(DBObjectTuple, magic, 0x00);
  /* image / region layout (include/IPType.h) */
  CHECK_OFF(Himage, kind, 0x00);
  CHECK_OFF(Himage, pixel, 0x08);
  CHECK_OFF(Himage, width, 0x20);
  CHECK_OFF(Himage, height, 0x24);
  CHECK_OFF(Himage, free_proc, 0x28);
  CHECK_OFF(Hrlregion, num, 0x04);
  CHECK_OFF(Hrlregion, num_max, 0x08);
  CHECK_OFF(Hrlregion, rl, 0x118);

  CHECK_OFF(DBObjectTuple, object, 0x08);
  CHECK_OFF(DBObjectTuple, num, 0x10);
  CHECK_OFF(DBObjectTuple, creator, 0x14);
  CHECK_OFF(DBObjectTuple, pred, 0x18);
  CHECK_OFF(DBObjectTuple, succ, 0x20);
  CHECK_OFF(DBObjectTuple, list, 0x28);
  CHECK_OFF(DBObjectTuple, filed, 0x30);

  CHECK_VAL("DB_MAGIC_OBJECT_TUPLE", DB_MAGIC_OBJECT_TUPLE, 0x499602d6);
  CHECK_VAL("DB_MAGIC_OBJECT", DB_MAGIC_OBJECT, 0x499602d5);
  CHECK_VAL("DB_MAGIC_IMAGE", DB_MAGIC_IMAGE, 0x499602d4);
  CHECK_VAL("DB_MAGIC_REGION", DB_MAGIC_REGION, 0x499602d3);
  CHECK_VAL("XLD root magic", DB_MAGIC_OK + MIN_XLD_ID, 0x499602d7);

  /* creator / filed offsets seen in DBInitRoots @0x1807751a9..0x1807755e4 */
  CHECK_OFF(DBObject, creator, 0x22);
  CHECK_OFF(DBObject, filed, 0x40);
  CHECK_OFF(DBRegion, creator, 0x10);
  CHECK_OFF(DBRegion, filed, 0x48);
  CHECK_OFF(DBImage, creator, 0x48);
  CHECK_OFF(DBImage, counter, 0x50); /* DBStoreObject counts images here */
  CHECK_OFF(DBImage, filed, 0x78);
  CHECK_OFF(DBXLD, creator, 0x22);
  CHECK_OFF(DBXLD, filed, 0x58);

  /* DBHandle: list anchors every 0x20 bytes, counters start at 0xa0
     (DBCountObjectTuple reads CountObjectTuple from DBHandle+0xa0). */
  CHECK_OFF(DBHandle, DBObjectTupleRoot, 0x00);
  CHECK_OFF(DBHandle, DBObjectRoot, 0x20);
  CHECK_OFF(DBHandle, DBRegionRoot, 0x40);
  CHECK_OFF(DBHandle, DBImageRoot, 0x60);
  CHECK_OFF(DBHandle, DBXLDRoot, 0x80);
  CHECK_OFF(DBHandle, CountObjectTuple, 0xa0);

  /* Fields observed in HCrImageMKey and the DBHandle initialisation. */
  CHECK_OFF(DBImage, magic, 0x00);
  CHECK_OFF(DBImage, image, 0x08);
  CHECK_OFF(DBRegion, magic, 0x00);

  printf("sizeof(DBObjectTuple) = 0x%zx\n", sizeof(DBObjectTuple));
  printf("sizeof(DBRegion)      = 0x%zx\n", sizeof(DBRegion));
  printf("sizeof(DBImage)       = 0x%zx\n", sizeof(DBImage));
  printf("sizeof(DBHandle)      = 0x%zx (shipped allocates 0xe8)\n", sizeof(DBHandle));
  printf("sizeof(DBObject)      = 0x%zx\n", sizeof(DBObject));

  if (failures == 0)
  {
    printf("db_layout: OK\n");
    return 0;
  }
  printf("db_layout: %d failure(s)\n", failures);
  return 1;
}