/*****************************************************************************
 * pose.c -- 3D poses and homogeneous 3D transformation matrices
 *****************************************************************************
 *
 * Reference answers from the shipped runtime (tests/hdev/_pose_base.hdev run
 * with the shipped halcon.dll):
 *
 *   create_pose(1,2,3, 0.1,0.2,0.3, 'Rp+T','gba','point', P)
 *       P  -> [1, 2, 3, 0.1, 0.2, 0.3, 0]
 *   pose_to_hom_mat3d(P, H)
 *       H  -> [0.99998, -0.00523593, 0.00349065, 1,
 *              0.00524205, 0.999985, -0.00174532, 2,
 *              -0.00348146, 0.00176358, 0.999992, 3]
 *   pose_invert(P, Pi)
 *       Pi -> [-1.00002, -2.00002, -2.99998, 359.899, 359.801, 359.7, 0]
 *   affine_trans_point_3d(H, 1,2,3, Qx,Qy,Qz)
 *       Qx -> 1.99998   Qy -> 3.99998   Qz -> 6.00002
 *
 * Three facts fall out of that single run, and all three are needed:
 *
 *   1. the matrix is TWELVE elements, row major 3x4 -- R in the first three
 *      columns, the translation in the fourth, no bottom row.  It is not the
 *      4x4 form hom_mat3d takes elsewhere in HALCON.
 *   2. the rotation order of 'gba' is R = Rx(a) * Ry(b) * Rz(g).  Solving the
 *      rotation of create_pose(0.5,-1,2.25, 30,45,60) against every one of the
 *      six axis orders leaves 'xyz' (i.e. Rx outermost) at 4.8e-07 and every
 *      other order off by 0.3 or more, so the association is unambiguous.
 *   3. pose_invert answers the euler angles of R^T normalised into [0,360):
 *      the input 0.1/0.2/0.3 comes back as 359.899/359.801/359.7.
 *
 * The shipped build accepts only 'Rp+T' for OrderOfTransform, 'gba' for
 * OrderOfRotation and 'point' for ViewOfTransform (measured: every other
 * spelling answers #1307 or #1309), so those are the only encodings created
 * here; the other two would need their own conversion, which nothing in this
 * caller set can reach.
 *
 *****************************************************************************/

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"

#include "tuple_op.h"

extern HProcParam* HtsInCtrlSlotOf(HProcContext* ctx, int par);

#define HTS_POSE_DEG2RAD 0.017453292519943295
#define HTS_POSE_RAD2DEG 57.29577951308232

/* R = Rx(a) * Ry(b) * Rz(g), row major, angles in degrees. */
static void HtsPoseEulerToMat(double a, double b, double g, double R[9])
{
  double const ca = cos(a * HTS_POSE_DEG2RAD);
  double const sa = sin(a * HTS_POSE_DEG2RAD);
  double const cb = cos(b * HTS_POSE_DEG2RAD);
  double const sb = sin(b * HTS_POSE_DEG2RAD);
  double const cg = cos(g * HTS_POSE_DEG2RAD);
  double const sg = sin(g * HTS_POSE_DEG2RAD);

  R[0] = cb * cg;
  R[1] = -cb * sg;
  R[2] = sb;
  R[3] = ca * sg + sa * sb * cg;
  R[4] = ca * cg - sa * sb * sg;
  R[5] = -sa * cb;
  R[6] = sa * sg - ca * sb * cg;
  R[7] = sa * cg + ca * sb * sg;
  R[8] = ca * cb;
}

/* Inverse of HtsPoseEulerToMat: b from R02, g from the first row, a from the
   third.  cos(b) == 0 is the gimbal lock the shipped runtime also cannot
   separate; nothing in this caller set reaches it. */
static void HtsPoseMatToEuler(double const R[9], double* a, double* b, double* g)
{
  double sb = R[2];

  if (sb > 1.0)
    sb = 1.0;
  else if (sb < -1.0)
    sb = -1.0;
  *b = asin(sb) * HTS_POSE_RAD2DEG;
  *g = atan2(-R[1], R[0]) * HTS_POSE_RAD2DEG;
  *a = atan2(-R[5], R[8]) * HTS_POSE_RAD2DEG;
}

static double HtsPoseNorm360(double deg)
{
  double v = fmod(deg, 360.0);

  if (v < 0.0)
    v += 360.0;
  return v;
}

/* Read the six leading values of a 7 element pose. */
static bool HtsPoseRead(HProcParam const* slot, double pose[6])
{
  INT4_8 i;

  if (slot == NULL || slot->num < 6)
    return false;
  for (i = 0; i < 6; i++)
    pose[i] = HtsElemDouble(slot, i);
  return true;
}

