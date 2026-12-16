/*****************************************************************************
 * campar.c -- camera parameter tuple <-> 3x3 camera matrix
 *****************************************************************************
 *
 * Recovered from the shipped answers (see tests/hdev/campar.hdev) together
 * with the authoritative parameter table in system/operator_params.c:
 *
 *   cam_par_to_cam_mat @1899
 *     (CameraParam -> CameraMatrix, ImageWidth, ImageHeight)
 *     CameraParam is the 8 element area scan form
 *         [Focus, Kappa, Sx, Sy, Cx, Cy, Width, Height]
 *     (the typed 9 element form with a leading "area_scan_division" is also
 *     accepted and simply skipped).  The matrix is
 *         [[Focus/Sx, 0, Cx], [0, Focus/Sy, Cy], [0, 0, 1]]
 *     Measured with [0.016,0,7.4e-6,7.4e-6,320,240,640,480] -> 2162.16 on both
 *     diagonals and 320/240 in the last column; with Sx=5e-6, Sy=5.2e-6 the
 *     diagonals become 1600 and 1538.46, i.e. Focus/Sx and Focus/Sy.
 *     ImageWidth/Height are passed through from the parameter.
 *
 *   cam_mat_to_cam_par @1900
 *     (CameraMatrix, Kappa, ImageWidth, ImageHeight -> CameraParam)
 *     The second input is the Kappa of the parameter table, NOT a focus, and
 *     it is copied straight into the third output element.  The shipped build
 *     answers the 9 element typed form
 *         ["area_scan_division", m4, Kappa, m4/m0, 1, m2, m5, Width, Height]
 *     i.e. the same [Focus, Kappa, Sx, Sy, Cx, Cy, W, H] layout with a leading
 *     type string, where Sy is normalised to 1 so Focus reads out as m4.
 *     For [1600,0,301, 0,1538.46,205, 0,0,1] with Kappa 0.008 that is
 *         ["area_scan_division", 1538.46, 0.008, 0.961538, 1, 301, 205, 640, 480]
 *     Kappa 0.02 keeps element 1 at 1538.46 (it never depended on that input)
 *     and only moves element 2, and Width/Height come from the arguments
 *     rather than from the matrix.
 *
 *****************************************************************************/

#include <stddef.h>
#include <string.h>

#include "Halcon.h"

#include "tuple_op.h"

extern HProcParam* HtsInCtrlSlotOf(HProcContext* ctx, int par);

/* cam_par_to_cam_mat(CameraParam, CameraMatrix, ImageWidth, ImageHeight) */
void HtsOpCamParToCamMat(Hproc_handle proc_handle)
{
  HProcInstance* p    = (HProcInstance*)proc_handle;
  HProcContext*  ctx  = p->ctx;
  HProcParam*    slot = HtsInCtrlSlotOf(ctx, 0);
  INT4_8         base;
  double         focus;
  double         sx;
  double         sy;
  double         cx;
  double         cy;
  double         width;
  double         height;
  double         m[9];

  if (slot == NULL)
    return;
  base = (slot->num >= 9) ? 1 : 0; /* skip a leading type string */
  if (slot->num - base < 8)
    return;
  focus  = HtsElemDouble(slot, base + 0);
  sx     = HtsElemDouble(slot, base + 2);
  sy     = HtsElemDouble(slot, base + 3);
  cx     = HtsElemDouble(slot, base + 4);
  cy     = HtsElemDouble(slot, base + 5);
  width  = HtsElemDouble(slot, base + 6);
  height = HtsElemDouble(slot, base + 7);
  if (sx == 0.0 || sy == 0.0)
    return;

  m[0] = focus / sx;
  m[1] = 0.0;
  m[2] = cx;
  m[3] = 0.0;
  m[4] = focus / sy;
  m[5] = cy;
  m[6] = 0.0;
  m[7] = 0.0;
  m[8] = 1.0;

  HtsOutDoubles(proc_handle, 0, m, 9);
  HtsOutDoubles(proc_handle, 1, &width, 1);
  HtsOutDoubles(proc_handle, 2, &height, 1);
}

/* cam_mat_to_cam_par(CameraMatrix, Kappa, ImageWidth, ImageHeight, CameraParam) */
void HtsOpCamMatToCamPar(Hproc_handle proc_handle)
{
  HProcInstance* p    = (HProcInstance*)proc_handle;
  HProcContext*  ctx  = p->ctx;
  HProcParam*    slot = HtsInCtrlSlotOf(ctx, 0);
  double         m[9];
  double         kappa;
  double         width;
  double         height;
  INT4_8         i;
  HtsOutElem     elems[9];

  if (slot == NULL || slot->num < 9)
    return;
  for (i = 0; i < 9; i++)
    m[i] = HtsElemDouble(slot, i);
  kappa  = HtsElemDouble(HtsInCtrlSlotOf(ctx, 1), 0);
  width  = HtsElemDouble(HtsInCtrlSlotOf(ctx, 2), 0);
  height = HtsElemDouble(HtsInCtrlSlotOf(ctx, 3), 0);
  if (m[0] == 0.0 || m[4] == 0.0)
    return;

  memset(elems, 0, sizeof elems);
  elems[0].kind = 2;
  elems[0].s    = "area_scan_division";
  elems[1].kind = 1;
  elems[1].d    = m[4];       /* Focus, with Sy normalised to 1 */
  elems[2].kind = 1;
  elems[2].d    = kappa;
  elems[3].kind = 1;
  elems[3].d    = m[4] / m[0]; /* Sx */
  elems[4].kind = 1;
  elems[4].d    = 1.0;         /* Sy */
  elems[5].kind = 1;
  elems[5].d    = m[2];        /* Cx */
  elems[6].kind = 1;
  elems[6].d    = m[5];        /* Cy */
  elems[7].kind = 1;
  elems[7].d    = width;
  elems[8].kind = 1;
  elems[8].d    = height;

  HtsOutMixedTuple(proc_handle, 0, elems, 9);
}