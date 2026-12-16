/*****************************************************************************
 * hommat.c -- homogeneous 2D transformation matrices (P4.5 mathematics)
 *****************************************************************************
 *
 * Reference answers from the shipped runtime (tools/dump_image_ops.py):
 *
 *   hom_mat2d_identity()                          -> d:1|0|0|0|1|0
 *   hom_mat2d_translate(I,10,20)                  -> d:1|0|10|0|1|20
 *   hom_mat2d_rotate(I,pi/2,0,0)                  -> d:6.123233996e-17|-1|0|1|6.123233996e-17|0
 *   affine_trans_point_2d(translate(10,20),1,2)   -> d:11  d:22
 *
 * The layout is the documented row-major (r,c) form
 *   [ cos -sin tx ]
 *   [ sin  cos ty ]
 * and the rotation is applied about an arbitrary point (Px,Py), so
 *   T(Px,Py) * R(phi) * T(-Px,-Py)
 * which collapses to the plain rotation for (0,0). The tiny 6.12e-17 instead of
 * an exact 0 proves the shipped runtime computes cos(pi/2) with the same libm
 * call rather than a table.
 *
 *****************************************************************************/

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"

#include "tuple_op.h"

extern HProcParam* HtsInCtrlSlotOf(HProcContext* ctx, int par);

/* Read a 6 element hom_mat2d control parameter. */
static bool HtsReadHomMat(HProcParam const* slot, double out[6])
{
  INT4_8 i;

  if (slot == NULL || slot->num < 6)
    return false;
  for (i = 0; i < 6; i++)
    out[i] = HtsElemDouble(slot, i);
  return true;
}

void HtsOpHomMat2dIdentity(Hproc_handle proc_handle)
{
  static double const identity[6] = {1.0, 0.0, 0.0, 0.0, 1.0, 0.0};

  HtsOutDoubles(proc_handle, 0, identity, 6);
}

/* hom_mat2d_translate(HomMat2D, Tx, Ty, HomMat2DTranslate) */
void HtsOpHomMat2dTranslate(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  double         m[6];
  double         out[6];

  if (!HtsReadHomMat(HtsInCtrlSlotOf(ctx, 0), m))
    return;
  out[0] = m[0];
  out[1] = m[1];
  out[2] = m[2] + HtsElemDouble(HtsInCtrlSlotOf(ctx, 1), 0);
  out[3] = m[3];
  out[4] = m[4];
  out[5] = m[5] + HtsElemDouble(HtsInCtrlSlotOf(ctx, 2), 0);
  HtsOutDoubles(proc_handle, 0, out, 6);
}

/* hom_mat2d_rotate(HomMat2D, Phi, Px, Py, HomMat2DRotate) */
void HtsOpHomMat2dRotate(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  double         m[6];
  double         out[6];
  double         phi;
  double         px;
  double         py;
  double         c;
  double         s;

  if (!HtsReadHomMat(HtsInCtrlSlotOf(ctx, 0), m))
    return;
  phi = HtsElemDouble(HtsInCtrlSlotOf(ctx, 1), 0);
  px = HtsElemDouble(HtsInCtrlSlotOf(ctx, 2), 0);
  py = HtsElemDouble(HtsInCtrlSlotOf(ctx, 3), 0);
  c = cos(phi);
  s = sin(phi);
  {
    /* R = T(px,py) * [c -s 0; s c 0] * T(-px,-py) */
    double r[6];
    double t1[6];
    double t2[6];

    r[0] = c;  r[1] = -s; r[2] = 0.0;
    r[3] = s;  r[4] = c;  r[5] = 0.0;
    t1[0] = 1.0; t1[1] = 0.0; t1[2] = px;
    t1[3] = 0.0; t1[4] = 1.0; t1[5] = py;
    t2[0] = 1.0; t2[1] = 0.0; t2[2] = -px;
    t2[3] = 0.0; t2[4] = 1.0; t2[5] = -py;
    /* t1 * r */
    out[0] = t1[0] * r[0] + t1[1] * r[3];
    out[1] = t1[0] * r[1] + t1[1] * r[4];
    out[2] = t1[0] * r[2] + t1[1] * r[5] + t1[2];
    out[3] = t1[3] * r[0] + t1[4] * r[3];
    out[4] = t1[3] * r[1] + t1[4] * r[4];
    out[5] = t1[3] * r[2] + t1[4] * r[5] + t1[5];
    /* (t1*r) * t2 */
    {
      double m2[6];
      m2[0] = out[0] * t2[0] + out[1] * t2[3];
      m2[1] = out[0] * t2[1] + out[1] * t2[4];
      m2[2] = out[0] * t2[2] + out[1] * t2[5] + out[2];
      m2[3] = out[3] * t2[0] + out[4] * t2[3];
      m2[4] = out[3] * t2[1] + out[4] * t2[4];
      m2[5] = out[3] * t2[2] + out[4] * t2[5] + out[5];
      memcpy(out, m2, sizeof(out));
    }
  }
  /* the result replaces the input matrix (HALCON appends to the chain) */
  {
    double res[6];
    int    i;
    /* out = m * (computed) */
    res[0] = m[0] * out[0] + m[1] * out[3];
    res[1] = m[0] * out[1] + m[1] * out[4];
    res[2] = m[0] * out[2] + m[1] * out[5] + m[2];
    res[3] = m[3] * out[0] + m[4] * out[3];
    res[4] = m[3] * out[1] + m[4] * out[4];
    res[5] = m[3] * out[2] + m[4] * out[5] + m[5];
    for (i = 0; i < 6; i++)
      out[i] = res[i];
  }
  HtsOutDoubles(proc_handle, 0, out, 6);
}