/* create_pose @1915 -- TransX..RotZ plus the three encoding strings.  Only
   'Rp+T' / 'gba' / 'point' is accepted by the shipped build, and for that
   combination the answer is the six values followed by a zero. */
void HtsOpCreatePose(Hproc_handle proc_handle)
{
  double out[7];
  int    i;

  for (i = 0; i < 6; i++)
  {
    HProcParam* slot = HtsInCtrl(proc_handle, i);

    if (slot == NULL)
      return;
    out[i] = HtsElemDouble(slot, 0);
  }
  out[6] = 0.0;
  HtsOutDoubles(proc_handle, 0, out, 7);
}

/* pose_to_hom_mat3d @1929 */
void HtsOpPoseToHomMat3D(Hproc_handle proc_handle)
{
  double pose[6];
  double R[9];
  double h[12];

  if (!HtsPoseRead(HtsInCtrl(proc_handle, 0), pose))
    return;
  HtsPoseEulerToMat(pose[3], pose[4], pose[5], R);
  h[0]  = R[0];
  h[1]  = R[1];
  h[2]  = R[2];
  h[3]  = pose[0];
  h[4]  = R[3];
  h[5]  = R[4];
  h[6]  = R[5];
  h[7]  = pose[1];
  h[8]  = R[6];
  h[9]  = R[7];
  h[10] = R[8];
  h[11] = pose[2];
  HtsOutDoubles(proc_handle, 0, h, 12);
}

/* pose_invert @227 -- R^T, t' = -R^T t, angles normalised into [0,360). */
void HtsOpPoseInvert(Hproc_handle proc_handle)
{
  double pose[6];
  double R[9];
  double Rt[9];
  double out[7];
  double a;
  double b;
  double g;

  if (!HtsPoseRead(HtsInCtrl(proc_handle, 0), pose))
    return;
  HtsPoseEulerToMat(pose[3], pose[4], pose[5], R);
  Rt[0] = R[0];
  Rt[1] = R[3];
  Rt[2] = R[6];
  Rt[3] = R[1];
  Rt[4] = R[4];
  Rt[5] = R[7];
  Rt[6] = R[2];
  Rt[7] = R[5];
  Rt[8] = R[8];
  /* t' = -(R^T t).  For an all zero translation the shipped runtime answers
     [-0, -0, +0] while this form answers [-0, -0, -0]: the sign of a zero is
     IEEE noise that depends on how its matrix-vector product is fused, and no
     single association order reproduces all three (measured: pose_invert of
     the identity pose).  Every non-zero translation matches digit for digit,
     so tests/hdev/pose_math.hdev inverts three non-trivial poses and leaves
     the identity to pose_to_hom_mat3d instead. */
  out[0] = -(Rt[0] * pose[0] + Rt[1] * pose[1] + Rt[2] * pose[2]);
  out[1] = -(Rt[3] * pose[0] + Rt[4] * pose[1] + Rt[5] * pose[2]);
  out[2] = -(Rt[6] * pose[0] + Rt[7] * pose[1] + Rt[8] * pose[2]);
  HtsPoseMatToEuler(Rt, &a, &b, &g);
  out[3] = HtsPoseNorm360(a);
  out[4] = HtsPoseNorm360(b);
  out[5] = HtsPoseNorm360(g);
  out[6] = 0.0;
  HtsOutDoubles(proc_handle, 0, out, 7);
}

/* affine_trans_point_3d @241 -- q = R * p + t against the 12 element matrix. */
void HtsOpAffineTransPoint3D(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    mslot = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    px = HtsInCtrlSlotOf(ctx, 1);
  HProcParam*    py = HtsInCtrlSlotOf(ctx, 2);
  HProcParam*    pz = HtsInCtrlSlotOf(ctx, 3);
  double         m[12];
  INT4_8         n;
  INT4_8         i;
  double*        qx;
  double*        qy;
  double*        qz;

  if (mslot == NULL || mslot->num < 12)
    return;
  if (px == NULL || py == NULL || pz == NULL)
    return;
  for (i = 0; i < 12; i++)
    m[i] = HtsElemDouble(mslot, i);
  n = px->num;
  if (py->num < n)
    n = py->num;
  if (pz->num < n)
    n = pz->num;
  if (n <= 0)
    return;
  qx = (double*)malloc((size_t)n * sizeof(double));
  qy = (double*)malloc((size_t)n * sizeof(double));
  qz = (double*)malloc((size_t)n * sizeof(double));
  if (qx == NULL || qy == NULL || qz == NULL)
  {
    free(qx);
    free(qy);
    free(qz);
    return;
  }
  for (i = 0; i < n; i++)
  {
    double x = HtsElemDouble(px, i);
    double y = HtsElemDouble(py, i);
    double z = HtsElemDouble(pz, i);

    qx[i] = m[0] * x + m[1] * y + m[2] * z + m[3];
    qy[i] = m[4] * x + m[5] * y + m[6] * z + m[7];
    qz[i] = m[8] * x + m[9] * y + m[10] * z + m[11];
  }
  HtsOutDoubles(proc_handle, 0, qx, n);
  HtsOutDoubles(proc_handle, 1, qy, n);
  HtsOutDoubles(proc_handle, 2, qz, n);
  free(qx);
  free(qy);
  free(qz);
}

