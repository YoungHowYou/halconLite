/*****************************************************************************
 * regionop.c -- region operators of the image domain
 *****************************************************************************
 *
 * get_region_runs (operator 635, RVA 0x2c24c40)
 *
 *   0x180754700      前置检查
 *   0x18083d680(7)   the call must carry exactly one output object
 *   0x180754780(1)   input object 1
 *   0x180754c00      resolve it to the region
 *   0x182c24d22      movsxd r9, dword ptr [rax+4]      -> Hrlregion.num
 *   0x180756580(1)   bind output object 1 (the processed region)
 *
 * The three output control parameters Row / ColumnBegin / ColumnEnd hold the
 * run array, one element per run. An empty region answers with empty tuples.
 *
 * Control parameters are 0-based: T_get_region_runs binds the caller tuples to
 * slots 0/1/2 (0x180042e26 writes ctx+0x668 with index 0). Object parameters
 * start at 1 instead, which is why the input region is read from slot 1.
 *
 *****************************************************************************/

#include <stdlib.h>

#include "Halcon.h"
#include "hlib/DBNew.h"

#include "objparam.h"

/* Region payload of input object `par`. CStoreInpKeyPar stored the *region id*
   from DBFetchObject at ctx[+0x000 + par*8], so it has to be resolved through
   DBFetchRegion before the run array can be touched (this is what the shipped
   helper 0x180754c00 does). */
static Hrlregion* HtsInRegion(Hproc_handle proc_handle, HProcContext* ctx,
                             int par)
{
  Hkey       region_id = (Hkey)HProcInObjData(ctx, par);
  Hrlregion* region = NULL;

  if (region_id == NULL)
    return NULL;
  if (DBFetchRegion(proc_handle, region_id, &region) != H_MSG_OK)
    return NULL;
  return region;
}

/* get_region_points (opid 633, "Ioo"): every pixel of the region as two
   parallel coordinate tuples, run by run. mean_sp_real in test_jit_speedup.hdev
   walks the border and the inner points this way, so use_jit_compiler stops at
   this operator without it. */
void HtsOpGetRegionPoints(Hproc_handle proc_handle)
{
  HProcInstance* p      = (HProcInstance*)proc_handle;
  HProcContext*  ctx    = p->ctx;
  Hrlregion*     region = HtsInRegion(proc_handle, ctx, 1);
  INT4_8         total  = 0;
  INT4_8         i;
  INT4_8         k      = 0;
  INT4_8*        rows;
  INT4_8*        cols;

  if (region == NULL)
    return;
  for (i = 0; i < (INT4_8)region->num; i++)
    total += (INT4_8)region->rl[i].ce - (INT4_8)region->rl[i].cb + 1;
  if (total <= 0)
  {
    HProcSetOutCtrlLongs(proc_handle, 0, NULL, 0);
    HProcSetOutCtrlLongs(proc_handle, 1, NULL, 0);
    return;
  }
  rows = (INT4_8*)malloc((size_t)total * sizeof(INT4_8));
  cols = (INT4_8*)malloc((size_t)total * sizeof(INT4_8));
  if (rows == NULL || cols == NULL)
  {
    free(rows);
    free(cols);
    return;
  }
  for (i = 0; i < (INT4_8)region->num; i++)
  {
    int c;

    for (c = region->rl[i].cb; c <= region->rl[i].ce; c++)
    {
      rows[k] = (INT4_8)region->rl[i].l;
      cols[k] = (INT4_8)c;
      k++;
    }
  }
  HProcSetOutCtrlLongs(proc_handle, 0, rows, (int)total);
  HProcSetOutCtrlLongs(proc_handle, 1, cols, (int)total);
  free(rows);
  free(cols);
}

static Herror HtsGetRegionRuns(Hproc_handle ph)
{
  Hkey object_key = NULL;
  Hkey region_key = NULL;
  Hrlregion* region = NULL;
  HITEMCNT num;
  HITEMCNT i;
  INT4_8* rows = NULL;
  INT4_8* cbs = NULL;
  INT4_8* ces = NULL;
  INT4_8 count = 0;
  Herror err;

  HCkP(HPGetObjNum(ph, 1, &count));
  if (count == 0)
  {
    HProcSetOutCtrlLongs(ph, 0, NULL, 0);
    HProcSetOutCtrlLongs(ph, 1, NULL, 0);
    HProcSetOutCtrlLongs(ph, 2, NULL, 0);
    return H_MSG_OK;
  }
  HGetObj(ph, 1, 1, &object_key);
  HCkP(HPGetComp(ph, object_key, 0, &region_key));
  HCkP(HPGetFRL(ph, region_key, &region));
  num = region->num;
  if (num > 0)
  {
    err = HAlloc(ph, (size_t)num * sizeof(INT4_8), &rows);
    if (err == H_MSG_OK)
      err = HAlloc(ph, (size_t)num * sizeof(INT4_8), &cbs);
    if (err == H_MSG_OK)
      err = HAlloc(ph, (size_t)num * sizeof(INT4_8), &ces);
    if (err != H_MSG_OK)
    {
      HFree(ph, rows);
      HFree(ph, cbs);
      HFree(ph, ces);
      return err;
    }
    for (i = 0; i < num; i++)
    {
      rows[i] = (INT4_8)region->rl[i].l;
      cbs[i]  = (INT4_8)region->rl[i].cb;
      ces[i]  = (INT4_8)region->rl[i].ce;
    }
  }
  HProcSetOutCtrlLongs(ph, 0, rows, (int)num);
  HProcSetOutCtrlLongs(ph, 1, cbs, (int)num);
  HProcSetOutCtrlLongs(ph, 2, ces, (int)num);
  HFree(ph, rows);
  HFree(ph, cbs);
  HFree(ph, ces);
  return HProcSetOutObjHandle(ph, 1, object_key);
}

void HtsOpGetRegionRuns(Hproc_handle ph) { HProcFail(ph, HtsGetRegionRuns(ph)); }