/* affine_trans_point_2d(HomMat2D, Px, Py, Qx, Qy) -- verified (1,2) -> (11,22)
   after translate(10,20). */
void HtsOpAffineTransPoint2d(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    px = HtsInCtrlSlotOf(ctx, 1);
  HProcParam*    py = HtsInCtrlSlotOf(ctx, 2);
  double         m[6];
  INT4_8         n;
  INT4_8         i;
  double*        qx;
  double*        qy;

  if (!HtsReadHomMat(HtsInCtrlSlotOf(ctx, 0), m))
    return;
  if (px == NULL || py == NULL)
    return;
  n = px->num < py->num ? px->num : py->num;
  if (n <= 0)
    return;
  qx = (double*)malloc((size_t)n * sizeof(double));
  qy = (double*)malloc((size_t)n * sizeof(double));
  if (qx == NULL || qy == NULL)
  {
    free(qx);
    free(qy);
    return;
  }
  for (i = 0; i < n; i++)
  {
    double x = HtsElemDouble(px, i);
    double y = HtsElemDouble(py, i);
    qx[i] = m[0] * x + m[1] * y + m[2];
    qy[i] = m[3] * x + m[4] * y + m[5];
  }
  HtsOutDoubles(proc_handle, 0, qx, n);
  HtsOutDoubles(proc_handle, 1, qy, n);
  free(qx);
  free(qy);
}
/* ---- 2D matrix family, conventions measured against the shipped runtime ----
 *
 *   hom_mat2d_translate_local(H,t)  -> H * T
 *   hom_mat2d_rotate_local(H,phi)   -> H * R
 *   hom_mat2d_scale(H,s,P)          -> T(P) * diag(s) * T(-P) * H
 *   hom_mat2d_scale_local(H,s)      -> H * diag(s)
 *   hom_mat2d_compose(A,B)          -> A * B
 *   hom_mat2d_transpose(H)          -> the 3x3 form transposed, NINE values
 *   hom_mat2d_determinant(H)        -> r00*r11 - r01*r10
 *
 * All of it is measured in tests/hdev/hom_mat2d.hdev, including the 9 element
 * answer of transpose (the input is 2x3 and comes back 3x3) and the fact that
 * hom_mat2d_scale's pivot term is P - S*P rather than P - S*R*P: scaling
 * rotate(0.5) by (2,3) about (1,2) answers the translation (-1,-4). */

/* out = a * b for the row-major 2x3 form [r00 r01 tr ; r10 r11 tc]. */
static void HtsMat2Mul(double const a[6], double const b[6], double out[6])
{
  double const r00 = a[0] * b[0] + a[1] * b[3];
  double const r01 = a[0] * b[1] + a[1] * b[4];
  double const r10 = a[3] * b[0] + a[4] * b[3];
  double const r11 = a[3] * b[1] + a[4] * b[4];

  out[0] = r00;
  out[1] = r01;
  out[3] = r10;
  out[4] = r11;
  /* the translation maps through a's rotation, not through the product's */
  out[2] = a[0] * b[2] + a[1] * b[5] + a[2];
  out[5] = a[3] * b[2] + a[4] * b[5] + a[5];
}