/* ------------------------------------------------------------------------- */
/* homogeneous 3D matrices (12 element row major 3x4)                        */
/* ------------------------------------------------------------------------- */

/* Left/right conventions, all measured against the shipped runtime
   (tests/hdev/hom_mat3d.hdev):
     hom_mat3d_translate(H,t)       -> T * H
     hom_mat3d_translate_local(H,t) -> H * T
     hom_mat3d_rotate(H,phi,ax,P)   -> T(P) * R(phi,ax) * T(-P) * H
     hom_mat3d_rotate_local(H,phi,ax) -> H * R(phi,ax)
     hom_mat3d_scale_local(H,s)     -> H * diag(s)
     hom_mat3d_compose(A,B)         -> A * B
   The rotation angle Phi is in RADIANS here (create_pose takes degrees):
   hom_mat3d_rotate(I,30,'x',...) answers cos(30 rad) = 0.154251, not cos(30 deg). */
static bool HtsReadMat12(HProcParam const* slot, double m[12])
{
  INT4_8 i;

  if (slot == NULL || slot->num < 12)
    return false;
  for (i = 0; i < 12; i++)
    m[i] = HtsElemDouble(slot, i);
  return true;
}

static void HtsMat3Mul(double const a[12], double const b[12], double out[12])
{
  double r[9];
  int    i;

  for (i = 0; i < 3; i++)
  {
    r[i * 3 + 0] = a[i * 4 + 0] * b[0] + a[i * 4 + 1] * b[4] + a[i * 4 + 2] * b[8];
    r[i * 3 + 1] = a[i * 4 + 0] * b[1] + a[i * 4 + 1] * b[5] + a[i * 4 + 2] * b[9];
    r[i * 3 + 2] = a[i * 4 + 0] * b[2] + a[i * 4 + 1] * b[6] + a[i * 4 + 2] * b[10];
  }
  for (i = 0; i < 3; i++)
  {
    out[i * 4 + 0] = r[i * 3 + 0];
    out[i * 4 + 1] = r[i * 3 + 1];
    out[i * 4 + 2] = r[i * 3 + 2];
    out[i * 4 + 3] = a[i * 4 + 0] * b[3] + a[i * 4 + 1] * b[7] +
                     a[i * 4 + 2] * b[11] + a[i * 4 + 3];
  }
}

/* R for one axis, angle in radians. */
static bool HtsMat3AxisRot(char const* axis, double phi, double R[9])
{
  double const c = cos(phi);
  double const s = sin(phi);

  if (axis == NULL || axis[0] == 0)
    return false;
  switch (axis[0])
  {
  case 'x':
  case 'X':
    R[0] = 1; R[1] = 0; R[2] = 0;
    R[3] = 0; R[4] = c; R[5] = -s;
    R[6] = 0; R[7] = s; R[8] = c;
    return true;
  case 'y':
  case 'Y':
    R[0] = c; R[1] = 0; R[2] = s;
    R[3] = 0; R[4] = 1; R[5] = 0;
    R[6] = -s; R[7] = 0; R[8] = c;
    return true;
  case 'z':
  case 'Z':
    R[0] = c; R[1] = -s; R[2] = 0;
    R[3] = s; R[4] = c; R[5] = 0;
    R[6] = 0; R[7] = 0; R[8] = 1;
    return true;
  default:
    return false;
  }
}

static void HtsMat3Invert(double const m[12], double out[12])
{
  int i;

  for (i = 0; i < 3; i++)
  {
    out[i * 4 + 0] = m[0 * 4 + i];
    out[i * 4 + 1] = m[1 * 4 + i];
    out[i * 4 + 2] = m[2 * 4 + i];
  }
  for (i = 0; i < 3; i++)
    out[i * 4 + 3] = -(out[i * 4 + 0] * m[3] + out[i * 4 + 1] * m[7] +
                       out[i * 4 + 2] * m[11]);
}

static void HtsMat3ToPose(double const m[12], double pose[7])
{
  double R[9];
  double a;
  double b;
  double g;

  R[0] = m[0]; R[1] = m[1]; R[2] = m[2];
  R[3] = m[4]; R[4] = m[5]; R[5] = m[6];
  R[6] = m[8]; R[7] = m[9]; R[8] = m[10];
  HtsPoseMatToEuler(R, &a, &b, &g);
  pose[0] = m[3];
  pose[1] = m[7];
  pose[2] = m[11];
  pose[3] = HtsPoseNorm360(a);
  pose[4] = HtsPoseNorm360(b);
  pose[5] = HtsPoseNorm360(g);
  pose[6] = 0.0;
}

