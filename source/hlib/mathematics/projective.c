/*****************************************************************************
 * projective.c -- projective (3x3 homogeneous) point and pixel transforms
 *****************************************************************************
 *
 * Recovered from the shipped projective_trans_pixel @0x182F72480 (see
 * tools/pe_disasm.py --rva 0x2f72480), which accepts a 6 OR 9 element matrix:
 *
 *   cmp rax, 6   -> 0x182F726A7   (affine form, padded with the [0,0,1] row)
 *   cmp rax, 9   -> 0x182F7251B   (full 3x3)
 *
 * and then adjusts the matrix twice before doing a plain homogeneous divide:
 *
 *   call 0x182FCF600 with 0.5     :  M := M * T(0.5, 0.5)
 *                                    (the third column becomes M*(0.5,0.5,1))
 *   call 0x182FCF4C0 with -0.5    :  M := T(-0.5, -0.5) * M
 *                                    (row1 -= 0.5*row3, row2 -= 0.5*row3)
 *
 * so the matrix is re-expressed in the pixel-centre frame, after which
 *
 *   w = m6*r + m7*c + m8
 *   R = (m0*r + m1*c + m2) / w
 *   C = (m3*r + m4*c + m5) / w
 *
 * Verified against six shipped answers in tests/hdev/projective_pixel.hdev,
 * including a matrix with a real perspective term (0.01,0.02) where the naive
 * forms give 2.7027/3.6036 instead of the shipped 2.61111/3.5.
 *
 *****************************************************************************/

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"

#include "tuple_op.h"

extern HProcParam* HtsInCtrlSlotOf(HProcContext* ctx, int par);

/* Read HomMat2D from `slot` as 3x3.  A 6 element affine matrix is padded with
   the [0,0,1] row, exactly as the shipped 0x182F726A7 branch does. */
static bool HtsProjReadMat(HProcParam const* slot, double m[9])
{
  INT4_8 i;

  if (slot == NULL)
    return false;
  if (slot->num >= 9)
  {
    for (i = 0; i < 9; i++)
      m[i] = HtsElemDouble(slot, i);
    return true;
  }
  if (slot->num < 6)
    return false;
  for (i = 0; i < 6; i++)
    m[i] = HtsElemDouble(slot, i);
  m[6] = 0.0;
  m[7] = 0.0;
  m[8] = 1.0;
  return true;
}

/* M' = T(-0.5,-0.5) * M * T(0.5,0.5), the pixel-centre frame of the shipped
   two-call prologue. */
static void HtsProjCentreMatrix(double const m[9], double out[9])
{
  double const t0 = m[0] * 0.5 + m[1] * 0.5 + m[2];
  double const t1 = m[3] * 0.5 + m[4] * 0.5 + m[5];
  double const t2 = m[6] * 0.5 + m[7] * 0.5 + m[8];

  out[0] = m[0] - 0.5 * m[6];
  out[1] = m[1] - 0.5 * m[7];
  out[2] = t0 - 0.5 * t2;
  out[3] = m[3] - 0.5 * m[6];
  out[4] = m[4] - 0.5 * m[7];
  out[5] = t1 - 0.5 * t2;
  out[6] = m[6];
  out[7] = m[7];
  out[8] = t2;
}

/* projective_trans_pixel @270 -- (HomMat2D, Row, Col) -> (RowTrans, ColTrans).
   Row and Col broadcast against each other like every other tuple pair. */
void HtsOpProjectiveTransPixel(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    mslot = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    rslot = HtsInCtrlSlotOf(ctx, 1);
  HProcParam*    cslot = HtsInCtrlSlotOf(ctx, 2);
  double         m[9];
  double         g[9];
  INT4_8         n;
  INT4_8         i;
  double*        rr;
  double*        cc;

  if (!HtsProjReadMat(mslot, m))
    return;
  if (rslot == NULL || cslot == NULL)
    return;
  HtsProjCentreMatrix(m, g);
  n = rslot->num;
  if (cslot->num < n)
    n = cslot->num;
  if (n <= 0)
    return;
  rr = (double*)malloc((size_t)n * sizeof(double));
  cc = (double*)malloc((size_t)n * sizeof(double));
  if (rr == NULL || cc == NULL)
  {
    free(rr);
    free(cc);
    return;
  }
  for (i = 0; i < n; i++)
  {
    double const r = HtsElemDouble(rslot, i);
    double const c = HtsElemDouble(cslot, i);
    double const w = g[6] * r + g[7] * c + g[8];

    rr[i] = (g[0] * r + g[1] * c + g[2]) / w;
    cc[i] = (g[3] * r + g[4] * c + g[5]) / w;
  }
  HtsOutDoubles(proc_handle, 0, rr, n);
  HtsOutDoubles(proc_handle, 1, cc, n);
  free(rr);
  free(cc);
}


/* projective_trans_point_2d @271 -- (HomMat2D, Row, Col, W) -> (Row', Col', W').
 *
 * Unlike projective_trans_pixel this is the PLAIN row-major product M*(r,c,w)
 * with no pixel-centre adjustment, and it does not divide: the homogeneous
 * weight comes back as the third output.  Measured against the shipped runtime
 * (tests/hdev/projective_point.hdev):
 *
 *   [2,0,0.5, 0,3,1, 0,0,1]      (3,4,1) -> (6.5, 13, 1)
 *   [1,0,0, 0,1,0, 0.01,0.02,1]  (3,4,1) -> (3, 4, 1.11)
 *   [1,0,0, 0,1,0, 0.01,0.02,1]  (3,4,2) -> (3, 4, 2.11)
 *
 * The pixel operator is the same matrix in the centre frame plus a division,
 * which is why its answer for the first case of the third row is 2.61111 and
 * not 3/1.11 = 2.7027. */
void HtsOpProjectiveTransPoint2d(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    mslot = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    rslot = HtsInCtrlSlotOf(ctx, 1);
  HProcParam*    cslot = HtsInCtrlSlotOf(ctx, 2);
  HProcParam*    wslot = HtsInCtrlSlotOf(ctx, 3);
  double         m[9];
  INT4_8         n;
  INT4_8         i;
  double*        rr;
  double*        cc;
  double*        ww;

  if (!HtsProjReadMat(mslot, m))
    return;
  if (rslot == NULL || cslot == NULL || wslot == NULL)
    return;
  n = rslot->num;
  if (cslot->num < n)
    n = cslot->num;
  if (wslot->num < n)
    n = wslot->num;
  if (n <= 0)
    return;
  rr = (double*)malloc((size_t)n * sizeof(double));
  cc = (double*)malloc((size_t)n * sizeof(double));
  ww = (double*)malloc((size_t)n * sizeof(double));
  if (rr == NULL || cc == NULL || ww == NULL)
  {
    free(rr);
    free(cc);
    free(ww);
    return;
  }
  for (i = 0; i < n; i++)
  {
    double const r = HtsElemDouble(rslot, i);
    double const c = HtsElemDouble(cslot, i);
    double const w = HtsElemDouble(wslot, i);

    rr[i] = m[0] * r + m[1] * c + m[2] * w;
    cc[i] = m[3] * r + m[4] * c + m[5] * w;
    ww[i] = m[6] * r + m[7] * c + m[8] * w;
  }
  HtsOutDoubles(proc_handle, 0, rr, n);
  HtsOutDoubles(proc_handle, 1, cc, n);
  HtsOutDoubles(proc_handle, 2, ww, n);
  free(rr);
  free(cc);
  free(ww);
}