/* hom_mat2d_translate_local @286 -- H * T */
void HtsOpHomMat2dTranslateLocal(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  double         m[6];
  double         out[6];
  double         tx;
  double         ty;

  if (!HtsReadHomMat(HtsInCtrlSlotOf(ctx, 0), m))
    return;
  tx = HtsElemDouble(HtsInCtrlSlotOf(ctx, 1), 0);
  ty = HtsElemDouble(HtsInCtrlSlotOf(ctx, 2), 0);
  out[0] = m[0];
  out[1] = m[1];
  out[3] = m[3];
  out[4] = m[4];
  out[2] = m[0] * tx + m[1] * ty + m[2];
  out[5] = m[3] * tx + m[4] * ty + m[5];
  HtsOutDoubles(proc_handle, 0, out, 6);
}

/* hom_mat2d_rotate_local @282 -- H * R */
void HtsOpHomMat2dRotateLocal(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  double         m[6];
  double         out[6];
  double         phi;
  double         c;
  double         s;

  if (!HtsReadHomMat(HtsInCtrlSlotOf(ctx, 0), m))
    return;
  phi = HtsElemDouble(HtsInCtrlSlotOf(ctx, 1), 0);
  c = cos(phi);
  s = sin(phi);
  out[0] = m[0] * c + m[1] * s;
  out[1] = -m[0] * s + m[1] * c;
  out[3] = m[3] * c + m[4] * s;
  out[4] = -m[3] * s + m[4] * c;
  out[2] = m[2];
  out[5] = m[5];
  HtsOutDoubles(proc_handle, 0, out, 6);
}

/* hom_mat2d_scale_local @284 -- H * diag(sx,sy) */
void HtsOpHomMat2dScaleLocal(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  double         m[6];
  double         out[6];
  double         sx;
  double         sy;

  if (!HtsReadHomMat(HtsInCtrlSlotOf(ctx, 0), m))
    return;
  sx = HtsElemDouble(HtsInCtrlSlotOf(ctx, 1), 0);
  sy = HtsElemDouble(HtsInCtrlSlotOf(ctx, 2), 0);
  out[0] = m[0] * sx;
  out[1] = m[1] * sy;
  out[3] = m[3] * sx;
  out[4] = m[4] * sy;
  out[2] = m[2];
  out[5] = m[5];
  HtsOutDoubles(proc_handle, 0, out, 6);
}

/* hom_mat2d_scale @285 -- T(P) * diag(sx,sy) * T(-P) * H */
void HtsOpHomMat2dScale(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  double         m[6];
  double         out[6];
  double         sx;
  double         sy;
  double         px;
  double         py;

  if (!HtsReadHomMat(HtsInCtrlSlotOf(ctx, 0), m))
    return;
  sx = HtsElemDouble(HtsInCtrlSlotOf(ctx, 1), 0);
  sy = HtsElemDouble(HtsInCtrlSlotOf(ctx, 2), 0);
  px = HtsElemDouble(HtsInCtrlSlotOf(ctx, 3), 0);
  py = HtsElemDouble(HtsInCtrlSlotOf(ctx, 4), 0);
  /* S * H, i.e. the whole first ROW scales by sx and the second by sy.  Answering
     H * S instead (one column each) was the first guess and is wrong: the
     shipped hom_mat2d_scale of rotate(0.5) by (2,3) answers [1.75517,
     -0.958851, 0, 1.43828, 2.63275, 0]. */
  out[0] = sx * m[0];
  out[1] = sx * m[1];
  out[3] = sy * m[3];
  out[4] = sy * m[4];
  out[2] = m[2] - (sx * px - px);
  out[5] = m[5] - (sy * py - py);
  HtsOutDoubles(proc_handle, 0, out, 6);
}

/* hom_mat2d_compose @277 -- A * B */
void HtsOpHomMat2dCompose(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  double         a[6];
  double         b[6];
  double         out[6];

  if (!HtsReadHomMat(HtsInCtrlSlotOf(ctx, 0), a))
    return;
  if (!HtsReadHomMat(HtsInCtrlSlotOf(ctx, 1), b))
    return;
  HtsMat2Mul(a, b, out);
  HtsOutDoubles(proc_handle, 0, out, 6);
}

