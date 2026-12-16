/* storeobj.c test -- input object binding into the call context
 *
 * CStoreInpKeyPar resolves a database object with DBFetchObject and records
 * its region id plus element count at ctx+0x000 / ctx+0x0a0; the handle value 1
 * is the "empty object" the C interface passes through untouched.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"
#include "hlib/HInstance.h"
#include "hlib/DBNew.h"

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
  Hrlregion*   payload;
  Hkey         region_key = NULL;
  Hkey         obj_key = NULL;
  HProcInstance* proc;
  HProcContext*  ctx;
  void**         data;
  INT4_8*        counts;

  CHECK(HGetHProc(5, &ph) == H_MSG_OK);
  CHECK(DBInitRoots(ph) == H_MSG_OK);

  payload = (Hrlregion*)calloc(1, 64);
  CHECK(DBStoreRegion(ph, payload, &region_key) == H_MSG_OK);
  CHECK(DBStoreObject(ph, region_key, NULL, 0, true, &obj_key) == H_MSG_OK);

  proc   = (HProcInstance*)ph;
  ctx    = proc->ctx;
  data   = (void**)(void*)((unsigned char*)ctx + HPROC_CTX_IN_OBJ_DATA);
  counts = (INT4_8*)(void*)((unsigned char*)ctx + HPROC_CTX_IN_OBJ_COUNT);

  /* --- database object: region id and element count are recorded -------- */
  /* object parameters are 1-based, matching HcStoreIO(proc, 1, Image) */
  CHECK(CStoreInpKeyPar(ph, 1, obj_key) == H_MSG_OK);
  CHECK(data[1] == (void*)region_key);
  CHECK(counts[1] == 0);   /* no images in this object */

  /* --- the empty object handle is passed through ------------------------ */
  data[1] = (void*)(intptr_t)0xdeadbeef;
  counts[1] = -7;
  CHECK(CStoreInpKeyPar(ph, 1, (Hkey)(intptr_t)1) == H_MSG_OK);
  CHECK(data[1] == (void*)(intptr_t)0xdeadbeef);
  CHECK(counts[1] == -7);

  /* --- out of range parameter indexes are rejected ---------------------- */
  CHECK(CStoreInpKeyPar(ph, -1, obj_key) == H_MSG_FAIL);
  CHECK(CStoreInpKeyPar(ph, HPROC_MAX_OBJ_PAR, obj_key) == H_MSG_FAIL);
  CHECK(CStoreInpKeyPar(NULL, 1, obj_key) == H_MSG_FAIL);

  if (failures == 0)
  {
    printf("storeobj: OK\n");
    return 0;
  }
  printf("storeobj: %d failure(s)\n", failures);
  return 1;
}
