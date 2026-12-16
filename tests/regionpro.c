/* regionpro.c test -- T_get_region_runs end to end through the C interface
 *
 * The image object is built with the hlib primitives, then the whole chain is
 * driven through the published C API:
 *
 *   HcPreCall(453) + HcStoreIO + HcStoreICL x2 + CCallHProc + HcPostCall
 *   -> region object
 *   T_get_region_runs(region, &Row, &ColumnBegin, &ColumnEnd)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "HalconC.h"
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
  Htuple   row = HTUPLE_INITIALIZER;
  Htuple   cb  = HTUPLE_INITIALIZER;
  Htuple   ce  = HTUPLE_INITIALIZER;
  Hobject  region = 0;
  Herror   err;
  Hlong    i;

  /* The C interface has no image constructor yet, so drive gen_image_const
     style object creation through the hlib database once the operator is
     reachable. Instead build the object via the exported DB helpers. */
  {
    Hproc_handle ph = NULL;
    Himage*      image;
    Hrlregion*   domain;
    Hkey         image_key = NULL;
    Hkey         region_key = NULL;
    Hkey         image_ids[1];
    Hkey         obj_key = NULL;
    static unsigned char band[12] = {
        10, 50, 50, 10,
        50, 50, 50, 50,
        0, 50, 50, 200};
    int r;

    err = HGetHProc(453, &ph);
    CHECK(err == H_MSG_OK);
    CHECK(DBInitRoots(ph) == H_MSG_OK);

    image = (Himage*)calloc(1, sizeof(Himage));
    CHECK(image != NULL);
    image->pixel.b = (uint8_t*)malloc(sizeof band);
    CHECK(image->pixel.b != NULL);
    memcpy(image->pixel.b, band, sizeof band);
    image->kind   = BYTE_IMAGE;
    image->width  = 4;
    image->height = 3;
    image->free   = true;
    CHECK(DBStoreImage(ph, image, &image_key) == H_MSG_OK);

    domain = (Hrlregion*)malloc(HRLSize(3));
    CHECK(domain != NULL);
    memset(domain, 0, HRLSize(3));
    HRLReset(domain);
    domain->num_max = 3;
    for (r = 0; r < 3; r++)
    {
      domain->rl[domain->num].l  = (HIMGCOOR)r;
      domain->rl[domain->num].cb = 0;
      domain->rl[domain->num].ce = 3;
      domain->num++;
    }
    CHECK(DBStoreRegion(ph, domain, &region_key) == H_MSG_OK);

    image_ids[0] = image_key;
    CHECK(DBStoreObject(ph, region_key, image_ids, 1, true, &obj_key) == H_MSG_OK);
    region = (Hobject)obj_key;
    CHECK(HPutHProc(ph) == H_MSG_OK);
  }

  /* threshold through the public C interface */
  {
    Hproc_handle ph = NULL;
    Hobject      out = 0;

    CHECK(HcPreCall(453, &ph) == H_MSG_OK);
    CHECK(HcStoreIO(ph, 1, region) == H_MSG_OK);
    CHECK(HcStoreICL(ph, 0, 40) == H_MSG_OK);
    CHECK(HcStoreICL(ph, 1, 60) == H_MSG_OK);
    err = CCallHProc(ph);
    CHECK(err == H_MSG_OK);
    CHECK(HcStoreOO(ph, 1, &out, err) == H_MSG_OK);
    CHECK(out != 0);
    region = out;
    CHECK(HcPostCall(ph, H_MSG_OK) == H_MSG_OK);
  }

  /* and read the runs back */
  err = T_get_region_runs(region, &row, &cb, &ce);
  CHECK(err == H_MSG_OK);
  CHECK(row.num == 3);
  CHECK(cb.num == 3);
  CHECK(ce.num == 3);
  for (i = 0; i < 3 && i < row.num; i++)
  {
    static Hlong const exp_row[3] = {0, 1, 2};
    static Hlong const exp_cb[3]  = {1, 0, 1};
    static Hlong const exp_ce[3]  = {2, 3, 2};
    CHECK(F_get_i(&row, i) == exp_row[i]);
    CHECK(F_get_i(&cb, i) == exp_cb[i]);
    CHECK(F_get_i(&ce, i) == exp_ce[i]);
  }

  if (failures == 0)
  {
    printf("regionpro: OK\n");
    return 0;
  }
  printf("regionpro: %d failure(s)\n", failures);
  return 1;
}