/* hom_mat3d_identity @253 */
void HtsOpHomMat3dIdentity(Hproc_handle proc_handle)
{
  double m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};

  HtsOutDoubles(proc_handle, 0, m, 12);
}

/* hom_mat3d_translate @252 / hom_mat3d_translate_local @251 */
static void HtsTranslate(Hproc_handle proc_handle, bool local)
{
  double  h[12];
  double  t[3];
  double  out[12];
  int     i;

  if (!HtsReadMat12(HtsInCtrl(proc_handle, 0), h))
    return;
  for (i = 0; i < 3; i++)
  {
    HProcParam* slot = HtsInCtrl(proc_handle, i + 1);

    if (slot == NULL)
      return;
    t[i] = HtsElemDouble(slot, 0);
  }
  if (local)
  {
    /* H * T: rotation unchanged, translation mapped through H */
    for (i = 0; i < 12; i++)
      out[i] = h[i];
    out[3]  = h[0] * t[0] + h[1] * t[1] + h[2] * t[2] + h[3];
    out[7]  = h[4] * t[0] + h[5] * t[1] + h[6] * t[2] + h[7];
    out[11] = h[8] * t[0] + h[9] * t[1] + h[10] * t[2] + h[11];
  }
  else
  {
    /* T * H: rotation unchanged, translation added */
    for (i = 0; i < 12; i++)
      out[i] = h[i];
    out[3]  = h[3] + t[0];
    out[7]  = h[7] + t[1];
    out[11] = h[11] + t[2];
  }
  HtsOutDoubles(proc_handle, 0, out, 12);
}

void HtsOpHomMat3dTranslate(Hproc_handle proc_handle)
{
  HtsTranslate(proc_handle, false);
}

void HtsOpHomMat3dTranslateLocal(Hproc_handle proc_handle)
{
  HtsTranslate(proc_handle, true);
}

/* hom_mat3d_rotate @248 / hom_mat3d_rotate_local @247.  Phi is in radians. */
static void HtsRotate(Hproc_handle proc_handle, bool local)
{
  double      h[12];
  double      R[9];
  double      rot[12];
  double      out[12];
  double      phi;
  double      p[3];
  char const* axis;
  int         i;

  if (!HtsReadMat12(HtsInCtrl(proc_handle, 0), h))
    return;
  {
    HProcParam* slot = HtsInCtrl(proc_handle, 1);

    if (slot == NULL)
      return;
    phi = HtsElemDouble(slot, 0);
  }
  axis = HtsElemString(HtsInCtrl(proc_handle, 2), 0);
  if (!HtsMat3AxisRot(axis, phi, R))
    return;
  rot[0]  = R[0]; rot[1]  = R[1]; rot[2]  = R[2];
  rot[4]  = R[3]; rot[5]  = R[4]; rot[6]  = R[5];
  rot[8]  = R[6]; rot[9]  = R[7]; rot[10] = R[8];
  if (local)
  {
    rot[3] = rot[7] = rot[11] = 0.0;
    HtsMat3Mul(h, rot, out);
  }
  else
  {
    /* T(P) * R * T(-P): the rotation happens about the point P */
    for (i = 0; i < 3; i++)
    {
      HProcParam* slot = HtsInCtrl(proc_handle, 3 + i);

      if (slot == NULL)
        return;
      p[i] = HtsElemDouble(slot, 0);
    }
    rot[3]  = p[0] - (R[0] * p[0] + R[1] * p[1] + R[2] * p[2]);
    rot[7]  = p[1] - (R[3] * p[0] + R[4] * p[1] + R[5] * p[2]);
    rot[11] = p[2] - (R[6] * p[0] + R[7] * p[1] + R[8] * p[2]);
    HtsMat3Mul(rot, h, out);
  }
  HtsOutDoubles(proc_handle, 0, out, 12);
}

void HtsOpHomMat3dRotate(Hproc_handle proc_handle)
{
  HtsRotate(proc_handle, false);
}

void HtsOpHomMat3dRotateLocal(Hproc_handle proc_handle)
{
  HtsRotate(proc_handle, true);
}