/* hom_mat2d_invert @276 */
void HtsOpHomMat2dInvert(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  double         m[6];
  double         out[6];
  double         det;

  if (!HtsReadHomMat(HtsInCtrlSlotOf(ctx, 0), m))
    return;
  det = m[0] * m[4] - m[1] * m[3];
  if (det == 0.0)
    return;
  out[0] = m[4] / det;
  out[1] = -m[1] / det;
  out[3] = -m[3] / det;
  out[4] = m[0] / det;
  out[2] = -(out[0] * m[2] + out[1] * m[5]);
  out[5] = -(out[3] * m[2] + out[4] * m[5]);
  if (out[2] == 0.0)
    out[2] = 0.0;
  if (out[3] == 0.0)
    out[3] = 0.0;
  HtsOutDoubles(proc_handle, 0, out, 6);
}

/* hom_mat2d_transpose @275 -- NINE values: the 2x3 matrix padded to 3x3 and
   transposed. */
void HtsOpHomMat2dTranspose(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  double         m[6];
  double         out[9];

  if (!HtsReadHomMat(HtsInCtrlSlotOf(ctx, 0), m))
    return;
  out[0] = m[0];
  out[1] = m[3];
  out[2] = 0.0;
  out[3] = m[1];
  out[4] = m[4];
  out[5] = 0.0;
  out[6] = m[2];
  out[7] = m[5];
  out[8] = 1.0;
  HtsOutDoubles(proc_handle, 0, out, 9);
}

/* hom_mat2d_determinant @274 */
void HtsOpHomMat2dDeterminant(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  double         m[6];
  double         det;

  if (!HtsReadHomMat(HtsInCtrlSlotOf(ctx, 0), m))
    return;
  det = m[0] * m[4] - m[1] * m[3];
  HtsOutDoubles(proc_handle, 0, &det, 1);
}


/* affine_trans_pixel @272 -- forward transform of a pixel coordinate:
   dst = M * (r + 0.5, c + 0.5) - 0.5.  Same centre convention as
   affine_trans_image, only in the forward direction.  Measured:
   identity keeps (3,4); rotating by 0.5 rad maps (3,4) to (0.414124, 5.12711)
   and scaling by (2,3) after that maps (1,3) to (-0.223231, 12.872). */
void HtsOpAffineTransPixel(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  double         m[6];
  HProcParam*    rslot = HtsInCtrlSlotOf(ctx, 1);
  HProcParam*    cslot = HtsInCtrlSlotOf(ctx, 2);
  INT4_8         n;
  INT4_8         i;
  double*        rr;
  double*        cc;

  if (!HtsReadHomMat(HtsInCtrlSlotOf(ctx, 0), m))
    return;
  if (rslot == NULL || cslot == NULL)
    return;
  n = rslot->num < cslot->num ? rslot->num : cslot->num;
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
    double const pr = HtsElemDouble(rslot, i) + 0.5;
    double const pc = HtsElemDouble(cslot, i) + 0.5;

    rr[i] = m[0] * pr + m[1] * pc + m[2] - 0.5;
    cc[i] = m[3] * pr + m[4] * pc + m[5] - 0.5;
  }
  HtsOutDoubles(proc_handle, 0, rr, n);
  HtsOutDoubles(proc_handle, 1, cc, n);
  free(rr);
  free(cc);
}

/* hom_mat2d_to_affine_par @263 -- (HomMat2D -> A, B, C, D, Tx, Ty)
 *
 *   A  = hypot(m0, m3)          row scale
 *   B  = hypot(m1, m4)          column scale
 *   C  = atan2(m3, m0)          rotation
 *   D  = atan2(-m1, m4) - C     slant
 *   Tx = m2, Ty = m5
 *
 * Measured against [1.755166, -0.958852, 1, 1.438278, 2.632749, 2], which the
 * shipped runtime answers as 2.26919 / 2.80192 / 0.686491 / -0.337221 / 1 / 2;
 * every candidate that used asin(-m1/B) for the slant or kept the raw
 * atan2(-m1, m4) was off by 0.35 or more, so the difference matters. */
void HtsOpHomMat2dToAffinePar(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  double         m[6];
  double         out[6];

  if (!HtsReadHomMat(HtsInCtrlSlotOf(ctx, 0), m))
    return;
  out[0] = hypot(m[0], m[3]);
  out[1] = hypot(m[1], m[4]);
  out[2] = atan2(m[3], m[0]);
  out[3] = atan2(-m[1], m[4]) - out[2];
  out[4] = m[2];
  out[5] = m[5];
  HtsOutDoubles(proc_handle, 0, &out[0], 1);
  HtsOutDoubles(proc_handle, 1, &out[1], 1);
  HtsOutDoubles(proc_handle, 2, &out[2], 1);
  HtsOutDoubles(proc_handle, 3, &out[3], 1);
  HtsOutDoubles(proc_handle, 4, &out[4], 1);
  HtsOutDoubles(proc_handle, 5, &out[5], 1);
}

