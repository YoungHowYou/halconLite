/*****************************************************************************
 * geommeasure.c -- geometric measurements (P4.4 measuring)
 *****************************************************************************
 *
 * Reference answers from the shipped runtime (tools/dump_image_ops.py):
 *
 *   distance_pp(0,0,3,4)  -> d:5
 *   distance_pp(1,1,1,1)  -> d:0
 *   angle_lx(0,0,1,0)     -> d:-1.570796327      (row increases downwards)
 *   angle_lx(0,0,0,1)     -> d:-0
 *   angle_lx(0,0,1,1)     -> d:-0.7853981634
 *   angle_lx(0,0,-1,0)    -> d:1.570796327
 *
 * The four angle_lx answers pin the formula down exactly:
 *   angle = atan2(-(Row2 - Row1), Column2 - Column1)
 * which is the angle between the line and the horizontal axis measured
 * counter-clockwise in the image coordinate system (row axis pointing down).
 *
 *****************************************************************************/

#include <math.h>
#include <stdlib.h>

#include "Halcon.h"

#include "tuple_op.h"

extern HProcParam* HtsInCtrlSlotOf(HProcContext* ctx, int par);

void HtsOpDistancePp(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    row1 = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    col1 = HtsInCtrlSlotOf(ctx, 1);
  HProcParam*    row2 = HtsInCtrlSlotOf(ctx, 2);
  HProcParam*    col2 = HtsInCtrlSlotOf(ctx, 3);
  INT4_8         n;
  INT4_8         i;
  double*        out;

  if (row1 == NULL || col1 == NULL || row2 == NULL || col2 == NULL)
    return;
  n = row1->num;
  if (n <= 0 || row2->num != n || col1->num != n || col2->num != n)
    return;
  out = (double*)malloc((size_t)n * sizeof(double));
  if (out == NULL)
    return;
  for (i = 0; i < n; i++)
  {
    double dr = HtsElemDouble(row2, i) - HtsElemDouble(row1, i);
    double dc = HtsElemDouble(col2, i) - HtsElemDouble(col1, i);
    out[i] = sqrt(dr * dr + dc * dc);
  }
  HtsOutDoubles(proc_handle, 0, out, n);
  free(out);
}

/* angle_lx(Row1, Column1, Row2, Column2, Angle) -- verified formula above. */
void HtsOpAngleLx(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    row1 = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    col1 = HtsInCtrlSlotOf(ctx, 1);
  HProcParam*    row2 = HtsInCtrlSlotOf(ctx, 2);
  HProcParam*    col2 = HtsInCtrlSlotOf(ctx, 3);
  INT4_8         n;
  INT4_8         i;
  double*        out;

  if (row1 == NULL || col1 == NULL || row2 == NULL || col2 == NULL)
    return;
  n = row1->num;
  if (n <= 0 || row2->num != n || col1->num != n || col2->num != n)
    return;
  out = (double*)malloc((size_t)n * sizeof(double));
  if (out == NULL)
    return;
  for (i = 0; i < n; i++)
  {
    double dr = HtsElemDouble(row2, i) - HtsElemDouble(row1, i);
    double dc = HtsElemDouble(col2, i) - HtsElemDouble(col1, i);
    out[i] = atan2(-dr, dc);
  }
  HtsOutDoubles(proc_handle, 0, out, n);
  free(out);
}