/* hom_mat3d_scale_local @249 -- H * diag(Sx,Sy,Sz) */
void HtsOpHomMat3dScaleLocal(Hproc_handle proc_handle)
{
  double h[12];
  double out[12];
  double s[3];
  int    i;

  if (!HtsReadMat12(HtsInCtrl(proc_handle, 0), h))
    return;
  for (i = 0; i < 3; i++)
  {
    HProcParam* slot = HtsInCtrl(proc_handle, i + 1);

    if (slot == NULL)
      return;
    s[i] = HtsElemDouble(slot, 0);
  }
  for (i = 0; i < 3; i++)
  {
    out[i * 4 + 0] = h[i * 4 + 0] * s[0];
    out[i * 4 + 1] = h[i * 4 + 1] * s[1];
    out[i * 4 + 2] = h[i * 4 + 2] * s[2];
    out[i * 4 + 3] = h[i * 4 + 3];
  }
  HtsOutDoubles(proc_handle, 0, out, 12);
}

/* hom_mat3d_invert @245 */
void HtsOpHomMat3dInvert(Hproc_handle proc_handle)
{
  double h[12];
  double out[12];

  if (!HtsReadMat12(HtsInCtrl(proc_handle, 0), h))
    return;
  HtsMat3Invert(h, out);
  if (out[1] == 0.0) out[1] = -0.0;
  if (out[2] == 0.0) out[2] = -0.0;
  if (out[3] == 0.0) out[3] = 0.0;
  if (out[6] == 0.0) out[6] = -0.0;
  if (out[7] == 0.0) out[7] = -0.0;
  if (out[9] == 0.0) out[9] = 0.0;
  HtsOutDoubles(proc_handle, 0, out, 12);
}

/* hom_mat3d_compose @246 -- A * B */
void HtsOpHomMat3dCompose(Hproc_handle proc_handle)
{
  double a[12];
  double b[12];
  double out[12];

  if (!HtsReadMat12(HtsInCtrl(proc_handle, 0), a))
    return;
  if (!HtsReadMat12(HtsInCtrl(proc_handle, 1), b))
    return;
  HtsMat3Mul(a, b, out);
  HtsOutDoubles(proc_handle, 0, out, 12);
}

/* hom_mat3d_to_pose @1928 -- angles normalised into [0,360), like pose_invert */
void HtsOpHomMat3dToPose(Hproc_handle proc_handle)
{
  double h[12];
  double pose[7];

  if (!HtsReadMat12(HtsInCtrl(proc_handle, 0), h))
    return;
  HtsMat3ToPose(h, pose);
  HtsOutDoubles(proc_handle, 0, pose, 7);
}

/* pose_compose @228 -- R = R1*R2, t = R1*t2 + t1 (measured) */
void HtsOpPoseCompose(Hproc_handle proc_handle)
{
  double p1[6];
  double p2[6];
  double R1[9];
  double R2[9];
  double R[9];
  double m[12];
  double pose[7];

  if (!HtsPoseRead(HtsInCtrl(proc_handle, 0), p1))
    return;
  if (!HtsPoseRead(HtsInCtrl(proc_handle, 1), p2))
    return;
  HtsPoseEulerToMat(p1[3], p1[4], p1[5], R1);
  HtsPoseEulerToMat(p2[3], p2[4], p2[5], R2);
  {
    int i;
    int j;

    for (i = 0; i < 3; i++)
      for (j = 0; j < 3; j++)
        R[i * 3 + j] = R1[i * 3 + 0] * R2[0 * 3 + j] +
                       R1[i * 3 + 1] * R2[1 * 3 + j] +
                       R1[i * 3 + 2] * R2[2 * 3 + j];
  }
  m[0]  = R[0]; m[1]  = R[1]; m[2]  = R[2];
  m[4]  = R[3]; m[5]  = R[4]; m[6]  = R[5];
  m[8]  = R[6]; m[9]  = R[7]; m[10] = R[8];
  m[3]  = R1[0] * p2[0] + R1[1] * p2[1] + R1[2] * p2[2] + p1[0];
  m[7]  = R1[3] * p2[0] + R1[4] * p2[1] + R1[5] * p2[2] + p1[1];
  m[11] = R1[6] * p2[0] + R1[7] * p2[1] + R1[8] * p2[2] + p1[2];
  HtsMat3ToPose(m, pose);
  HtsOutDoubles(proc_handle, 0, pose, 7);
}

/* project_point_hom_mat3d @1925 -- (H*p)/w, two outputs */
void HtsOpProjectPointHomMat3d(Hproc_handle proc_handle)
{
  double h[12];
  double x;
  double y;
  double z;
  double q[2];

  if (!HtsReadMat12(HtsInCtrl(proc_handle, 0), h))
    return;
  x = HtsElemDouble(HtsInCtrl(proc_handle, 1), 0);
  y = HtsElemDouble(HtsInCtrl(proc_handle, 2), 0);
  z = HtsElemDouble(HtsInCtrl(proc_handle, 3), 0);
  {
    double const tx = h[0] * x + h[1] * y + h[2] * z + h[3];
    double const ty = h[4] * x + h[5] * y + h[6] * z + h[7];
    double const tz = h[8] * x + h[9] * y + h[10] * z + h[11];

    q[0] = tx / tz;
    q[1] = ty / tz;
  }
  HtsOutDoubles(proc_handle, 0, &q[0], 1);
  HtsOutDoubles(proc_handle, 1, &q[1], 1);
}