/* vector_angle_to_rigid( : : Row1, Column1, Angle1, Row2, Column2, Angle2 :
 *                        HomMat2D)
 *
 * Recovered from the scalar body at 0x182fc7a80 (the SIMD dispatcher
 * 0x182fc7900 selects it).  With d = Angle2 - Angle1 the assembly computes
 *
 *   c = cos(d)                       s = sin(d)
 *   [0] = c          [1] = -s        (sign flipped with the 0x1840fd4a0 mask)
 *   [3] = s          [4] = c
 *   [2] = Row2 + (-Row1 * c + Column1 * s)
 *   [5] = Column2 + (-Row1 * s - Column1 * c)
 *
 * which maps (Row1, Column1) onto (Row2, Column2) with the orientation change
 * Angle1 -> Angle2. */
void HtsOpVectorAngleToRigid(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    pr1 = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    pc1 = HtsInCtrlSlotOf(ctx, 1);
  HProcParam*    pa1 = HtsInCtrlSlotOf(ctx, 2);
  HProcParam*    pr2 = HtsInCtrlSlotOf(ctx, 3);
  HProcParam*    pc2 = HtsInCtrlSlotOf(ctx, 4);
  HProcParam*    pa2 = HtsInCtrlSlotOf(ctx, 5);
  double         r1, c1, a1, r2, c2, a2;
  double         cc, ss;
  double         out[6];

  if (pr1 == NULL || pc1 == NULL || pa1 == NULL || pr2 == NULL ||
      pc2 == NULL || pa2 == NULL)
  {
    HProcFail(proc_handle, 1401); /* wrong number of control values */
    return;
  }
  r1 = HtsElemDouble(pr1, 0);
  c1 = HtsElemDouble(pc1, 0);
  a1 = HtsElemDouble(pa1, 0);
  r2 = HtsElemDouble(pr2, 0);
  c2 = HtsElemDouble(pc2, 0);
  a2 = HtsElemDouble(pa2, 0);
  cc = cos(a2 - a1);
  ss = sin(a2 - a1);
  out[0] = cc;
  out[1] = -ss;
  out[2] = r2 + (-r1 * cc + c1 * ss);
  out[3] = ss;
  out[4] = cc;
  out[5] = c2 + (-r1 * ss - c1 * cc);
  HtsOutDoubles(proc_handle, 0, out, 6);
}

/* vector_to_rigid( : : Row1, Column1, Row2, Column2 : HomMat2D)
 *
 * Recovered from the shared body at 0x182fb7bc0, which the dispatch entry
 * 0x182fa7e80 calls after checking that all four tuples have the same length
 * and that at least two points were given (0x579 otherwise).  With the point
 * means (mr1, mc1) and (mr2, mc2):
 *
 *   A = sum((r1-mr1)(r2-mr2) + (c1-mc1)(c2-mc2))
 *   B = sum((r1-mr1)(c2-mc2) - (c1-mc1)(r2-mr2))
 *   len = sqrt(A*A + B*B)                     0 -> error 0x23fb
 *   c = A/len,  s = B/len
 *
 * and the matrix is the same rigid form vector_angle_to_rigid builds:
 *
 *   [ c, -s, mr2 - mr1*c + mc1*s ; s, c, mc2 - mr1*s - mc1*c ] */
