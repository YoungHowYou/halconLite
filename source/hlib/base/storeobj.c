/*****************************************************************************
 * storeobj.c -- object parameters of an operator call (halcon.dll)
 *****************************************************************************
 *
 * CStoreInpKeyPar @0x18074fec0 (the target of halconc's HcStoreIO)
 *
 *   0x18074fedd  call 0x18076d380(proc, obj, &is_db_object)   object check
 *   is_db_object:
 *     0x18074ffdc  DBFetchObject(proc, obj, &region, &num)
 *     0x18074fffd  ctx[par*8 + 0x000] = region
 *     0x18075002f  ctx[par*8 + 0x0a0] = num
 *   otherwise:
 *     0x180750040  ctx[par*8 + 0x050] = object
 *     0x180750051  ctx[par*8 + 0x000] = &ctx[par*8 + 0x050]
 *     0x180750058  ctx[par*8 + 0x0a0] = 1
 *
 * Both areas hold ten slots, matching the HALCON limit of ten object
 * parameters. The shipped code also bumps a reference on the fetched object
 * (0x18076a9c0) for operators that request it; that is part of the object
 * lifetime work still to come.
 *
 *****************************************************************************/

#include <stdint.h>

#include "Halcon.h"
#include "hlib/HInstance.h"
#include "hlib/DBNew.h"

#include "hproc_internal.h"

static void HtsTraceStore(char const* what, int a, int b)
{
  static int enabled = -1;
  static char const* lp;

  if (enabled < 0)
  {
    lp = getenv("HTS_ENTRY_LOG");
    enabled = lp != NULL && lp[0] != 0;
  }
  if (enabled)
  {
    FILE* f = fopen(lp, "a");

    if (f != NULL)
    {
      fprintf(f, "%s a=%d b=%d\n", what, a, b);
      fclose(f);
    }
  }
}

HLibExport Herror CStoreInpKeyPar(Hproc_handle proc_handle, int par, Hkey obj)
{
  HtsTraceStore("CStoreInpKeyPar", par, (int)(INT4_8)obj);
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx;
  void**         data;
  INT4_8*        counts;
  Hkey*          slots;
  Hkey           region = 0;
  Hkey*          images = NULL;
  int            num = 0;

  if (p == NULL)
    return H_MSG_FAIL;
  /* halconc's HcStoreIO returns early for the "empty object" handle */
  if ((intptr_t)obj == 1)
    return H_MSG_OK;
  if (par < 0 || par >= HPROC_MAX_OBJ_PAR)
    return H_MSG_FAIL;

  ctx    = p->ctx;
  data   = (void**)(void*)((unsigned char*)ctx + HPROC_CTX_IN_OBJ_DATA);
  counts = (INT4_8*)(void*)((unsigned char*)ctx + HPROC_CTX_IN_OBJ_COUNT);
  slots  = (Hkey*)(void*)((unsigned char*)ctx + HPROC_CTX_IN_OBJ_SLOT);

  /* A one element object tuple -- what connection / select_shape store when
     exactly one component survives -- is the same thing as a single object, so
     it is resolved here once and every consumer (the resolved data below,
     HProcInObjRegion, HProcInObjImage) sees the plain object. This matches the
     shipped runtime, whose operators receive a single object in that case
     (get_region_runs answers a scalar, not a one element tuple). */
  {
    INT4_8 count = 0;
    Hkey   first = NULL;

    if (DBFetchObject(proc_handle, obj, &region, &images, &num) != H_MSG_OK &&
        DBObjectCount(proc_handle, obj, &count) == H_MSG_OK && count == 1 &&
        DBObjectElement(proc_handle, obj, 0, &first) == H_MSG_OK && first != NULL)
    {
      obj = first;
    }
    {
      static int enabled = -1;
      static char const* lp;

      if (enabled < 0)
      {
        lp = getenv("HTS_RD_LOG");
        enabled = lp != NULL && lp[0] != 0;
      }
      if (enabled)
      {
        FILE* f = fopen(lp, "a");

        if (f != NULL)
        {
          fprintf(f, "store par=%d input=%p count=%lld first=%p resolved=%p magic=0x%08X\n",
                  par, (void*)obj, (long long)count, (void*)first, (void*)obj,
                  obj != NULL ? *(unsigned const*)obj : 0);
          fclose(f);
        }
      }
    }
  }

  /* Keep the handle in the slot area for *every* input object. The shipped
     code only fills it for non-database handles, but remembering it in both
     cases lets an operator body fetch the images of its input object again
     (see HProcInObjImage); the database branch still writes exactly the
     values the shipped code writes into ctx[+0x000] and ctx[+0x0a0]. */
  slots[par] = obj;

  if (DBFetchObject(proc_handle, obj, &region, &images, &num) == H_MSG_OK)
  {
    data[par]   = (void*)(intptr_t)region;
    counts[par] = (INT4_8)num;
    return H_MSG_OK;
  }

  data[par]   = (void*)&slots[par];
  counts[par] = 1;
  return H_MSG_OK;
}
