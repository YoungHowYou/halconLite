#include <string.h>

#include "imgbase.h"

Hrlregion* HtsRegionAlloc(size_t num_max)
{
  Hrlregion* region = (Hrlregion*)malloc(HRLSize(num_max));

  if (region == NULL)
    return NULL;
  memset(region, 0, HRLSize(num_max));
  region->num_max = (HITEMCNT)num_max;
  HRLReset(region);
  region->num_max = (HITEMCNT)num_max;
  return region;
}

Herror HtsRegionAddRun(Hrlregion* region, int l, int cb, int ce)
{
  if (region == NULL || region->num >= region->num_max)
    return H_MSG_FAIL;
  region->rl[region->num].l = (HIMGCOOR)l;
  region->rl[region->num].cb = (HIMGCOOR)cb;
  region->rl[region->num].ce = (HIMGCOOR)ce;
  region->num++;
  return H_MSG_OK;
}