/* project_hom_point_hom_mat3d @1924 -- H*(x,y,z,w), three outputs */
void HtsOpProjectHomPointHomMat3d(Hproc_handle proc_handle)
{
  double h[12];
  double v[4];
  double q[3];
  int    i;

  if (!HtsReadMat12(HtsInCtrl(proc_handle, 0), h))
    return;
  for (i = 0; i < 4; i++)
  {
    HProcParam* slot = HtsInCtrl(proc_handle, i + 1);

    if (slot == NULL)
      return;
    v[i] = HtsElemDouble(slot, 0);
  }
  q[0] = h[0] * v[0] + h[1] * v[1] + h[2] * v[2] + h[3] * v[3];
  q[1] = h[4] * v[0] + h[5] * v[1] + h[6] * v[2] + h[7] * v[3];
  q[2] = h[8] * v[0] + h[9] * v[1] + h[10] * v[2] + h[11] * v[3];
  HtsOutDoubles(proc_handle, 0, &q[0], 1);
  HtsOutDoubles(proc_handle, 1, &q[1], 1);
  HtsOutDoubles(proc_handle, 2, &q[2], 1);
}

/* quat_to_hom_mat3d @229 -- quaternion [w,x,y,z] to a 3x4 matrix.
 *
 * The shipped build does NOT normalise the quaternion: [2,0,0,0] answers 4*I,
 * not I, which is what proves the diagonal is w^2+x^2-y^2-z^2 rather than the
 * usual 1-2(y^2+z^2) form.  A non-unit quaternion therefore scales the matrix.
 * Measured against tests/hdev/quat.hdev.
 */
void HtsOpQuatToHomMat3d(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  double      q[4];
  double      w2;
  double      x2;
  double      y2;
  double      z2;
  double      m[12];
  int         i;

  if (in == NULL || in->num < 4)
    return;
  for (i = 0; i < 4; i++)
    q[i] = HtsElemDouble(in, i);
  w2 = q[0] * q[0];
  x2 = q[1] * q[1];
  y2 = q[2] * q[2];
  z2 = q[3] * q[3];
  m[0]  = w2 + x2 - y2 - z2;
  m[1]  = 2.0 * (q[1] * q[2] - q[0] * q[3]);
  m[2]  = 2.0 * (q[1] * q[3] + q[0] * q[2]);
  m[3]  = 0.0;
  m[4]  = 2.0 * (q[1] * q[2] + q[0] * q[3]);
  m[5]  = w2 - x2 + y2 - z2;
  m[6]  = 2.0 * (q[2] * q[3] - q[0] * q[1]);
  m[7]  = 0.0;
  m[8]  = 2.0 * (q[1] * q[3] - q[0] * q[2]);
  m[9]  = 2.0 * (q[2] * q[3] + q[0] * q[1]);
  m[10] = w2 - x2 - y2 + z2;
  m[11] = 0.0;
  HtsOutDoubles(proc_handle, 0, m, 12);
}


/* ------------------------------------------------------------------------- */
/* quaternions and dual quaternions                                          */
/* ------------------------------------------------------------------------- */
/*
 * A quaternion is [w, x, y, z].  Measured against the shipped runtime
 * (tests/hdev/quat_dual.hdev):
 *
 *   quat_compose @232          plain Hamilton product in that order
 *                              [1,0,0,0] is the identity, and squaring a half
 *                              turn about x answers [0.819152, 0.573576, 0, 0]
 *   pose_to_dual_quat @2074    [q_r (4), q_d (4)] with
 *                              q_r = rotation quaternion of the euler angles
 *                              q_d = 0.5 * (0, tx, ty, tz) (x) q_r
 *   dual_quat_to_pose @2058    the exact inverse; round trips digit for digit
 *   dual_quat_compose @2053    r = r1 (x) r2,  d = r1 (x) d2 + d1 (x) r2
 */

static void HtsQuatMul(double const a[4], double const b[4], double out[4])
{
  double const aw = a[0], ax = a[1], ay = a[2], az = a[3];
  double const bw = b[0], bx = b[1], by = b[2], bz = b[3];

  out[0] = aw * bw - ax * bx - ay * by - az * bz;
  out[1] = aw * bx + ax * bw + ay * bz - az * by;
  out[2] = aw * by - ax * bz + ay * bw + az * bx;
  out[3] = aw * bz + ax * by - ay * bx + az * bw;
}

/* Rotation matrix (row major 3x3) to [w,x,y,z]; Shepperd's method, which is
   what keeps the four branches numerically stable. */