void HtsOpVectorToRigid(Hproc_handle proc_handle)
{
  HProcInstance* p    = (HProcInstance*)proc_handle;
  HProcContext*  ctx  = p->ctx;
  HProcParam*    pr1  = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    pc1  = HtsInCtrlSlotOf(ctx, 1);
  HProcParam*    pr2  = HtsInCtrlSlotOf(ctx, 2);
  HProcParam*    pc2  = HtsInCtrlSlotOf(ctx, 3);
  INT4_8         n;
  double         mr1 = 0.0, mc1 = 0.0, mr2 = 0.0, mc2 = 0.0;
  double         a = 0.0, b = 0.0, len, cc, ss;
  double         out[6];
  INT4_8         i;

  if (pr1 == NULL || pc1 == NULL || pr2 == NULL || pc2 == NULL)
  {
    HProcFail(proc_handle, 1401);
    return;
  }
  n = pr1->num;
  if (n < 2)
  {
    HProcFail(proc_handle, 0x579); /* too few points */
    return;
  }
  if (pc1->num != n || pr2->num != n || pc2->num != n)
  {
    HProcFail(proc_handle, 0x57a); /* inconsistent point counts */
    return;
  }
  for (i = 0; i < n; i++)
  {
    mr1 += HtsElemDouble(pr1, i);
    mc1 += HtsElemDouble(pc1, i);
    mr2 += HtsElemDouble(pr2, i);
    mc2 += HtsElemDouble(pc2, i);
  }
  mr1 /= (double)n;
  mc1 /= (double)n;
  mr2 /= (double)n;
  mc2 /= (double)n;
  for (i = 0; i < n; i++)
  {
    double dr1 = HtsElemDouble(pr1, i) - mr1;
    double dc1 = HtsElemDouble(pc1, i) - mc1;
    double dr2 = HtsElemDouble(pr2, i) - mr2;
    double dc2 = HtsElemDouble(pc2, i) - mc2;

    a += dr1 * dr2 + dc1 * dc2;
    b += dr1 * dc2 - dr2 * dc1;
  }
  len = sqrt(a * a + b * b);
  if (!(len > 0.0))
  {
    HProcFail(proc_handle, 0x23fb); /* degenerate point set */
    return;
  }
  cc = a / len;
  ss = b / len;
  out[0] = cc;
  out[1] = ss == 0.0 ? 0.0 : -ss;
  out[2] = mr2 + (-mr1 * cc + mc1 * ss);
  out[3] = ss == 0.0 ? -0.0 : ss;
  out[4] = cc;
  out[5] = mc2 + (-mr1 * ss - mc1 * cc);
  HtsOutDoubles(proc_handle, 0, out, 6);
}

/* Read a 3D matrix that may be stored either as the 12 element compact form
   (three rows of four) or as the full 16 element 4x4. */
static bool HtsReadHomMat3(HProcParam const* slot, double out[16])
{
  INT4_8 i;

  if (slot == NULL || (slot->num != 12 && slot->num != 16))
    return false;
  for (i = 0; i < slot->num; i++)
    out[i] = HtsElemDouble(slot, i);
  if (slot->num == 12)
  {
    out[12] = 0.0;
    out[13] = 0.0;
    out[14] = 0.0;
    out[15] = 1.0;
  }
  return true;
}

/* hom_mat3d_transpose(HomMat3D, HomMat3DTranspose)
 *
 * Recovered from 0x182faab40: the input may hold 12 or 16 values (12 is
 * completed with the row (0,0,0,1), anything else answers 0x579) and the
 * output always holds the full 16 element transpose -- measured on the shipped
 * runtime, transpose of [1,0,0,5, 0,1,0,6, 0,0,1,7] is
 * [1,0,0,0, 0,1,0,0, 0,0,1,0, 5,6,7,1]. */
void HtsOpHomMat3dTranspose(Hproc_handle proc_handle)
{
  HProcInstance* p    = (HProcInstance*)proc_handle;
  HProcContext*  ctx  = p->ctx;
  HProcParam*    slot = HtsInCtrlSlotOf(ctx, 0);
  double         m[16];
  double         out[16];
  int            r, c;

  if (!HtsReadHomMat3(slot, m))
  {
    HProcFail(proc_handle, 0x579);
    return;
  }
  for (r = 0; r < 4; r++)
    for (c = 0; c < 4; c++)
      out[c * 4 + r] = m[r * 4 + c];
  HtsOutDoubles(proc_handle, 0, out, 16);
}

/* hom_mat3d_determinant(HomMat3D : : : Determinant)
 *
 * The determinant of the upper left 3x3 block; the translation column and the
 * bottom row (0,0,0,1) do not change it.  Measured: the determinant of an
 * identity with a translation of (5,6,7) is 1. */
void HtsOpHomMat3dDeterminant(Hproc_handle proc_handle)
{
  HProcInstance* p    = (HProcInstance*)proc_handle;
  HProcContext*  ctx  = p->ctx;
  HProcParam*    slot = HtsInCtrlSlotOf(ctx, 0);
  double         m[16];
  double         d;

  if (!HtsReadHomMat3(slot, m))
  {
    HProcFail(proc_handle, 0x579);
    return;
  }
  d = m[0] * (m[5] * m[10] - m[6] * m[9]) -
      m[1] * (m[4] * m[10] - m[6] * m[8]) +
      m[2] * (m[4] * m[9] - m[5] * m[8]);
  HtsOutDoubles(proc_handle, 0, &d, 1);
}