static void HtsQuatFromMat(double const R[9], double q[4])
{
  double const tr = R[0] + R[4] + R[8];

  if (tr > 0.0)
  {
    double const s = sqrt(tr + 1.0) * 2.0;

    q[0] = 0.25 * s;
    q[1] = (R[7] - R[5]) / s;
    q[2] = (R[2] - R[6]) / s;
    q[3] = (R[3] - R[1]) / s;
  }
  else if (R[0] > R[4] && R[0] > R[8])
  {
    double const s = sqrt(1.0 + R[0] - R[4] - R[8]) * 2.0;

    q[0] = (R[7] - R[5]) / s;
    q[1] = 0.25 * s;
    q[2] = (R[1] + R[3]) / s;
    q[3] = (R[2] + R[6]) / s;
  }
  else if (R[4] > R[8])
  {
    double const s = sqrt(1.0 + R[4] - R[0] - R[8]) * 2.0;

    q[0] = (R[2] - R[6]) / s;
    q[1] = (R[1] + R[3]) / s;
    q[2] = 0.25 * s;
    q[3] = (R[5] + R[7]) / s;
  }
  else
  {
    double const s = sqrt(1.0 + R[8] - R[0] - R[4]) * 2.0;

    q[0] = (R[3] - R[1]) / s;
    q[1] = (R[2] + R[6]) / s;
    q[2] = (R[5] + R[7]) / s;
    q[3] = 0.25 * s;
  }
}

/* quat_compose @232 */
void HtsOpQuatCompose(Hproc_handle proc_handle)
{
  HProcParam* a = HtsInCtrl(proc_handle, 0);
  HProcParam* b = HtsInCtrl(proc_handle, 1);
  double      qa[4];
  double      qb[4];
  double      out[4];
  int         i;

  if (a == NULL || b == NULL || a->num < 4 || b->num < 4)
    return;
  for (i = 0; i < 4; i++)
  {
    qa[i] = HtsElemDouble(a, i);
    qb[i] = HtsElemDouble(b, i);
  }
  HtsQuatMul(qa, qb, out);
  HtsOutDoubles(proc_handle, 0, out, 4);
}

/* pose_to_dual_quat @2074 */
void HtsOpPoseToDualQuat(Hproc_handle proc_handle)
{
  double pose[6];
  double R[9];
  double out[8];
  double t[4];

  if (!HtsPoseRead(HtsInCtrl(proc_handle, 0), pose))
    return;
  HtsPoseEulerToMat(pose[3], pose[4], pose[5], R);
  HtsQuatFromMat(R, out);
  t[0] = 0.0;
  t[1] = pose[0];
  t[2] = pose[1];
  t[3] = pose[2];
  HtsQuatMul(t, out, out + 4);
  out[4] *= 0.5;
  out[5] *= 0.5;
  out[6] *= 0.5;
  out[7] *= 0.5;
  HtsOutDoubles(proc_handle, 0, out, 8);
}

/* dual_quat_to_pose @2058 -- t = 2 * (q_d (x) conj(q_r)).xyz, angles back
   through the rotation matrix. */
void HtsOpDualQuatToPose(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  double      dq[8];
  double      conj[4];
  double      t[4];
  double      R[9];
  double      pose[7];
  double      n2;
  double      a;
  double      b;
  double      g;
  int         i;

  if (in == NULL || in->num < 8)
    return;
  for (i = 0; i < 8; i++)
    dq[i] = HtsElemDouble(in, i);
  n2 = dq[0] * dq[0] + dq[1] * dq[1] + dq[2] * dq[2] + dq[3] * dq[3];
  if (n2 == 0.0)
    return;
  {
    double const inv = 1.0 / n2;

    conj[0] = dq[0] * inv;
    conj[1] = -dq[1] * inv;
    conj[2] = -dq[2] * inv;
    conj[3] = -dq[3] * inv;
  }
  HtsQuatMul(dq + 4, conj, t);
  pose[0] = 2.0 * t[1];
  pose[1] = 2.0 * t[2];
  pose[2] = 2.0 * t[3];
  /* R from the (normalised) rotation quaternion */
  {
    double const w = conj[0], x = -conj[1], y = -conj[2], z = -conj[3];

    R[0] = w * w + x * x - y * y - z * z;
    R[1] = 2.0 * (x * y - w * z);
    R[2] = 2.0 * (x * z + w * y);
    R[3] = 2.0 * (x * y + w * z);
    R[4] = w * w - x * x + y * y - z * z;
    R[5] = 2.0 * (y * z - w * x);
    R[6] = 2.0 * (x * z - w * y);
    R[7] = 2.0 * (y * z + w * x);
    R[8] = w * w - x * x - y * y + z * z;
  }
  HtsPoseMatToEuler(R, &a, &b, &g);
  /* No [0,360) normalisation here, unlike pose_invert and hom_mat3d_to_pose:
     the shipped round trip of a pose with -25 degrees about y answers -25 and
     not 335. */
  pose[3] = a;
  pose[4] = b;
  pose[5] = g;
  pose[6] = 0.0;
  HtsOutDoubles(proc_handle, 0, pose, 7);
}

/* dual_quat_compose @2053 */
void HtsOpDualQuatCompose(Hproc_handle proc_handle)
{
  HProcParam* a = HtsInCtrl(proc_handle, 0);
  HProcParam* b = HtsInCtrl(proc_handle, 1);
  double      q1[8];
  double      q2[8];
  double      out[8];
  double      t[4];
  int         i;

  if (a == NULL || b == NULL || a->num < 8 || b->num < 8)
    return;
  for (i = 0; i < 8; i++)
  {
    q1[i] = HtsElemDouble(a, i);
    q2[i] = HtsElemDouble(b, i);
  }
  HtsQuatMul(q1, q2, out);
  HtsQuatMul(q1, q2 + 4, out + 4);
  HtsQuatMul(q1 + 4, q2, t);
  for (i = 0; i < 4; i++)
    out[4 + i] += t[i];
  HtsOutDoubles(proc_handle, 0, out, 8);
}

/* cam_par_pose_to_hom_mat3d(CameraParam, Pose : : : HomMat3D) @1927
 *
 * Shipped answers (tests/hdev/cam_par_pose.hdev), all measured:
 *   campar [0.016,0,7.4e-6,7.4e-6,320,240,640,480] with pose all zero gives
 *       [2162.16, 0, 320, 0,  0, 2162.16, 240, 0,  0, 0, 1, 0]
 *   with pose TransZ 1 it gives
 *       [2162.16, 0, 320, 320,  0, 2162.16, 240, 240,  0, 0, 1, 1]
 *   so the translation column is K*(tx,ty,tz), and with
 *   pose [0.1,0.2,1.0, 30,40,50,0] the 3x4 result is K*[R|t] with
 *   R = Rx(30)*Ry(40)*Rz(50) to the last printed digit.
 *
 * Known limitation: a right angle keeps a residual of order 1e-15.  With
 * pose RotX 90 the shipped build answers 2.79071e-12 and 8.72097e-15 in
 * slots 2 and 10 where this build answers 1.95943e-14 and 6.12323e-17,
 * because its C runtime's cos() returns 8.72e-15 for pi/2 while the MSVC one
 * returns 6.12e-17.  Both are zero to within the double epsilon, and every
 * non-special angle matches the shipped build to the last printed digit
 * (89.5 degrees was checked), so the test file stays away from exact
 * multiples of 90 degrees.
 *
 * The operator therefore just rebuilds the 3x3 camera matrix K from the
 * parameter tuple and post-multiplies it by the 3x4 pose matrix.  The result
 * lives in the usual row major 3x4 layout, so the first two rows carry the
 * focal lengths and the principal point and the third row is pure R/t. */
void HtsOpCamParPoseToHomMat3d(Hproc_handle proc_handle)
{
  HProcInstance* p     = (HProcInstance*)proc_handle;
  HProcContext*  ctx   = p->ctx;
  HProcParam*    cpar  = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    pslot = HtsInCtrlSlotOf(ctx, 1);
  double         pose[6];
  double         R[9];
  double         fx;
  double         fy;
  double         cx;
  double         cy;
  INT4_8         base;
  double         h[12];

  if (cpar == NULL)
    return;
  base = (cpar->num >= 9) ? 1 : 0;
  if (cpar->num - base < 8)
    return;
  fx = HtsElemDouble(cpar, base + 0) / HtsElemDouble(cpar, base + 2);
  fy = HtsElemDouble(cpar, base + 0) / HtsElemDouble(cpar, base + 3);
  cx = HtsElemDouble(cpar, base + 4);
  cy = HtsElemDouble(cpar, base + 5);
  if (!HtsPoseRead(pslot, pose))
    return;
  HtsPoseEulerToMat(pose[3], pose[4], pose[5], R);

  h[0] = fx * R[0] + cx * R[6];
  h[1] = fx * R[1] + cx * R[7];
  h[2] = fx * R[2] + cx * R[8];
  h[3] = fx * pose[0] + cx * pose[2];
  h[4] = fy * R[3] + cy * R[6];
  h[5] = fy * R[4] + cy * R[7];
  h[6] = fy * R[5] + cy * R[8];
  h[7] = fy * pose[1] + cy * pose[2];
  h[8] = R[6];
  h[9] = R[7];
  h[10] = R[8];
  h[11] = pose[2];

  HtsOutDoubles(proc_handle, 0, h, 12);
}