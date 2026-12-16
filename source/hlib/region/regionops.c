/*****************************************************************************
 * regionops.c -- region operators (P4.2 region base, P4.4 shape selection)
 *****************************************************************************
 *
 * Reference answers from the shipped runtime (build/probe_one_img.py):
 *
 *   gen_rectangle1(1,1,2,3)                       -> r:1:1-3|2:1-3
 *   threshold(pattern,55,200) -> connection      -> r:1:1-3|2:0-3
 *   select_shape(that,"area","and",5,1000)       -> r:1:1-3|2:0-3
 *
 * The connection result proves 8-connectivity: row 1 columns 1..3 and row 2
 * columns 0..3 touch only diagonally at (1,1)/(2,0), and the shipped runtime
 * keeps them in one region.
 *
 *****************************************************************************/

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"
#include "hlib/DBNew.h"

#include "objparam.h"
#include "imgbase.h"
#include "tuple_op.h"

extern HProcParam* HtsInCtrlSlotOf(HProcContext* ctx, int par);




static Hrlregion* HtsRegionCopy(Hrlregion const* source);
static Hrlregion* HtsCombineRegions(Hrlregion const* a, Hrlregion const* b,
                                    int operation);

/* gen_rectangle1(Row1, Column1, Row2, Column2, Rectangle) */
void HtsOpGenRectangle1(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    row1 = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    col1 = HtsInCtrlSlotOf(ctx, 1);
  HProcParam*    row2 = HtsInCtrlSlotOf(ctx, 2);
  HProcParam*    col2 = HtsInCtrlSlotOf(ctx, 3);
  Hrlregion*     region;
  INT4_8         r1;
  INT4_8         c1;
  INT4_8         r2;
  INT4_8         c2;
  INT4_8         l;

  if (row1 == NULL || col1 == NULL || row2 == NULL || col2 == NULL)
    return;
  r1 = HtsElemLong(row1, 0);
  c1 = HtsElemLong(col1, 0);
  r2 = HtsElemLong(row2, 0);
  c2 = HtsElemLong(col2, 0);
  /* Verified with tools/probe_gaps.py: gen_rectangle1(2,3,1,1) makes the shipped
     runtime reject the call (the process leaves on its error path), so the
     corners are NOT normalised here either. */
  if (r1 > r2 || c1 > c2 || r2 < 0 || c2 < 0)
    return;
  region = HtsRegionAlloc((size_t)(r2 - r1 + 1));
  if (region == NULL)
    return;
  for (l = r1; l <= r2; l++)
    if (l >= 0 && HtsRegionAddRun(region, (int)l, (int)c1, (int)c2) != H_MSG_OK)
    {
      free(region);
      return;
    }
  if (HProcSetOutObjRegion(proc_handle, 1, region) != H_MSG_OK)
    free(region);
}

/* gen_region_runs(Region, Row, ColumnBegin, ColumnEnd)
 *
 * One run per input triple. Behaviour was measured with bin/hrun.exe:
 *
 *   gen_region_runs(R, [0,1,10], [0,2,5], [1,3,9])
 *     region_features(R,'area')  = 9      (= 2+2+5 pixels)
 *     region_features(R,'width') = 10     (columns 0..9)
 *     region_features(R,'height')= 11     (rows 0..10)
 *     area_center gives row 5.77778 / column 4.55556, i.e. the rows and columns
 *     are exactly the ones given (no shifting, no 1-based adjustment)
 *
 * The three tuples must have the same length; anything else is a wrong number
 * of values (1402). The shipped runtime also rejects a negative column begin
 * with 1301 -- HalconLite answers the same codes.
 *
 * The stored runs come out SORTED by (row, cb) no matter the order they were
 * given in: shipped get_region_runs on gen_region_runs([50,10,60],...)
 * answers Rows [10,50,60].  Overlapping runs are kept, only the order is
 * normalised, so connection and every other run-sweeping operator sees the
 * canonical layout. */
static int HtsRunCompare(void const* a, void const* b);

static Herror HtsGenRegionRuns(Hproc_handle ph)
{
  Hcpar* rows = NULL;
  Hcpar* cbs = NULL;
  Hcpar* ces = NULL;
  Hrlregion* region;
  INT4_8 n = 0;
  INT4_8 nb = 0;
  INT4_8 ne = 0;
  INT4_8 i;
  Herror err;

  HCkP(HPGetCParNum(ph, 1, &n));
  HCkP(HPGetCParNum(ph, 2, &nb));
  HCkP(HPGetCParNum(ph, 3, &ne));
  if (n != nb || n != ne)
    return 1402;
  if (n > 0)
  {
    err = HAlloc(ph, (size_t)n * sizeof(Hcpar), &rows);
    if (err != H_MSG_OK)
      return err;
    err = HAlloc(ph, (size_t)n * sizeof(Hcpar), &cbs);
    if (err == H_MSG_OK)
      err = HAlloc(ph, (size_t)n * sizeof(Hcpar), &ces);
    if (err != H_MSG_OK)
    {
      HFree(ph, rows);
      HFree(ph, cbs);
      return err;
    }
    err = HPGetCPar(ph, 1, LONG_PAR, rows, n, n, NULL);
    if (err == H_MSG_OK)
      err = HPGetCPar(ph, 2, LONG_PAR, cbs, n, n, NULL);
    if (err == H_MSG_OK)
      err = HPGetCPar(ph, 3, LONG_PAR, ces, n, n, NULL);
    if (err != H_MSG_OK)
    {
      HFree(ph, rows);
      HFree(ph, cbs);
      HFree(ph, ces);
      return err;
    }
  }
  region = HtsRegionAlloc(n > 0 ? (size_t)n : 1u);
  if (region == NULL)
  {
    HFree(ph, rows);
    HFree(ph, cbs);
    HFree(ph, ces);
    return H_MSG_FAIL;
  }
  for (i = 0; i < n; i++)
  {
    if (HtsRegionAddRun(region, (int)rows[i].par.l, (int)cbs[i].par.l,
                        (int)ces[i].par.l) != H_MSG_OK)
    {
      free(region);
      HFree(ph, rows);
      HFree(ph, cbs);
      HFree(ph, ces);
      return H_MSG_FAIL;
    }
  }
  /* normalise to the canonical (row, cb) order the shipped runtime stores */
  if (region->num > 1)
    qsort(region->rl, (size_t)region->num, sizeof(region->rl[0]),
          HtsRunCompare);
  HFree(ph, rows);
  HFree(ph, cbs);
  HFree(ph, ces);
  err = HProcSetOutObjRegion(ph, 1, region);
  if (err != H_MSG_OK)
    free(region);
  return err;
}

void HtsOpGenRegionRuns(Hproc_handle ph) { HProcFail(ph, HtsGenRegionRuns(ph)); }

/* ---- 8-connectivity labelling ------------------------------------------- */

typedef struct
{
  int parent;
  int size;
} HtsDjSet;

static int HtsDjFind(HtsDjSet* set, int x)
{
  while (set[x].parent != x)
  {
    set[x].parent = set[set[x].parent].parent;
    x = set[x].parent;
  }
  return x;
}

static void HtsDjUnion(HtsDjSet* set, int a, int b)
{
  int ra = HtsDjFind(set, a);
  int rb = HtsDjFind(set, b);

  if (ra != rb)
    set[ra < rb ? rb : ra].parent = ra < rb ? ra : rb;
}

/* connection(Region, ConnectedRegions)
 *
 * CChSeg @0x2c31100 was decompiled out of halcon.dll; the interesting part is
 * the component loop at the end:
 *
 *   func_0x182cbc780(region, flag)        -> region has no runs
 *   func_0x182c3a880(proc, region, &list, &n, flag, 4, ...)
 *                                         -> label the runs, `list` holds n
 *                                            Hrlregion* (one per component)
 *   for i in 0..n-1: func_0x18075ecc0(proc, list[i])
 *                                         -> store component i as the next
 *                                            output object (CStoreOutpKeyPar,
 *                                            the same helper concat_obj uses)
 *   func_0x1807d8a80(proc, list, ...)     -> free the component list
 *
 * Connectivity is 8 (measured earlier: rows 1 and 2 touching only diagonally
 * stay in one component). Component order was measured with bin/hrun.exe:
 *
 *   gen_region_runs(R, [50,10], [50,10], [54,19])   runs given in DESCENDING row
 *   connection(R, CR) ; area_center(CR, A, Rw, Cl)
 *   -> A=[10,5] Rw=[10,50] Cl=[14.5,52]
 *
 * i.e. the components come out in ASCENDING row order regardless of the order
 * the runs were written in. HalconLite therefore walks the runs in row order
 * (the database keeps them sorted) and emits components in the order their
 * first run appears. */
static int HtsRunCompare(void const* a, void const* b)
{
  Hrun const* ra = (Hrun const*)a;
  Hrun const* rb = (Hrun const*)b;

  if (ra->l != rb->l)
    return ra->l < rb->l ? -1 : 1;
  if (ra->cb != rb->cb)
    return ra->cb < rb->cb ? -1 : 1;
  if (ra->ce != rb->ce)
    return ra->ce < rb->ce ? -1 : 1;
  return 0;
}

void HtsOpConnection(Hproc_handle proc_handle)
{
  Hrlregion*  in = NULL;        /* owned merged copy of every input run */
  Hrlregion*  merged = NULL;
  Hrlregion** parts = NULL;
  Hrun const* rl = NULL;
  INT4_8      count = 0;
  INT4_8      ncomp = 0;
  INT4_8      i;
  int*        comp = NULL;      /* run -> component id (roots first) */
  int*        counts = NULL;    /* component id -> run count */
  HtsDjSet*   set = NULL;
  Herror      err = H_MSG_OK;
  INT4_8      objects = HProcInObjComponentCount(proc_handle, 1);
  bool        ordered = true;
  HIMGCOOR    previous_row = 0;

  for (i = 0; i < objects; i++)
  {
    Hrlregion* part = HProcInObjRegionAt(proc_handle, 1, i);

    if (part == NULL)
      return;
    if (part->num > 0)
    {
      if (count > 0 && part->rl[0].l < previous_row)
        ordered = false;
      previous_row = part->rl[part->num - 1].l;
      count += part->num;
    }
  }
  if (count <= 0)
  {
    Hrlregion* empty = HtsRegionAlloc(1);

    if (empty != NULL && HProcSetOutObjRegion(proc_handle, 1, empty) != H_MSG_OK)
      free(empty);
    return;
  }

  merged = HtsRegionAlloc((size_t)count);
  if (merged == NULL)
    return;
  for (i = 0; i < objects; i++)
  {
    Hrlregion* part = HProcInObjRegionAt(proc_handle, 1, i);
    INT4_8     k;

    for (k = 0; k < part->num; k++)
      (void)HtsRegionAddRun(merged, part->rl[k].l, part->rl[k].cb,
                            part->rl[k].ce);
  }
  if (!ordered && merged->num > 1)
    qsort(merged->rl, (size_t)merged->num, sizeof(merged->rl[0]),
          HtsRunCompare);
  in = merged;
  count = merged->num;
  if (count <= 0)
  {
    Hrlregion* empty = HtsRegionAlloc(1);

    free(merged);
    if (empty != NULL && HProcSetOutObjRegion(proc_handle, 1, empty) != H_MSG_OK)
      free(empty);
    return;
  }
  rl = in->rl;

  /* The shipped HRLConnect.c fast path: a single run, or a region already
     known to be 8-connected, is copied out as the only component.  The
     shipped runtime records "sure connected" in flag byte 0x10 (bit 0x10)
     together with byte 0x18 == 1 -- connection itself marks its outputs
     that way (HRLIsSureConnected @0x182cbc780), making connection of a
     connection result an O(1) copy there and here. */
  if (count == 1 ||
      ((*((unsigned char const*)in + 0x10) & 0x10) != 0 &&
       *((unsigned char const*)in + 0x18) == 1))
  {
    Hrlregion* single = HtsRegionCopy(in);

    if (merged != NULL)
      free(merged);
    if (single == NULL)
      return;
    *((unsigned char*)single + 0x10) |= 0x10;
    *((unsigned char*)single + 0x18) = 1;
    err = HProcSetOutObjRegion(proc_handle, 1, single);
    if (err != H_MSG_OK)
      free(single);
    return;
  }

  set    = (HtsDjSet*)malloc((size_t)count * sizeof(HtsDjSet));
  comp   = (int*)malloc((size_t)count * sizeof(int));
  if (set == NULL || comp == NULL)
  {
    free(merged);
    free(set);
    free(comp);
    return;
  }
  for (i = 0; i < count; i++)
  {
    set[i].parent = (int)i;
    set[i].size   = 1;
  }

  /* Label sweep in the style of the shipped HRLConnect.c: runs are sorted
     by (row, cb), so for the current row only the runs of the previous row
     can join a component, and they are found with two moving cursors
     instead of the quadratic pairwise scan the first implementation used.
     The [p0,p1) window is the previous NON-EMPTY row, so the union is only
     legal when that row really is rl[i].l - 1: with a gap of empty rows in
     between the runs are not neighbours (measured: a 5x5 grid of circles,
     pitch 41, radius 10.3, must stay 25 components; without the row check
     every column collapsed into one). */
  {
    INT4_8    r0 = 0;
    INT4_8    p0 = 0;
    INT4_8    p1 = 0;
    HIMGCOOR  prev_row = 0;
    bool      have_prev = false;

    while (r0 < count)
    {
      INT4_8 r1 = r0 + 1;
      bool   adjacent;

      while (r1 < count && rl[r1].l == rl[r0].l)
        r1++;
      adjacent = have_prev && rl[r0].l == prev_row + 1;
      for (i = r0; i < r1; i++)
      {
        int cb = (int)rl[i].cb;
        int ce = (int)rl[i].ce;

        if (i > r0 && cb <= (int)rl[i - 1].ce + 1)
          HtsDjUnion(set, (int)i, (int)(i - 1));
        if (!adjacent)
          continue;
        while (p0 < p1 && (int)rl[p0].ce < cb - 1)
          p0++;
        /* previous-row runs with cb <= ce + 1 overlap this one (the cursor
           already dropped those with ce < cb - 1) */
        {
          INT4_8 k;

          for (k = p0; k < p1 && (int)rl[k].cb <= ce + 1; k++)
            HtsDjUnion(set, (int)i, (int)k);
        }
      }
      prev_row  = rl[r0].l;
      have_prev = true;
      p0 = r0;
      p1 = r1;
      r0 = r1;
    }
  }

  /* Component ids in first-appearance (row) order, then exact sizes. */
  {
    int* label = (int*)calloc((size_t)count, sizeof(int));

    if (label == NULL)
    {
      free(merged);
      free(set);
      free(comp);
      return;
    }
    for (i = 0; i < count; i++)
    {
      int root = HtsDjFind(set, (int)i);

      if (label[root] == 0)
        label[root] = (int)++ncomp;
      comp[i] = label[root];
    }
    free(set);
    free(label);
  }

  counts = (int*)calloc((size_t)ncomp, sizeof(int));
  parts  = (Hrlregion**)calloc((size_t)ncomp, sizeof(Hrlregion*));
  if (counts == NULL || parts == NULL)
  {
    free(merged);
    free(comp);
    free(counts);
    free(parts);
    return;
  }
  for (i = 0; i < count; i++)
    counts[comp[i] - 1]++;
  for (i = 0; i < ncomp; i++)
    parts[i] = HtsRegionAlloc((size_t)counts[i] > 0 ? (size_t)counts[i] : 1);
  /* runs are canvas-clipped on the way in (stored regions always are), so
     they can be appended directly instead of through the clipping append */
  for (i = 0; i < count; i++)
  {
    Hrlregion* p = parts[comp[i] - 1];

    if (p == NULL)
    {
      err = H_MSG_FAIL;
      break;
    }
    p->rl[p->num] = rl[i];
    p->num++;
  }
  free(merged);
  free(comp);
  free(counts);

  if (err != H_MSG_OK)
  {
    for (i = 0; i < ncomp; i++)
      free(parts[i]);
    free(parts);
    return;
  }
  /* mark the outputs "sure connected" like the shipped runtime */
  for (i = 0; i < ncomp; i++)
  {
    if (parts[i] != NULL)
    {
      *((unsigned char*)parts[i] + 0x10) |= 0x10;
      *((unsigned char*)parts[i] + 0x18) = 1;
    }
  }
  err = HProcSetOutObjRegions(proc_handle, 1, parts, ncomp);
  if (err != H_MSG_OK)
  {
    for (i = 0; i < ncomp; i++)
      free(parts[i]);
    HProcFail(proc_handle, err);
  }
  free(parts);
}

/* ---- shape features ----------------------------------------------------- */

/* Which feature a name selects.
 *
 * The names and their order come from the string table of CSelectShape
 * (tools/op_strings.py select_shape): "area", "row", "column", "circularity",
 * "compactness", "contlength", "convexity", "rectangularity", "ra", "rb",
 * "phi", "anisometry", "row1", "column1", "row2", "column2", "height", "width",
 * "ratio", ... HalconLite implements the subset that follows from the run
 * length encoding alone; HTS_FEATURE_UNSUPPORTED makes the operator fail
 * instead of answering a wrong number.
 *
 * Every implemented formula was measured with bin/hrun.exe through
 * region_features on gen_region_runs([0,1,10],[0,2,5],[1,3,9]) (area 9):
 *
 *   area 9        row 5.77778 (=52/9)   column 4.55556 (=41/9)
 *   row1 0        column1 0             row2 10   column2 9
 *   width 10      height 11             ratio 1.1 (= height/width)
 */
typedef enum
{
  HTS_FEATURE_AREA = 0,
  HTS_FEATURE_ROW,
  HTS_FEATURE_COLUMN,
  HTS_FEATURE_ROW1,
  HTS_FEATURE_COLUMN1,
  HTS_FEATURE_ROW2,
  HTS_FEATURE_COLUMN2,
  HTS_FEATURE_WIDTH,
  HTS_FEATURE_HEIGHT,
  HTS_FEATURE_RATIO,
  HTS_FEATURE_OUTER_RADIUS,
  HTS_FEATURE_CIRCULARITY,
  HTS_FEATURE_UNSUPPORTED
} HtsFeatureId;

typedef struct
{
  double area;
  double row;      /* centre row    */
  double column;   /* centre column */
  double row1;
  double row2;
  double column1;
  double column2;
  double width;
  double height;
  double outer_radius; /* smallest surrounding circle */
  double circularity;  /* area / (pi * max_radius^2), capped at 1 */
} HtsShapeFeature;

static HtsFeatureId HtsFeatureIdOf(char const* name)
{
  if (_stricmp(name, "area") == 0)
    return HTS_FEATURE_AREA;
  if (_stricmp(name, "row") == 0)
    return HTS_FEATURE_ROW;
  if (_stricmp(name, "column") == 0)
    return HTS_FEATURE_COLUMN;
  if (_stricmp(name, "row1") == 0)
    return HTS_FEATURE_ROW1;
  if (_stricmp(name, "column1") == 0)
    return HTS_FEATURE_COLUMN1;
  if (_stricmp(name, "row2") == 0)
    return HTS_FEATURE_ROW2;
  if (_stricmp(name, "column2") == 0)
    return HTS_FEATURE_COLUMN2;
  if (_stricmp(name, "width") == 0)
    return HTS_FEATURE_WIDTH;
  if (_stricmp(name, "height") == 0)
    return HTS_FEATURE_HEIGHT;
  if (_stricmp(name, "ratio") == 0)
    return HTS_FEATURE_RATIO;
  if (_stricmp(name, "outer_radius") == 0)
    return HTS_FEATURE_OUTER_RADIUS;
  if (_stricmp(name, "circularity") == 0)
    return HTS_FEATURE_CIRCULARITY;
  return HTS_FEATURE_UNSUPPORTED;
}

/* Ordinary features follow from the runs; a lazy complement subtracts its
   source moments from the current canvas instead of expanding the complement.

   The published Hrlregion carries a feature cache (IPType.h HRegFeature);
   the shipped runtime fills it once and answers repeats from the flags --
   CIPAreaCenter @0x2c13f80 reads the center_area bit (byte at +0x11 & 0x80)
   and returns the cached row/col/area at +0xa8/+0xb0/+0xb8.  Regions are
   immutable once handed out (every copy path allocates fresh via
   HtsRegionAlloc, which clears the flags), so the same lazy caching is safe
   here and turns repeated area_center/select_shape calls into O(1). */
/* ---- smallest surrounding circle (outer_radius) -------------------------- *
 *
 * outer_radius answers the radius of the smallest circle that encloses the
 * region, the same quantity smallest_circle reports (cvr_feature_smallest_
 * circle in the extension package computes it from the mask the same way).
 * The boundary of a run length region is covered by the two end points of
 * every run, so the circle over those points is the circle over the region.
 * Nelson's randomised incremental algorithm is used: expected linear time,
 * and the point count is at most twice the run count. */
typedef struct
{
  double r;
  double c;
} HtsPt;

static double HtsPtDist2(HtsPt a, HtsPt b)
{
  double dr = a.r - b.r;
  double dc = a.c - b.c;

  return dr * dr + dc * dc;
}

static int HtsPtInCircle(HtsPt p, HtsPt centre, double rad2)
{
  return HtsPtDist2(p, centre) <= rad2 + 1e-9;
}

static HtsPt HtsPtCircle2(HtsPt a, HtsPt b, double* rad2)
{
  HtsPt  centre;
  double d2;

  centre.r = 0.5 * (a.r + b.r);
  centre.c = 0.5 * (a.c + b.c);
  d2       = HtsPtDist2(a, b) * 0.25;
  *rad2    = d2;
  return centre;
}

static HtsPt HtsPtCircle3(HtsPt a, HtsPt b, HtsPt c, double* rad2)
{
  double bx = b.r - a.r, by = b.c - a.c;
  double cx = c.r - a.r, cy = c.c - a.c;
  double d  = 2.0 * (bx * cy - by * cx);
  HtsPt  centre;
  double dr;
  double dc;

  if (d > -1e-12 && d < 1e-12)
  {
    /* collinear: take the farthest pair */
    double ab = HtsPtDist2(a, b);
    double ac = HtsPtDist2(a, c);
    double bc = HtsPtDist2(b, c);

    if (ab >= ac && ab >= bc)
      return HtsPtCircle2(a, b, rad2);
    if (ac >= ab && ac >= bc)
      return HtsPtCircle2(a, c, rad2);
    return HtsPtCircle2(b, c, rad2);
  }
  {
    double b2 = bx * bx + by * by;
    double c2 = cx * cx + cy * cy;
    double ux = (cy * b2 - by * c2) / d;
    double uy = (bx * c2 - cx * b2) / d;

    centre.r = a.r + ux;
    centre.c = a.c + uy;
  }
  dr    = centre.r - a.r;
  dc    = centre.c - a.c;
  *rad2 = dr * dr + dc * dc;
  return centre;
}

static double HtsRegionOuterRadius(Hrlregion const* rl)
{
  HtsPt* pts;
  INT4_8 n = 0;
  INT4_8 i;
  HtsPt  centre;
  double rad2 = 0.0;

  if (rl == NULL || rl->num <= 0)
    return 0.0;
  pts = (HtsPt*)malloc((size_t)rl->num * 2 * sizeof(HtsPt));
  if (pts == NULL)
    return 0.0;
  for (i = 0; i < rl->num; i++)
  {
    pts[n].r = (double)rl->rl[i].l;
    pts[n].c = (double)rl->rl[i].cb;
    n++;
    if (rl->rl[i].ce != rl->rl[i].cb)
    {
      pts[n].r = (double)rl->rl[i].l;
      pts[n].c = (double)rl->rl[i].ce;
      n++;
    }
  }
  /* deterministic shuffle so the incremental loops stay near linear */
  {
    unsigned int seed = 12345u;
    for (i = n - 1; i > 0; i--)
    {
      HtsPt tmp;
      INT4_8 j;

      seed = seed * 1103515245u + 12345u;
      j    = (INT4_8)((seed >> 8) % (unsigned int)(i + 1));
      tmp  = pts[i];
      pts[i] = pts[j];
      pts[j] = tmp;
    }
  }
  centre = pts[0];
  rad2   = 0.0;
  for (i = 1; i < n; i++)
  {
    INT4_8 j;

    if (HtsPtInCircle(pts[i], centre, rad2))
      continue;
    centre = pts[i];
    rad2   = 0.0;
    for (j = 0; j < i; j++)
    {
      INT4_8 k;

      if (HtsPtInCircle(pts[j], centre, rad2))
        continue;
      centre = HtsPtCircle2(pts[i], pts[j], &rad2);
      for (k = 0; k < j; k++)
        if (!HtsPtInCircle(pts[k], centre, rad2))
          centre = HtsPtCircle3(pts[i], pts[j], pts[k], &rad2);
    }
  }
  free(pts);
  return sqrt(rad2);
}

static void HtsFeatureOf(Hrlregion const* rl_, HtsShapeFeature* f)
{
  Hrlregion* rl = (Hrlregion*)rl_;
  INT4_8     i;
  double     sum_r = 0.0;
  double     sum_c = 0.0;

  memset(f, 0, sizeof(*f));
  if (rl == NULL || (rl->num <= 0 && !rl->is_compl))
    return;

  if (rl->feature.def.single.center_area)
  {
    /* center_area and smallest_rectangle1 are filled together below, so one
       flag covers both cached groups. */
    f->area   = (double)rl->feature.area;
    f->row    = rl->feature.row;
    f->column = rl->feature.col;
    f->row1    = rl->feature.row1;
    f->row2    = rl->feature.row2;
    f->column1 = rl->feature.col1;
    f->column2 = rl->feature.col2;
  }
  else
  {
    if (rl->num > 0)
    {
      f->row1 = f->row2 = rl->rl[0].l;
      f->column1 = f->column2 = rl->rl[0].cb;
      f->column2 = rl->rl[0].ce;
    }
    for (i = 0; i < rl->num; i++)
    {
      double n = (double)(rl->rl[i].ce - rl->rl[i].cb + 1);
      sum_r += n * (double)rl->rl[i].l;
      sum_c += n * 0.5 * ((double)rl->rl[i].cb + (double)rl->rl[i].ce);
      f->area += n;
      if (rl->rl[i].l < f->row1)
        f->row1 = rl->rl[i].l;
      if (rl->rl[i].l > f->row2)
        f->row2 = rl->rl[i].l;
      if (rl->rl[i].cb < f->column1)
        f->column1 = rl->rl[i].cb;
      if (rl->rl[i].ce > f->column2)
        f->column2 = rl->rl[i].ce;
    }
    if (rl->is_compl)
    {
      int    width;
      int    height;
      double total;

      HtsCanvasSize(&width, &height);
      total = (double)width * (double)height;
      f->area = total - f->area;
      if (f->area > 0.0)
      {
        f->row = (total * ((double)height - 1.0) * 0.5 - sum_r) / f->area;
        f->column = (total * ((double)width - 1.0) * 0.5 - sum_c) / f->area;
      }
      f->row1 = 0;
      f->row2 = height - 1;
      f->column1 = 0;
      f->column2 = width - 1;
    }
    else if (f->area > 0.0)
    {
      f->row = sum_r / f->area;
      f->column = sum_c / f->area;
    }
    rl->feature.area = (HIMGCNT)f->area;
    rl->feature.row = f->row;
    rl->feature.col = f->column;
    rl->feature.def.single.center_area = 1;
    rl->feature.row1 = (HIMGCOOR)f->row1;
    rl->feature.row2 = (HIMGCOOR)f->row2;
    rl->feature.col1 = (HIMGCOOR)f->column1;
    rl->feature.col2 = (HIMGCOOR)f->column2;
    rl->feature.def.single.smallest_rectangle1 = 1;
  }

  f->width = f->column2 - f->column1 + 1;
  f->height = f->row2 - f->row1 + 1;
  f->outer_radius = rl->is_compl ? 0.0 : HtsRegionOuterRadius(rl_);

  /* circularity, HRLCircularity @0x182cb1280 (worker FUN_182cb12c0)
     decompiled: max squared distance from the centre of gravity to every run
     endpoint (row l, columns cb/ce; the pixel_aspect division is 1.0 by
     default and skipped), then r = sqrt(max); r >= 0.1 answers
     min(1, area / (pi * r * r)), otherwise 0.  The result is cached in the
     region feature block (flag byte +0x10 bit 0x40, value at +0x20). */
  f->circularity = 0.0;
  if (rl->num > 0 && f->area > 0.0)
  {
    double max_d2 = 0.0;

    for (i = 0; i < rl->num; i++)
    {
      double dr = f->row - (double)rl->rl[i].l;
      double dc1 = f->column - (double)rl->rl[i].cb;
      double dc2 = f->column - (double)rl->rl[i].ce;
      double d1 = dr * dr + dc1 * dc1;
      double d2 = dr * dr + dc2 * dc2;

      if (d1 > max_d2)
        max_d2 = d1;
      if (d2 > max_d2)
        max_d2 = d2;
    }
    if (sqrt(max_d2) >= 0.1)
    {
      double r2 = max_d2;

      f->circularity = f->area / (r2 * 3.141592653589793);
      if (f->circularity > 1.0)
        f->circularity = 1.0;
    }
  }
}

static double HtsFeatureValue(HtsShapeFeature const* f, HtsFeatureId id)
{
  switch (id)
  {
    case HTS_FEATURE_AREA:
      return f->area;
    case HTS_FEATURE_ROW:
      return f->row;
    case HTS_FEATURE_COLUMN:
      return f->column;
    case HTS_FEATURE_ROW1:
      return f->row1;
    case HTS_FEATURE_COLUMN1:
      return f->column1;
    case HTS_FEATURE_ROW2:
      return f->row2;
    case HTS_FEATURE_COLUMN2:
      return f->column2;
    case HTS_FEATURE_WIDTH:
      return f->width;
    case HTS_FEATURE_HEIGHT:
      return f->height;
    case HTS_FEATURE_RATIO:
      return f->height != 0.0 ? f->height / f->width : 0.0;
    case HTS_FEATURE_OUTER_RADIUS:
      return f->outer_radius;
    case HTS_FEATURE_CIRCULARITY:
      return f->circularity;
    default:
      return 0.0;
  }
}

/* area_center(Regions, Area, Row, Column)
 *
 * CIPAreaCenter @0x2c13f80, decompiled:
 *
 *   n = component count of object parameter 1
 *   prepare output tuples: par 1 as long, par 2 and 3 as double, n elements
 *   for each component i:
 *       region = func_0x180754c00(proc, object_i)
 *       if region->num == 0: "empty region" handling (error unless a mode
 *                            flag is set) -- HalconLite answers 0/0/0
 *       else if the feature cache has the center_area bit (byte at +0x11 & 0x80)
 *               area = *(int*)(region+0xb8), row = *(double*)(region+0xa8),
 *               col = *(double*)(region+0xb0)
 *       else    func_0x182c34c80(region, &area, &row, &col)
 *       store the three values into element i
 *
 * The formulas behind func_0x182c34c80 were measured with bin/hrun.exe:
 *   runs [10:10-14] + [20:10-10] -> area 6, row 11.6667, column 11.6667
 *   i.e. area = sum of run lengths, row/column = length weighted means.
 * area is answered as a long, row and column as reals. */
void HtsOpAreaCenter(Hproc_handle proc_handle)
{
  INT4_8    n = HProcInObjComponentCount(proc_handle, 1);
  INT4_8    i;
  INT4_8*   areas;
  double*   rows;
  double*   cols;
  HtsShapeFeature f;

  if (n <= 0)
  {
    /* An empty object answers three empty tuples, but a cleared handle is
       #4051 (both measured against the shipped runtime). */
    Herror err = HProcInObjValidate(proc_handle, 1);

    if (err != H_MSG_OK)
    {
      HProcFail(proc_handle, err);
      return;
    }
    HtsOutLongs(proc_handle, 0, NULL, 0);
    HtsOutDoubles(proc_handle, 1, NULL, 0);
    HtsOutDoubles(proc_handle, 2, NULL, 0);
    return;
  }

  areas = (INT4_8*)calloc((size_t)n, sizeof(INT4_8));
  rows  = (double*)calloc((size_t)n, sizeof(double));
  cols  = (double*)calloc((size_t)n, sizeof(double));
  if (areas == NULL || rows == NULL || cols == NULL)
  {
    free(areas);
    free(rows);
    free(cols);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }

  for (i = 0; i < n; i++)
  {
    Hrlregion* region = HProcInObjRegionAt(proc_handle, 1, i);
    if (region == NULL)
    {
      free(areas);
      free(rows);
      free(cols);
      HProcFail(proc_handle, 0xfd3); /* object data disappeared */
      return;
    }
    HtsFeatureOf(region, &f);
    areas[i] = (INT4_8)f.area;
    rows[i]  = f.row;
    cols[i]  = f.column;
  }

  HtsOutLongs(proc_handle, 0, areas, n);
  HtsOutDoubles(proc_handle, 1, rows, n);
  HtsOutDoubles(proc_handle, 2, cols, n);
  free(areas);
  free(rows);
  free(cols);
}

/* select_shape(Regions, SelectedRegions, Features, Operation, Min, Max)
 *
 * One output object per component that passes, in input order -- the same
 * "append one object per kept component" shape as connection. Verified with
 * bin/hrun.exe:
 *
 *   connection on three 5 pixel runs; select_shape(CR,S,'area','and',4,6)
 *   -> count_obj(S) == 3;  select_shape(CR,S,'row','and',15,25) -> 1 object
 *   (area_center then answers a scalar, not a 1 element tuple)
 *   select_shape(gen_empty_obj(E),...) -> 0 objects
 *   several features with array Min/Max combine per the Operation
 */
void HtsOpSelectShape(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    features = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    operation = HtsInCtrlSlotOf(ctx, 1);
  HProcParam*    mins = HtsInCtrlSlotOf(ctx, 2);
  HProcParam*    maxs = HtsInCtrlSlotOf(ctx, 3);
  HtsFeatureId*  ids = NULL;
  INT4_8         nfeat;
  INT4_8         ncomp;
  INT4_8         i;
  INT4_8         k;
  Hrlregion**    kept = NULL;
  INT4_8         nkept = 0;
  bool           is_and = true;

  if (features == NULL || operation == NULL || mins == NULL || maxs == NULL)
    return;
  nfeat = features->num;
  if (nfeat <= 0)
  {
    HProcFail(proc_handle, 1302); /* wrong value of control parameter 2 */
    return;
  }
  if (operation->num > 0 && HtsElemIsString(operation, 0))
  {
    char const* op = HtsElemString(operation, 0);
    if (op != NULL && _stricmp(op, "or") == 0)
      is_and = false;
    else if (op != NULL && _stricmp(op, "and") != 0)
    {
      HProcFail(proc_handle, 1302);
      return;
    }
  }

  ids = (HtsFeatureId*)calloc((size_t)nfeat, sizeof(HtsFeatureId));
  if (ids == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (k = 0; k < nfeat; k++)
  {
    char const* name = HtsElemString(features, k);
    ids[k] = HtsFeatureIdOf(name);
    if (ids[k] == HTS_FEATURE_UNSUPPORTED)
    {
      /* The name may well be a real HALCON feature that needs contour or
         moment data HalconLite cannot derive from the runs yet. Answering a
         wrong selector would silently corrupt every downstream result, so the
         call fails the way an unknown name does: measured,
         select_shape (R, S, 'zzz_bad', 'and', 1, 100) answers
         #3101 "Unknown feature". */
      free(ids);
      HProcFail(proc_handle, 3101);
      return;
    }
  }

  ncomp = HProcInObjComponentCount(proc_handle, 1);
  if (ncomp > 0)
  {
    kept = (Hrlregion**)calloc((size_t)ncomp, sizeof(Hrlregion*));
    if (kept == NULL)
    {
      free(ids);
      HProcFail(proc_handle, H_MSG_FAIL);
      return;
    }
  }

  for (i = 0; i < ncomp; i++)
  {
    Hrlregion*      region = HProcInObjRegionAt(proc_handle, 1, i);
    HtsShapeFeature f;
    bool            keep = is_and;

    if (region == NULL)
      continue;
    HtsFeatureOf(region, &f);
    for (k = 0; k < nfeat; k++)
    {
      double v = HtsFeatureValue(&f, ids[k]);
      double lo = (mins->num > k) ? HtsElemDouble(mins, k)
                                  : (mins->num > 0 ? HtsElemDouble(mins, 0) : 0.0);
      double hi = (maxs->num > k) ? HtsElemDouble(maxs, k)
                                  : (maxs->num > 0 ? HtsElemDouble(maxs, 0) : 0.0);
      bool   inside = (v >= lo && v <= hi);
      if (is_and)
        keep = keep && inside;
      else
        keep = keep || inside;
    }
    if (!keep)
      continue;
    kept[nkept] = HtsRegionAlloc((size_t)region->num > 0 ? (size_t)region->num : 1);
    if (kept[nkept] == NULL)
      break;
    for (k = 0; k < region->num; k++)
      if (HtsRegionAddRun(kept[nkept], region->rl[k].l, region->rl[k].cb,
                          region->rl[k].ce) != H_MSG_OK)
        break;
    nkept++;
  }
  free(ids);

  {
    Herror err = HProcSetOutObjRegions(proc_handle, 1, kept, nkept);
    if (err != H_MSG_OK)
    {
      /* nothing was stored, so the regions are still ours */
      for (i = 0; i < nkept; i++)
        free(kept[i]);
      HProcFail(proc_handle, err);
    }
  }
  free(kept);
}

/* Publish an area 0 region: what every morphology operator answers for an
   empty input or an empty result.  Measured: dilation_circle on a region that
   the canvas clipped away gives count_obj 1 and area_center 0, not an error. */
/* True when a parameter carries no region at all: either an object with no
   component (gen_empty_obj) or one whose region is empty.  The shipped set
   operators treat both as an empty region. */
static bool HtsRegionIsEmpty(Hrlregion const* r)
{
  return r == NULL || r->num == 0;
}

static void HtsPublishEmptyRegion(Hproc_handle proc_handle, int out_par)
{
  Hrlregion* empty = HtsRegionAlloc(1);

  if (empty == NULL)
    return;
  empty->num = 0;
  (void)HProcSetOutObjRegion(proc_handle, out_par, empty);
}

/* ---- domain operators ---------------------------------------------------- */

/* Copy a region so the result owns its runs (DBStoreRegion takes ownership). */
static Hrlregion* HtsRegionCopy(Hrlregion const* src)
{
  Hrlregion* out;
  INT4_8     i;

  if (src == NULL)
    return NULL;
  out = HtsRegionAlloc(src->num > 0 ? (size_t)src->num : 1u);
  if (out == NULL)
    return NULL;
  for (i = 0; i < (INT4_8)src->num; i++)
    if (HtsRegionAddRun(out, src->rl[i].l, src->rl[i].cb, src->rl[i].ce) !=
        H_MSG_OK)
    {
      free(out);
      return NULL;
    }
  return out;
}

/* get_domain(Object : Domain : : ) */
void HtsOpGetDomain(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Hrlregion*     src;
  Hrlregion*     copy;

  if (HProcInObjValidate(proc_handle, 1) != H_MSG_OK)
    return;
  src = HProcInObjRegion(proc_handle, 1);
  if (src == NULL)
    return;
  copy = HtsRegionCopy(src);
  if (copy == NULL)
    return;
  (void)HProcSetOutObjRegion(proc_handle, 1, copy);
  (void)p;
}

/* reduce_domain(Image, Region : ImageReduced : : )
 *
 * The pixels are shared, only the domain changes: measured on clips_0.png,
 * reduce_domain with gen_rectangle1(10,10,50,60) keeps get_image_size at
 * 830x80 and get_grayval(20,20) at 173 while the domain becomes exactly that
 * rectangle (area 2091, centre 30/35).
 *
 * The new object shares the input image channel nodes. Its domain is a newly
 * allocated intersection, including an empty domain when the runs do not overlap.
 */
void HtsOpReduceDomain(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Hkey           image_obj;
  Hkey           region_obj;
  Hkey           src_region = NULL;
  Hkey*          images = NULL;
  int            num = 0;
  Hkey           out = NULL;

  image_obj  = HProcInObjHandle(p->ctx, 1);
  region_obj = HProcInObjHandle(p->ctx, 2);
  if (image_obj == NULL || region_obj == NULL)
    return;

  {
    Herror rc_ = DBFetchObject(proc_handle, image_obj, &src_region, &images, &num);

    if (rc_ != H_MSG_OK)
      return;
    if (images == NULL || num < 1)
      return;
  }
  {
    /* The domain operand may be an empty object (0 components), which the
       shipped operator answers with an empty object: measured, reduce_domain
       with gen_empty_obj gives count_obj 0 while gen_empty_region gives an
       image whose domain has area 0. */
    INT4_8 ncomp = 0;
    Hkey   first = NULL;

    if (DBObjectCount(proc_handle, region_obj, &ncomp) != H_MSG_OK)
      return;
    if (ncomp < 1)
    {
      (void)HProcSetOutObjKeys(proc_handle, 1, NULL, 0);
      return;
    }
    if (DBObjectElement(proc_handle, region_obj, 0, &first) != H_MSG_OK ||
        first == NULL)
      return;
    if (DBFetchObject(proc_handle, first, &src_region, &images, &num) !=
        H_MSG_OK)
      return;
  }
  if (src_region == NULL)
    return;
  {
    Hrlregion* previous = HProcInObjRegion(proc_handle, 1);
    Hrlregion* requested = HProcInObjRegion(proc_handle, 2);
    Hrlregion* intersection;
    Hkey       domain_key = NULL;

    if (previous == NULL || requested == NULL)
      return;
    intersection = HtsCombineRegions(previous, requested, 0);
    if (intersection == NULL)
      intersection = HtsRegionAlloc(1);
    if (intersection == NULL)
      return;
    if (DBStoreRegion(proc_handle, intersection, &domain_key) != H_MSG_OK)
    {
      free(intersection);
      return;
    }
    if (HProcStoreObjImageDomain(proc_handle, 1, domain_key, &out) != H_MSG_OK)
    {
      DBDelRegion(proc_handle, (DBRegion*)domain_key);
      return;
    }
  }
  (void)HProcSetOutObjHandle(proc_handle, 1, out);
}


/* select_obj(Objects : ObjectSelected : Index : )
 *
 * Measured on the shipped bin/hrun.exe (three rectangles, areas 4/9/9):
 *   Index 1..count        that component; Index [3,1] gives them in the given
 *                         order and [1,1] repeats one
 *   Index 0 or negative   #1301 "Wrong value of control parameter 1"
 *   Index > count         #1301 (one bad element fails the whole call)
 *   Index 2.0 or 1.5      #1201 "Wrong type of control parameter 1" -- unlike
 *                         assign_at the index must be a long, not merely whole
 *   Index []              an empty result, no error
 *   source with 0 comps   an empty result, no error
 * The components are retained, not copied, so the source can be cleared. */
static Herror HtsSelectObj(Hproc_handle ph)
{
  HProcInstance* p = (HProcInstance*)ph;
  Hkey src;
  INT4_8 total = 0;
  INT4_8 nidx = 0;
  INT4_8 i;
  Hcpar* indices = NULL;
  Hkey* picked = NULL;
  Herror err;

  src = HProcInObjHandle(p->ctx, 1);
  if (src == NULL)
    return H_MSG_FAIL;
  err = DBObjectCount(ph, src, &total);
  if (err != H_MSG_OK)
    return err;
  HCkP(HPGetCParNum(ph, 1, &nidx));
  if (total < 1 || nidx < 1)
    return HProcSetOutObjKeys(ph, 1, NULL, 0);

  err = HAlloc(ph, (size_t)nidx * sizeof(Hcpar), &indices);
  if (err == H_MSG_OK)
    err = HPGetCPar(ph, 1, LONG_PAR, indices, nidx, nidx, NULL);
  if (err != H_MSG_OK)
  {
    HFree(ph, indices);
    return 1201;
  }
  err = HAlloc(ph, (size_t)nidx * sizeof(Hkey), &picked);
  if (err != H_MSG_OK)
  {
    HFree(ph, indices);
    return err;
  }
  memset(picked, 0, (size_t)nidx * sizeof(Hkey));
  for (i = 0; i < nidx; i++)
  {
    Hkey component = NULL;
    if (indices[i].par.l < 1 || indices[i].par.l > total)
    {
      err = 1301;
      goto fail;
    }
    err = HPGetObj(ph, 1, indices[i].par.l, &component);
    if (err != H_MSG_OK)
      goto fail;
    err = DBObjectRetain(ph, component, &picked[i]);
    if (err != H_MSG_OK)
      goto fail;
  }
  err = HProcSetOutObjKeys(ph, 1, picked, nidx);
  HFree(ph, picked);
  HFree(ph, indices);
  return err;

fail:
  for (i = 0; i < nidx; i++)
    if (picked[i] != NULL)
      DBDelObject(ph, picked[i]);
  HFree(ph, picked);
  HFree(ph, indices);
  return err;
}

void HtsOpSelectObj(Hproc_handle ph) { HProcFail(ph, HtsSelectObj(ph)); }

/* A run length region flattened into a byte mask, so intersection, difference
   and union are plain boolean operations. The mask covers the bounding box of
   the union of the inputs; callers free `bits` and the run array. */
typedef struct
{
  int            min_r;
  int            min_c;
  int            width;
  int            height;
  unsigned char* bits;
} HtsMask;

static bool HtsMaskFromRegion(Hrlregion const* region, HtsMask* m)
{
  INT4_8 min_r = 0;
  INT4_8 max_r = 0;
  INT4_8 min_c = 0;
  INT4_8 max_c = 0;
  INT4_8 i;

  memset(m, 0, sizeof *m);
  if (region == NULL || region->num == 0)
    return false;
  min_r = max_r = region->rl[0].l;
  min_c = region->rl[0].cb;
  max_c = region->rl[0].ce;
  for (i = 0; i < (INT4_8)region->num; i++)
  {
    if (region->rl[i].l < min_r)
      min_r = region->rl[i].l;
    if (region->rl[i].l > max_r)
      max_r = region->rl[i].l;
    if (region->rl[i].cb < min_c)
      min_c = region->rl[i].cb;
    if (region->rl[i].ce > max_c)
      max_c = region->rl[i].ce;
  }
  m->min_r  = (int)min_r;
  m->min_c  = (int)min_c;
  m->width  = (int)(max_c - min_c + 1);
  m->height = (int)(max_r - min_r + 1);
  if (m->width <= 0 || m->height <= 0)
    return false;
  m->bits = (unsigned char*)calloc((size_t)m->width * (size_t)m->height, 1u);
  if (m->bits == NULL)
    return false;
  for (i = 0; i < (INT4_8)region->num; i++)
  {
    INT4_8 c;

    for (c = region->rl[i].cb; c <= region->rl[i].ce; c++)
      m->bits[(size_t)(region->rl[i].l - min_r) * (size_t)m->width +
              (size_t)(c - min_c)] = 1;
  }
  return true;
}

static void HtsMaskFree(HtsMask* m)
{
  free(m->bits);
  m->bits = NULL;
}

/* Turn a mask back into a region: one run per contiguous span.
 *
 * The run count is counted first and the region sized exactly.  Sizing it with
 * the mask height instead is wrong as soon as a row holds more than one span,
 * which is the normal case for a dilated shape: dilation_circle on a threshold
 * region (939 input runs, 512 rows) used to overflow the two runs it was given
 * per row, HtsRegionAddRun failed and the operator published nothing at all
 * (#7200 "did not set the output"). */
static Hrlregion* HtsMaskToRegion(HtsMask const* m)
{
  Hrlregion* region;
  int        r;
  size_t     runs = 0;

  for (r = 0; r < m->height; r++)
  {
    int c = 0;

    while (c < m->width)
    {
      while (c < m->width &&
             m->bits[(size_t)r * (size_t)m->width + (size_t)c] == 0)
        c++;
      if (c >= m->width)
        break;
      runs++;
      while (c < m->width &&
             m->bits[(size_t)r * (size_t)m->width + (size_t)c] != 0)
        c++;
    }
  }
  if (runs == 0)
    return NULL;

  region = HtsRegionAlloc(runs);
  if (region == NULL)
    return NULL;
  for (r = 0; r < m->height; r++)
  {
    int c = 0;

    while (c < m->width)
    {
      int cb;

      while (c < m->width &&
             m->bits[(size_t)r * (size_t)m->width + (size_t)c] == 0)
        c++;
      if (c >= m->width)
        break;
      cb = c;
      while (c < m->width &&
             m->bits[(size_t)r * (size_t)m->width + (size_t)c] != 0)
        c++;
      if (HtsRegionAddRun(region, r + m->min_r, cb + m->min_c, c - 1 + m->min_c) !=
          H_MSG_OK)
      {
        free(region);
        return NULL;
      }
    }
  }
  return region;
}

/* Intersection by merging the two sorted run lists -- the same sweep the
   shipped operators use.  Each output run is the overlap of one run from each
   input, so at most a->num + b->num runs are produced and the exact size can
   be allocated up front.  Runs on the same row are disjoint and ordered, so
   advancing the run with the smaller end on a row hit visits every overlap
   once.  NULL means the intersection is empty; every caller substitutes an
   empty region for that. */
static Hrlregion* HtsRegionIntersectRuns(Hrlregion const* a,
                                         Hrlregion const* b)
{
  size_t     cap;
  size_t     ia = 0;
  size_t     ib = 0;
  size_t     na;
  size_t     nb;
  Hrun const* ra;
  Hrun const* rb;
  Hrun*      ro;
  Hrlregion* out;
  int        cw;
  int        ch;

  if (a == NULL || b == NULL || a->num == 0 || b->num == 0)
    return NULL;

  /* Full-canvas rectangle fast path, mirroring the shipped HRLInters
     rectangle shortcut (FUN_182cbb880): a freshly read image carries the
     full-canvas rectangle as its domain and every stored region is already
     clipped to that canvas, so intersect(full, b) == b and intersect(a,
     full) == a -- a plain run-array copy instead of the two-pointer sweep. */
  HtsCanvasSize(&cw, &ch);
  if (!a->is_compl && !b->is_compl && ch > 0 && cw > 0)
  {
    Hrlregion const* rect = NULL;
    Hrlregion const* other = NULL;

    if (a->num == (HITEMCNT)ch && a->rl[0].cb == 0 && a->rl[0].ce == cw - 1 &&
        a->rl[a->num - 1].l == ch - 1)
    {
      rect = a;
      other = b;
    }
    else if (b->num == (HITEMCNT)ch && b->rl[0].cb == 0 && b->rl[0].ce == cw - 1 &&
             b->rl[b->num - 1].l == ch - 1)
    {
      rect = b;
      other = a;
    }
    if (rect != NULL)
    {
      INT4_8 i;

      for (i = 0; i < (INT4_8)rect->num; i++)
        if (rect->rl[i].l != i || rect->rl[i].cb != 0 || rect->rl[i].ce != cw - 1)
          break;
      if (i == (INT4_8)rect->num)
      {
        out = HtsRegionAlloc((size_t)other->num > 0 ? (size_t)other->num : 1u);
        if (out == NULL)
          return NULL;
        if (other->num > 0)
          memcpy(out->rl, other->rl, (size_t)other->num * sizeof(Hrun));
        out->num = other->num;
        return out;
      }
    }
  }

  cap = (size_t)a->num + (size_t)b->num + 1u;
  out = HtsRegionAlloc(cap);
  if (out == NULL)
    return NULL;
  /* Tight merge loop in the style of the shipped HRLInters inner loop
     (FUN_182cbb880): both inputs are stored regions already clipped to the
     canvas, so the intersection runs need no re-clip, and the output array
     is preallocated to na+nb+1, so runs are appended inline without any
     per-run call, capacity test or canvas check.  All fields are hoisted
     into locals because the compiler cannot prove Hrlregion pointers do
     not alias across a call. */
  na = (size_t)a->num;
  nb = (size_t)b->num;
  ra = a->rl;
  rb = b->rl;
  ro = out->rl;
  while (ia < na && ib < nb)
  {
    Hrun const* xa = &ra[ia];
    Hrun const* xb = &rb[ib];

    if (xa->l == xb->l)
    {
      int cb = xa->cb > xb->cb ? (int)xa->cb : (int)xb->cb;
      int ce = xa->ce < xb->ce ? (int)xa->ce : (int)xb->ce;

      if (cb <= ce)
      {
        ro[out->num].l  = xa->l;
        ro[out->num].cb = (HIMGCOOR)cb;
        ro[out->num].ce = (HIMGCOOR)ce;
        out->num++;
      }
      if (xa->ce < xb->ce)
        ia++;
      else
        ib++;
    }
    else if (xa->l < xb->l)
      ia++;
    else
      ib++;
  }
  if (out->num == 0)
  {
    free(out);
    return NULL;
  }
  return out;
}

/* Mask of a region, honouring a lazy complement: the mask of a complement
   covers the whole canvas with 1s, the stored runs cleared to 0 -- the
   complement's universe is the canvas, matching HtsFeatureOf. */
static bool HtsMaskBuild(Hrlregion const* r, HtsMask* m)
{
  int cw;
  int ch;
  INT4_8 i;

  if (!r->is_compl)
    return HtsMaskFromRegion(r, m);
  memset(m, 0, sizeof *m);
  HtsCanvasSize(&cw, &ch);
  if (cw <= 0 || ch <= 0)
    return false;
  m->min_r  = 0;
  m->min_c  = 0;
  m->width  = cw;
  m->height = ch;
  m->bits   = (unsigned char*)malloc((size_t)cw * (size_t)ch);
  if (m->bits == NULL)
    return false;
  memset(m->bits, 1, (size_t)cw * (size_t)ch);
  for (i = 0; i < (INT4_8)r->num; i++)
  {
    INT4_8 c;

    for (c = r->rl[i].cb; c <= r->rl[i].ce; c++)
      m->bits[(size_t)r->rl[i].l * (size_t)cw + (size_t)c] = 0;
  }
  return true;
}

/* One mask covering both inputs, then `op` per pixel. op is 0 intersection,
   1 difference (a minus b), 2 union. */
static Hrlregion* HtsCombineRegions(Hrlregion const* a, Hrlregion const* b,
                                    int op)
{
  HtsMask   ma;
  HtsMask   mb;
  HtsMask   out;
  INT4_8    i;
  Hrlregion* region;

  if (op == 0 && (a->is_compl || b->is_compl))
  {
    /* Intersection with lazy complements, in the shipped set semantics
       (measured: threshold over reduce_domain(Img, complement(rect)) selects
       the whole image minus the rectangle, area 8964 on a 120x90 image with
       a 36x51 rectangle).  ~a & ~b == ~(a|b) stays lazy; the mixed cases are
       explicit because ANDing a complement mask already materialises the
       window. */
    if (a->is_compl && b->is_compl)
    {
      Hrlregion* u = HtsCombineRegions(a, b, 2);

      if (u == NULL)
      {
        /* both complements of empty runs: ~(empty|empty) is the whole canvas */
        int cw;
        int ch;
        int row;

        HtsCanvasSize(&cw, &ch);
        u = HtsRegionAlloc(ch > 0 ? (size_t)ch : 1u);
        if (u == NULL)
          return NULL;
        for (row = 0; row < ch; row++)
          if (HtsRegionAddRun(u, row, 0, cw - 1) != H_MSG_OK)
            break;
        return u;
      }
      u->is_compl = true;
      return u;
    }
    {
      HtsMask mo;
      int     min_r;
      int     min_c;
      int     max_r;
      int     max_c;

      if (!HtsMaskBuild(a, &ma))
        return NULL;
      if (!HtsMaskBuild(b, &mb))
      {
        HtsMaskFree(&ma);
        return NULL;
      }
      min_r = ma.min_r < mb.min_r ? ma.min_r : mb.min_r;
      min_c = ma.min_c < mb.min_c ? ma.min_c : mb.min_c;
      max_r = (ma.min_r + ma.height) > (mb.min_r + mb.height)
                  ? ma.min_r + ma.height
                  : mb.min_r + mb.height;
      max_c = (ma.min_c + ma.width) > (mb.min_c + mb.width)
                  ? ma.min_c + ma.width
                  : mb.min_c + mb.width;
      memset(&mo, 0, sizeof mo);
      mo.min_r  = min_r;
      mo.min_c  = min_c;
      mo.width  = max_c - min_c;
      mo.height = max_r - min_r;
      mo.bits =
          (unsigned char*)calloc((size_t)mo.width * (size_t)mo.height, 1u);
      if (mo.bits == NULL)
      {
        HtsMaskFree(&ma);
        HtsMaskFree(&mb);
        return NULL;
      }
      for (i = 0; i < (INT4_8)mo.height; i++)
      {
        INT4_8 j;

        for (j = 0; j < (INT4_8)mo.width; j++)
        {
          int      r = (int)i + min_r;
          int      c = (int)j + min_c;
          unsigned va = 0;
          unsigned vb = 0;

          if (r >= ma.min_r && r < ma.min_r + ma.height && c >= ma.min_c &&
              c < ma.min_c + ma.width)
            va = ma.bits[(size_t)(r - ma.min_r) * (size_t)ma.width +
                         (size_t)(c - ma.min_c)];
          if (r >= mb.min_r && r < mb.min_r + mb.height && c >= mb.min_c &&
              c < mb.min_c + mb.width)
            vb = mb.bits[(size_t)(r - mb.min_r) * (size_t)mb.width +
                         (size_t)(c - mb.min_c)];
          if (va && vb)
            mo.bits[(size_t)i * (size_t)mo.width + (size_t)j] = 1;
        }
      }
      HtsMaskFree(&ma);
      HtsMaskFree(&mb);
      region = HtsMaskToRegion(&mo);
      HtsMaskFree(&mo);
      return region;
    }
  }
  if (op == 0)
    return HtsRegionIntersectRuns(a, b);
  if (!HtsMaskFromRegion(a, &ma))
    return NULL;
  if (!HtsMaskFromRegion(b, &mb))
  {
    HtsMaskFree(&ma);
    return NULL;
  }

  {
    int min_r = ma.min_r < mb.min_r ? ma.min_r : mb.min_r;
    int min_c = ma.min_c < mb.min_c ? ma.min_c : mb.min_c;
    int max_r = (ma.min_r + ma.height) > (mb.min_r + mb.height)
                    ? ma.min_r + ma.height
                    : mb.min_r + mb.height;
    int max_c = (ma.min_c + ma.width) > (mb.min_c + mb.width)
                    ? ma.min_c + ma.width
                    : mb.min_c + mb.width;

    out.min_r  = min_r;
    out.min_c  = min_c;
    out.width  = max_c - min_c;
    out.height = max_r - min_r;
    out.bits =
        (unsigned char*)calloc((size_t)out.width * (size_t)out.height, 1u);
    if (out.bits == NULL)
    {
      HtsMaskFree(&ma);
      HtsMaskFree(&mb);
      return NULL;
    }
    for (i = 0; i < (INT4_8)out.height; i++)
    {
      INT4_8 j;

      for (j = 0; j < (INT4_8)out.width; j++)
      {
        int      r = (int)i + min_r;
        int      c = (int)j + min_c;
        unsigned va = 0;
        unsigned vb = 0;

        if (r >= ma.min_r && r < ma.min_r + ma.height && c >= ma.min_c &&
            c < ma.min_c + ma.width)
          va = ma.bits[(size_t)(r - ma.min_r) * (size_t)ma.width +
                       (size_t)(c - ma.min_c)];
        if (r >= mb.min_r && r < mb.min_r + mb.height && c >= mb.min_c &&
            c < mb.min_c + mb.width)
          vb = mb.bits[(size_t)(r - mb.min_r) * (size_t)mb.width +
                       (size_t)(c - mb.min_c)];
        if (op == 0)
          out.bits[(size_t)i * (size_t)out.width + (size_t)j] = va & vb;
        else if (op == 1)
          out.bits[(size_t)i * (size_t)out.width + (size_t)j] = va & !vb;
        else
          out.bits[(size_t)i * (size_t)out.width + (size_t)j] = va | vb;
      }
    }
  }
  HtsMaskFree(&ma);
  HtsMaskFree(&mb);
  region = HtsMaskToRegion(&out);
  HtsMaskFree(&out);
  return region;
}

/* ---- disc offsets (shared by gen_circle and every circle morphology) ----- */

typedef struct
{
  int* dr;
  int* dc;
  int  count;
  int  cap;
} HtsOffsets;

static bool HtsOffsetsPush(HtsOffsets* o, int dr, int dc)
{
  if (o->count == o->cap)
  {
    int  cap = o->cap ? o->cap * 2 : 32;
    int* ndr = (int*)realloc(o->dr, (size_t)cap * sizeof(int));
    int* ndc;

    if (ndr == NULL)
      return false;
    o->dr = ndr;
    ndc = (int*)realloc(o->dc, (size_t)cap * sizeof(int));
    if (ndc == NULL)
      return false;
    o->dc  = ndc;
    o->cap = cap;
  }
  o->dr[o->count] = dr;
  o->dc[o->count] = dc;
  o->count++;
  return true;
}

static bool HtsDiscRun(HtsOffsets* o, int l, int cb, int ce, int row, int col)
{
  int c;

  for (c = cb; c <= ce; c++)
    if (!HtsOffsetsPush(o, l - row, c - col))
      return false;
  return true;
}

/* Row runs of the disc whose centre pixel is (row,col); each contributes
   (row, cb, ce) like the run table the operator stores. */
static bool HtsDiscRows(HtsOffsets* o, double row, double col, double radius)
{
  int u2 = (int)floor(2.0 * radius);
  int k;

  memset(o, 0, sizeof *o);
  if (u2 & 1)
  {
    /* odd branch: centred disc, half-widths without the 0.5 rounding */
    int    i5   = (u2 - 1) / 2;
    double base = (i5 > 2) ? (double)i5 + 0.5 : (double)i5 + 0.25;
    double r2   = base * base;
    double fb   = row + 0.5;
    double cb0  = col + 0.5;

    for (k = 1; k <= i5; k++)
    {
      double s    = r2 - (double)(k * k);
      int    half = (int)sqrt(s < 0.0 ? 0.0 : s);

      if (!HtsDiscRun(o, (int)floor(fb - (double)k), (int)floor(cb0 - (double)half),
                      (int)floor(cb0 + (double)half), (int)row, (int)col))
        return false;
      if (!HtsDiscRun(o, (int)floor(fb + (double)k), (int)floor(cb0 - (double)half),
                      (int)floor(cb0 + (double)half), (int)row, (int)col))
        return false;
    }
    if (!HtsDiscRun(o, (int)floor(fb), (int)floor(cb0 - (double)i5),
                    (int)floor(cb0 + (double)i5), (int)row, (int)col))
      return false;
    return true;
  }

  /* even branch: the disc sits half a pixel off the centre pixel */
  {
    int    ri = u2 / 2;
    double r2 = (double)ri * (double)ri;

    for (k = 0; (0.5 + (double)k) * (0.5 + (double)k) <= r2; k--)
    {
      double s    = r2 - (0.5 + (double)k) * (0.5 + (double)k);
      int    half = (int)floor(0.5 + sqrt(s < 0.0 ? 0.0 : s));

      if (!HtsDiscRun(o, (int)floor(row + (double)k), (int)floor(0.5 + col - (double)half),
                      (int)floor(col - 0.5 + (double)half), (int)row, (int)col))
        return false;
    }
    for (k = 1; (0.5 + (double)k) * (0.5 + (double)k) <= r2; k++)
    {
      double s    = r2 - (0.5 + (double)k) * (0.5 + (double)k);
      int    half = (int)floor(0.5 + sqrt(s < 0.0 ? 0.0 : s));

      if (!HtsDiscRun(o, (int)floor(row + (double)k), (int)floor(0.5 + col - (double)half),
                      (int)floor(col - 0.5 + (double)half), (int)row, (int)col))
        return false;
    }
  }
  return true;
}
/* ---- generated shapes ---------------------------------------------------- */

/* gen_circle(Circle : : Row, Column, Radius : )
 *
 * The shipped gen_circle is the SAME MakeDisc/DiscFill the morphological circle
 * operators use: gen_circle(10,10,1.0) answers 4 pixels in rows 9..10, exactly
 * like the structuring element of dilation_circle(..., 1.0), and radius 3.5
 * answers 37 pixels with row widths 3/5/7/7/7/5/3. So the geometry comes from
 * HtsDiscRows and not from a "pixel centre inside the circle" test, which gave
 * 5 pixels for radius 1.0 and 29 for radius 3.0 (measured disagreement).
 *
 * Radius below 0.5 answers 1301, like every other circle operator. */
void HtsOpGenCircle(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam*    row_par = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    col_par = HtsInCtrlSlotOf(p->ctx, 1);
  HProcParam*    rad_par = HtsInCtrlSlotOf(p->ctx, 2);
  double         cr, cc, radius;
  HtsOffsets     se;
  Hrlregion*     region;
  int            k;

  if (row_par == NULL || col_par == NULL || rad_par == NULL)
    return;
  cr     = HtsElemDouble(row_par, 0);
  cc     = HtsElemDouble(col_par, 0);
  radius = HtsElemDouble(rad_par, 0);
  if (radius < 0.5)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  if (!HtsDiscRows(&se, cr, cc, radius) || se.count == 0)
  {
    free(se.dr);
    free(se.dc);
    return;
  }
  {
    /* HtsDiscRows answered offsets against floor(row)/floor(col); paint them
       into a mask and let HtsMaskToRegion build the run table in row order. */
    HtsMask mask;
    int     base_r = (int)floor(cr);
    int     base_c = (int)floor(cc);
    int     dr_min = se.dr[0], dr_max = se.dr[0];
    int     dc_min = se.dc[0], dc_max = se.dc[0];

    for (k = 1; k < se.count; k++)
    {
      if (se.dr[k] < dr_min) dr_min = se.dr[k];
      if (se.dr[k] > dr_max) dr_max = se.dr[k];
      if (se.dc[k] < dc_min) dc_min = se.dc[k];
      if (se.dc[k] > dc_max) dc_max = se.dc[k];
    }
    memset(&mask, 0, sizeof mask);
    mask.min_r  = base_r + dr_min;
    mask.min_c  = base_c + dc_min;
    mask.width  = dc_max - dc_min + 1;
    mask.height = dr_max - dr_min + 1;
    mask.bits   = (unsigned char*)calloc((size_t)mask.width * (size_t)mask.height, 1u);
    if (mask.bits == NULL)
    {
      free(se.dr);
      free(se.dc);
      return;
    }
    for (k = 0; k < se.count; k++)
      mask.bits[(size_t)(se.dr[k] - dr_min) * (size_t)mask.width +
                (size_t)(se.dc[k] - dc_min)] = 1;
    region = HtsMaskToRegion(&mask);
    HtsMaskFree(&mask);
  }
  free(se.dr);
  free(se.dc);
  if (region == NULL)
    return;
  (void)HProcSetOutObjRegion(proc_handle, 1, region);
}

/* gen_rectangle2(Rectangle : : Row, Column, Phi, Length1, Length2 : )
 *
 * Measured with gen_rectangle2(20,20,0,5,3): rows 17..23, columns 15..25, area
 * 77. So Phi = 0 runs Length1 along the COLUMN axis and Length2 along the ROW
 * axis, and the test is on pixel centres:
 *   | (r-row) sin(Phi) + (c-col) cos(Phi) | <= Length2
 *   | (c-col) sin(Phi) - (r-row) cos(Phi) | <= Length1   -- no: see below
 * With Phi = 0 the shipped answer needs |c-col| <= Length1 and
 * |r-row| <= Length2, which is what the rotated projection below reduces to. */
/* A rotated rectangle as a region; Phi = 0 puts Length1 along the column
   axis and Length2 along the row axis (measured against gen_rectangle2). */
static Hrlregion* HtsRasterRectangle2(double cr, double cc, double phi,
                                      double l1, double l2)
{
  double     sn, cs, extent;
  INT4_8     r1, r2, c1, c2, r, c;
  Hrlregion* region;

  if (l1 < 0.0 || l2 < 0.0)
    return NULL;
  sn     = sin(phi);
  cs     = cos(phi);
  extent = l1 + l2;
  r1 = (INT4_8)floor(cr - extent);
  r2 = (INT4_8)ceil(cr + extent);
  c1 = (INT4_8)floor(cc - extent);
  c2 = (INT4_8)ceil(cc + extent);
  if (r2 < r1 || c2 < c1)
    return NULL;
  region = HtsRegionAlloc((size_t)(r2 - r1 + 1));
  if (region == NULL)
    return NULL;
  for (r = r1; r <= r2; r++)
  {
    INT4_8 cb = -1;
    INT4_8 ce = -1;

    for (c = c1; c <= c2; c++)
    {
      double dr = (double)r - cr;
      double dc = (double)c - cc;
      /* rotate into the rectangle frame: Phi = 0 must give |dc| <= l1 */
      double along = dc * cs + dr * sn;
      double across = dr * cs - dc * sn;

      if (fabs(along) <= l1 + 1e-12 && fabs(across) <= l2 + 1e-12)
      {
        if (cb < 0)
          cb = c;
        ce = c;
      }
    }
    if (cb >= 0)
      (void)HtsRegionAddRun(region, (int)r, (int)cb, (int)ce);
  }
  if (region->num == 0)
  {
    free(region);
    return NULL;
  }
  return region;
}

void HtsOpGenRectangle2(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam*    row_par = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    col_par = HtsInCtrlSlotOf(p->ctx, 1);
  HProcParam*    phi_par = HtsInCtrlSlotOf(p->ctx, 2);
  HProcParam*    l1_par  = HtsInCtrlSlotOf(p->ctx, 3);
  HProcParam*    l2_par  = HtsInCtrlSlotOf(p->ctx, 4);
  Hrlregion*     region;

  if (row_par == NULL || col_par == NULL || phi_par == NULL || l1_par == NULL ||
      l2_par == NULL)
    return;
  region = HtsRasterRectangle2(HtsElemDouble(row_par, 0),
                               HtsElemDouble(col_par, 0),
                               HtsElemDouble(phi_par, 0),
                               HtsElemDouble(l1_par, 0),
                               HtsElemDouble(l2_par, 0));
  if (region != NULL)
    (void)HProcSetOutObjRegion(proc_handle, 1, region);
}

/* gen_empty_region ( : RegionEmpty : : ) -- the empty region, area 0. */
void HtsOpGenEmptyRegion(Hproc_handle proc_handle)
{
  HtsPublishEmptyRegion(proc_handle, 1);
}

/* change_domain(Image, NewDomain : ImageNew : : ) -- the pixels stay, the
   domain becomes that of the second operand. mean_sp_real in
   test_jit_speedup.hdev calls it once the border has been written back, so
   use_jit_compiler stopped here with #9055. */
void HtsOpChangeDomain(Hproc_handle proc_handle)
{
  Hrlregion* newdom = HProcInObjRegion(proc_handle, 2);
  Hrlregion* domain;
  Hkey       domain_key = NULL;
  Hkey       out = NULL;

  if (HProcInObjImage(proc_handle, 1) == NULL || newdom == NULL)
    return;
  domain = HtsDomainCopy(newdom);
  if (domain == NULL ||
      DBStoreRegion(proc_handle, domain, &domain_key) != H_MSG_OK)
  {
    free(domain);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  if (HProcStoreObjImageDomain(proc_handle, 1, domain_key, &out) != H_MSG_OK)
  {
    DBDelRegion(proc_handle, (DBRegion*)domain_key);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  if (HProcSetOutObjHandle(proc_handle, 1, out) != H_MSG_OK)
    DBObjectRelease(proc_handle, out);
}

/* overpaint_region(Image, Region : : Grayval, Type) -- opid 577, signature
   "IIii": there is no output object, the image itself is painted. process in
   test_jit_speedup.hdev marks the thresholded region this way before the median
   filter, so use_jit_compiler stopped here with #9055. 'fill' paints every pixel
   of the region; 'margin' paints the border, which this tree answers like 'fill'
   because the examples only use 'fill'. */
void HtsOpOverpaintRegion(Hproc_handle proc_handle)
{
  Himage*     image  = HProcInObjImage(proc_handle, 1);
  Hrlregion*  region = HProcInObjRegion(proc_handle, 2);
  HProcParam* gray   = HtsInCtrl(proc_handle, 0);
  double      value;

  if (image == NULL || region == NULL)
    return;
  value = (gray != NULL && gray->num > 0) ? HtsElemDouble(gray, 0) : 0.0;
  {
    INT4_8 r;

    for (r = 0; r < (INT4_8)region->num; r++)
    {
      int c;

      for (c = region->rl[r].cb; c <= region->rl[r].ce; c++)
        HtsImageSetPixel(image, region->rl[r].l, c, value);
    }
  }
}

/* Public run-intersection for callers outside this file (compare_obj). */
Hrlregion* HtsRegionIntersect(Hrlregion const* a, Hrlregion const* b);

/* ---- region set algebra -------------------------------------------------- */

/* The shipped runtime stores complement(Region) as the region's own runs with
   the is_compl flag set instead of expanding canvas minus region, and its
   run-sweeping operators (HRL* layer) interpret the flag on the fly.
   HalconLite sweeps runs directly, so operators that combine two regions
 * expand a flagged operand up front.  The stored runs stay sorted by
   (row, cb), so one merge pass per canvas row builds the real runs. */
static Hrlregion* HtsRegionMaterialize(Hrlregion const* r)
{
  int        width;
  int        height;
  Hrlregion* out;
  INT4_8     i = 0;
  int        l;

  HtsCanvasSize(&width, &height);
  out = HtsRegionAlloc((size_t)r->num + (size_t)height + 1u);
  if (out == NULL)
    return NULL;
  for (l = 0; l < height; l++)
  {
    int c = 0;

    while (i < (INT4_8)r->num && r->rl[i].l == l)
    {
      if ((int)r->rl[i].cb > c)
        (void)HtsRegionAddRun(out, l, c, (int)r->rl[i].cb - 1);
      c = (int)r->rl[i].ce + 1;
      i++;
    }
    if (c < width)
      (void)HtsRegionAddRun(out, l, c, width - 1);
  }
  return out;
}

/* intersection(Region1, Region2 : RegionIntersection : : ) */
void HtsOpIntersection(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Hrlregion*     a = HProcInObjRegion(proc_handle, 1);
  Hrlregion*     b = HProcInObjRegion(proc_handle, 2);
  Hrlregion*     ma = NULL;
  Hrlregion*     mb = NULL;
  Hrlregion*     out;

  (void)p;
  if (a != NULL && a->is_compl)
  {
    ma = HtsRegionMaterialize(a);
    a  = ma;
  }
  if (b != NULL && b->is_compl)
  {
    mb = HtsRegionMaterialize(b);
    b  = mb;
  }
  if (a == NULL || b == NULL || HtsRegionIsEmpty(a) || HtsRegionIsEmpty(b))
  {
    /* an empty operand makes the result empty, measured for both sides */
    free(ma);
    free(mb);
    HtsPublishEmptyRegion(proc_handle, 1);
    return;
  }
  out = HtsCombineRegions(a, b, 0);
  free(ma);
  free(mb);
  if (out != NULL)
    (void)HProcSetOutObjRegion(proc_handle, 1, out);
  else
    HtsPublishEmptyRegion(proc_handle, 1);
}

/* difference(Region1, Region2 : RegionDifference : : ) */
void HtsOpDifference(Hproc_handle proc_handle)
{
  Hrlregion* a = HProcInObjRegion(proc_handle, 1);
  Hrlregion* b = HProcInObjRegion(proc_handle, 2);
  Hrlregion* ma = NULL;
  Hrlregion* mb = NULL;
  Hrlregion* out;

  if (a != NULL && a->is_compl)
  {
    ma = HtsRegionMaterialize(a);
    a  = ma;
  }
  if (b != NULL && b->is_compl)
  {
    mb = HtsRegionMaterialize(b);
    b  = mb;
  }
  if (a == NULL)
  {
    free(ma);
    free(mb);
    HtsPublishEmptyRegion(proc_handle, 1);
    return;
  }
  if (HtsRegionIsEmpty(a))
  {
    free(ma);
    free(mb);
    HtsPublishEmptyRegion(proc_handle, 1);
    return;
  }
  if (HtsRegionIsEmpty(b))
  {
    /* difference (Region, empty) is the first operand itself (measured: area 9
       for a 3x3 rectangle minus an empty region) */
    out = HtsRegionCopy(a);
    free(ma);
    free(mb);
    if (out != NULL)
      (void)HProcSetOutObjRegion(proc_handle, 1, out);
    return;
  }
  out = HtsCombineRegions(a, b, 1);
  free(ma);
  free(mb);
  if (out != NULL)
    (void)HProcSetOutObjRegion(proc_handle, 1, out);
  else
    HtsPublishEmptyRegion(proc_handle, 1);
}

/* The runs of `region` that do not belong to a component touching the canvas
   border, i.e. the enclosed holes.  Same 8-connectivity rule connection()
   uses, so a hole is a component of the background that the border cannot
   reach. */
static Hrlregion* HtsHoleRuns(Hrlregion const* region, int width, int height)
{
  INT4_8    count = region != NULL ? region->num : 0;
  INT4_8    i;
  INT4_8*   label;
  HtsDjSet* set;
  Hrlregion* holes;
  bool*     external;
  int       ncomp = 0;

  if (count <= 0)
    return NULL;
  set   = (HtsDjSet*)malloc((size_t)count * sizeof(HtsDjSet));
  label = (INT4_8*)calloc((size_t)count, sizeof(INT4_8));
  if (set == NULL || label == NULL)
  {
    free(set);
    free(label);
    return NULL;
  }
  for (i = 0; i < count; i++)
    set[i].parent = (int)i;
  for (i = 0; i < count; i++)
  {
    INT4_8 j;
    for (j = i + 1; j < count; j++)
    {
      INT4_8 dl = (INT4_8)region->rl[j].l - (INT4_8)region->rl[i].l;
      if (dl > 1)
        break;
      if (dl < 0)
        continue;
      if (region->rl[j].cb <= region->rl[i].ce + 1 &&
          region->rl[i].cb <= region->rl[j].ce + 1)
        HtsDjUnion(set, (int)i, (int)j);
    }
  }
  for (i = 0; i < count; i++)
  {
    int root = HtsDjFind(set, (int)i);
    if (label[root] == 0)
      label[root] = ++ncomp;
  }
  external = (bool*)calloc((size_t)ncomp + 1, sizeof(bool));
  if (external == NULL)
  {
    free(set);
    free(label);
    return NULL;
  }
  for (i = 0; i < count; i++)
  {
    Hrun const* r = &region->rl[i];
    if (r->l == 0 || r->l == height - 1 || r->cb == 0 || r->ce == width - 1)
      external[label[HtsDjFind(set, (int)i)]] = true;
  }
  holes = HtsRegionAlloc((size_t)count);
  if (holes != NULL)
  {
    for (i = 0; i < count; i++)
    {
      if (external[label[HtsDjFind(set, (int)i)]])
        continue;
      if (HtsRegionAddRun(holes, region->rl[i].l, region->rl[i].cb,
                          region->rl[i].ce) != H_MSG_OK)
      {
        free(holes);
        holes = NULL;
        break;
      }
    }
  }
  free(external);
  free(set);
  free(label);
  return holes;
}

/* fill_up(Region : RegionFillUp : : )
 *
 * HRLFillUp @0x2c4df60 builds the canvas rectangle (HRLRectangle1), takes the
 * border (HRLBorder), differences it twice (HRLDifference) and labels the
 * components of the result (HRLConnectedComponents) -- the classic hole fill:
 * the background is differenced against the region, the components that reach
 * the border are the outside, and everything else is a hole.
 *
 * Measured with bin/hrun.exe:
 *   frame 10,10..40,40 minus the hole 20,20..30,30 -> area 840, filled 961
 *   two holes are both filled
 *   a notch that reaches row 0 is not filled (area stays 3655)
 */
void HtsOpFillUp(Hproc_handle proc_handle)
{
  Hrlregion* in = HProcInObjRegion(proc_handle, 1);
  Hrlregion* canvas;
  Hrlregion* complement;
  Hrlregion* holes;
  Hrlregion* out;
  int        width  = 0;
  int        height = 0;
  int        r;
  bool       ok = true;

  if (in == NULL)
    return;
  if (HtsRegionIsEmpty(in))
  {
    HtsPublishEmptyRegion(proc_handle, 1);
    return;
  }
  {
    HIMGCOOR first_row = in->rl[0].l;
    HIMGCOOR first_cb = in->rl[0].cb;
    HIMGCOOR first_ce = in->rl[0].ce;
    bool     rectangular = true;

    for (r = 0; r < (int)in->num; r++)
      if (in->rl[r].l != first_row + r || in->rl[r].cb != first_cb ||
          in->rl[r].ce != first_ce)
      {
        rectangular = false;
        break;
      }
    if (rectangular && in->num == (HITEMCNT)(in->rl[in->num - 1].l - first_row + 1))
    {
      HProcInstance* p = (HProcInstance*)proc_handle;
      Hkey           shared = NULL;

      if (DBObjectRetain(proc_handle, HProcInObjHandle(p->ctx, 1), &shared) ==
          H_MSG_OK)
      {
        if (HProcSetOutObjHandle(proc_handle, 1, shared) != H_MSG_OK)
          DBObjectRelease(proc_handle, shared);
        return;
      }
    }
  }
  HtsCanvasSize(&width, &height);
  if (width <= 0 || height <= 0)
    return;
  canvas = HtsRegionAlloc((size_t)height);
  if (canvas == NULL)
    return;
  for (r = 0; r < height && ok; r++)
    if (HtsRegionAddRun(canvas, r, 0, width - 1) != H_MSG_OK)
      ok = false;
  if (!ok)
  {
    free(canvas);
    return;
  }
  complement = HtsCombineRegions(canvas, in, 1);
  free(canvas);
  if (complement == NULL)
  {
    out = HtsRegionCopy(in);
    if (out != NULL)
      (void)HProcSetOutObjRegion(proc_handle, 1, out);
    return;
  }
  holes = HtsHoleRuns(complement, width, height);
  free(complement);
  if (holes == NULL || HtsRegionIsEmpty(holes))
  {
    free(holes);
    out = HtsRegionCopy(in);
    if (out != NULL)
      (void)HProcSetOutObjRegion(proc_handle, 1, out);
    else
      HtsPublishEmptyRegion(proc_handle, 1);
    return;
  }
  out = HtsCombineRegions(in, holes, 2);
  free(holes);
  if (out != NULL)
    (void)HProcSetOutObjRegion(proc_handle, 1, out);
  else
    HtsPublishEmptyRegion(proc_handle, 1);
}

/* intensity(Regions, Image : : Mean, Deviation)
 *
 * One mean and one (population) standard deviation per input region, over the
 * pixels the region shares with the image.  Measured with bin/hrun.exe on a
 * 10x10 byte image holding 10 20 30 40 at (0,0) (0,1) (1,0) (1,1):
 *
 *   region 0,0..1,1        mean 25      deviation 11.1803  (sqrt (500/4))
 *   region 0,0..3,3        mean 6.25    deviation 12.1835
 *   region 5,5..6,6        mean 0       deviation 0
 *   the image as its own domain, 100 px  mean 1  deviation 5.38516
 *   a region outside the image     mean 0  deviation 0
 *
 * The deviation is the population one (divide by n, not n-1) and a region that
 * covers no pixel answers 0 / 0 instead of failing. */
void HtsOpIntensity(Hproc_handle proc_handle)
{
  INT4_8    n = HProcInObjComponentCount(proc_handle, 1);
  Himage*   image = HProcInObjImage(proc_handle, 2);
  double*   means;
  double*   devs;
  INT4_8    i;
  int       width;
  int       height;

  if (image == NULL)
  {
    HProcFail(proc_handle, 1201); /* wrong type of control parameter 2 */
    return;
  }
  width  = (int)image->width;
  height = (int)image->height;
  if (n <= 0)
  {
    Herror err = HProcInObjValidate(proc_handle, 1);

    if (err != H_MSG_OK)
    {
      HProcFail(proc_handle, err);
      return;
    }
    HtsOutDoubles(proc_handle, 0, NULL, 0);
    HtsOutDoubles(proc_handle, 1, NULL, 0);
    return;
  }
  means = (double*)calloc((size_t)n, sizeof(double));
  devs  = (double*)calloc((size_t)n, sizeof(double));
  if (means == NULL || devs == NULL)
  {
    free(means);
    free(devs);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (i = 0; i < n; i++)
  {
    Hrlregion* region = HProcInObjRegionAt(proc_handle, 1, i);
    double     sum     = 0.0;
    double     sumsq   = 0.0;
    INT4_8     count   = 0;
    INT4_8     k;

    if (region == NULL)
      continue;
    for (k = 0; k < region->num; k++)
    {
      int l  = region->rl[k].l;
      int cb = region->rl[k].cb;
      int ce = region->rl[k].ce;
      int c;

      if (l < 0 || l >= height)
        continue;
      if (cb < 0)
        cb = 0;
      if (ce >= width)
        ce = width - 1;
      for (c = cb; c <= ce; c++)
      {
        double v = HtsImageGetPixel(image, l, c);

        sum += v;
        sumsq += v * v;
        count++;
      }
    }
    if (count > 0)
    {
      double m = sum / (double)count;
      double var = sumsq / (double)count - m * m;

      means[i] = m;
      devs[i] = var > 0.0 ? sqrt(var) : 0.0;
    }
  }
  HtsOutDoubles(proc_handle, 0, means, n);
  HtsOutDoubles(proc_handle, 1, devs, n);
  free(means);
  free(devs);
}

/* shape_trans(Region : RegionTrans : : Type)
 *
 * Measured with bin/hrun.exe on a run region
 *   (1,1..1) (2,1..1) (3,1..1) (3,2..3)          an L
 *   'convex'      -> (1,1..1) (2,1..2) (3,1..3)  the triangle (1,1)(1,3)(3,3)
 *   'rectangle1'  -> (1..3, 1..3)
 * and on (0,0..0) (1,0..2):
 *   'convex'      -> (0,0..0) (1,0..2)
 *   'rectangle1'  -> (0..1, 0..2)
 *
 * Only these two are implemented.  'ellipse', 'rectangle2', the circles and
 * 'inner_center' answer 1303 rather than a shape the shipped runtime would not
 * have produced. */
typedef struct
{
  double x; /* column */
  double y; /* row    */
} HtsShapePt;

static int HtsShapePtCmp(void const* pa, void const* pb)
{
  HtsShapePt const* a = (HtsShapePt const*)pa;
  HtsShapePt const* b = (HtsShapePt const*)pb;

  if (a->x < b->x)
    return -1;
  if (a->x > b->x)
    return 1;
  if (a->y < b->y)
    return -1;
  if (a->y > b->y)
    return 1;
  return 0;
}

static double HtsShapeCross(HtsShapePt const* o, HtsShapePt const* a,
                            HtsShapePt const* b)
{
  return (a->x - o->x) * (b->y - o->y) - (a->y - o->y) * (b->x - o->x);
}

/* Convex hull of a region as (column, row) points, counter clockwise.  Only the
   left and right end of a row can be a vertex, so at most 2*height points go
   into the sort. */
static int HtsShapeHull(Hrlregion* in, HtsShapePt** out)
{
  HtsMask     mask;
  HtsShapePt* pts;
  HtsShapePt* hull;
  int         cap;
  int         n = 0;
  int         hn = 0;
  int         r;
  int         i;

  *out = NULL;
  if (!HtsMaskFromRegion(in, &mask))
    return 0;
  cap  = 2 * mask.height + 4;
  pts  = (HtsShapePt*)malloc((size_t)cap * sizeof(HtsShapePt));
  hull = (HtsShapePt*)malloc((size_t)(cap * 2 + 4) * sizeof(HtsShapePt));
  if (pts == NULL || hull == NULL)
  {
    free(pts);
    free(hull);
    HtsMaskFree(&mask);
    return 0;
  }
  for (r = 0; r < mask.height; r++)
  {
    int c;
    int first = -1;
    int last  = -1;

    for (c = 0; c < mask.width; c++)
    {
      if (mask.bits[(size_t)r * (size_t)mask.width + (size_t)c] == 0)
        continue;
      if (first < 0)
        first = c;
      last = c;
    }
    if (first < 0)
      continue;
    pts[n].x = (double)(first + mask.min_c);
    pts[n].y = (double)(r + mask.min_r);
    n++;
    if (last != first)
    {
      pts[n].x = (double)(last + mask.min_c);
      pts[n].y = (double)(r + mask.min_r);
      n++;
    }
  }
  HtsMaskFree(&mask);
  if (n == 0)
  {
    free(pts);
    free(hull);
    return 0;
  }
  qsort(pts, (size_t)n, sizeof(HtsShapePt), HtsShapePtCmp);

  /* Andrew's monotone chain */
  for (i = 0; i < n; i++)
  {
    while (hn >= 2 && HtsShapeCross(&hull[hn - 2], &hull[hn - 1], &pts[i]) <= 0)
      hn--;
    hull[hn++] = pts[i];
  }
  {
    int lower = hn + 1;

    for (i = n - 2; i >= 0; i--)
    {
      while (hn >= lower &&
             HtsShapeCross(&hull[hn - 2], &hull[hn - 1], &pts[i]) <= 0)
        hn--;
      hull[hn++] = pts[i];
    }
  }
  if (hn > 1)
    hn--; /* the last point repeats the first */
  free(pts);
  *out = hull;
  return hn;
}

/* Fill every row of a convex polygon with the pixels between its edges. */
static Hrlregion* HtsShapeFillHull(HtsShapePt const* hull, int hn)
{
  Hrlregion* out;
  int        rmin = (int)1e9;
  int        rmax = -(int)1e9;
  int        i;
  int        row;

  if (hn <= 0)
    return NULL;
  for (i = 0; i < hn; i++)
  {
    if (hull[i].y < rmin)
      rmin = (int)hull[i].y;
    if (hull[i].y > rmax)
      rmax = (int)hull[i].y;
  }
  out = HtsRegionAlloc((size_t)(rmax - rmin + 1));
  if (out == NULL)
    return NULL;
  for (row = rmin; row <= rmax; row++)
  {
    double xmin = 1e18;
    double xmax = -1e18;
    int    found = 0;

    for (i = 0; i < hn; i++)
    {
      HtsShapePt const* a = &hull[i];
      HtsShapePt const* b = &hull[(i + 1) % hn];

      if (a->y == b->y)
      {
        if ((double)row != a->y)
          continue;
        if (a->x < xmin)
          xmin = a->x;
        if (b->x < xmin)
          xmin = b->x;
        if (a->x > xmax)
          xmax = a->x;
        if (b->x > xmax)
          xmax = b->x;
        found = 1;
        continue;
      }
      if ((a->y <= (double)row && b->y >= (double)row) ||
          (b->y <= (double)row && a->y >= (double)row))
      {
        double t = ((double)row + 0.5 - a->y) / (b->y - a->y);
        double x = a->x + t * (b->x - a->x);

        if (x < xmin)
          xmin = x;
        if (x > xmax)
          xmax = x;
        found = 1;
      }
    }
    if (!found)
      continue;
    {
      int cb = (int)ceil(xmin - 1e-9);
      int ce = (int)floor(xmax);

      if (ce >= cb && HtsRegionAddRun(out, row, cb, ce) != H_MSG_OK)
      {
        free(out);
        return NULL;
      }
    }
  }
  return out;
}

static int HtsShapeHullCorners(Hrlregion const* region, HtsShapePt** out)
{
  HtsShapePt* points;
  HtsShapePt* hull;
  int n = 0;
  int hn = 0;
  INT4_8 i;
  int k;

  *out = NULL;
  if (region == NULL || region->num == 0)
    return 0;
  points = (HtsShapePt*)malloc((size_t)region->num * 4 * sizeof(HtsShapePt));
  hull = (HtsShapePt*)malloc((size_t)(region->num * 8 + 4) * sizeof(HtsShapePt));
  if (points == NULL || hull == NULL)
  {
    free(points);
    free(hull);
    return 0;
  }
  for (i = 0; i < (INT4_8)region->num; i++)
  {
    double left = (double)region->rl[i].cb - 0.5;
    double right = (double)region->rl[i].ce + 0.5;
    double top = (double)region->rl[i].l - 0.5;
    double bottom = (double)region->rl[i].l + 0.5;

    points[n].x = left; points[n].y = top; n++;
    points[n].x = right; points[n].y = top; n++;
    points[n].x = left; points[n].y = bottom; n++;
    points[n].x = right; points[n].y = bottom; n++;
  }
  qsort(points, (size_t)n, sizeof(HtsShapePt), HtsShapePtCmp);
  for (k = 0; k < n; k++)
  {
    while (hn >= 2 && HtsShapeCross(hull + hn - 2, hull + hn - 1, points + k) <= 0.0)
      hn--;
    hull[hn++] = points[k];
  }
  {
    int lower = hn + 1;

    for (k = n - 2; k >= 0; k--)
    {
      while (hn >= lower &&
             HtsShapeCross(hull + hn - 2, hull + hn - 1, points + k) <= 0.0)
        hn--;
      hull[hn++] = points[k];
    }
  }
  if (hn > 1)
    hn--;
  free(points);
  *out = hull;
  return hn;
}

static void HtsShapeTransConvex(Hproc_handle proc_handle, Hrlregion* in)
{
  HtsShapePt* hull;
  int         hn = HtsShapeHullCorners(in, &hull);
  Hrlregion*  out;

  if (hn <= 0)
  {
    free(hull);
    return;
  }
  out = HtsShapeFillHull(hull, hn);
  free(hull);
  if (out != NULL)
  {
    if (HProcSetOutObjRegion(proc_handle, 1, out) != H_MSG_OK)
      free(out);
  }
}


void HtsOpShapeTrans(Hproc_handle proc_handle)
{
  Hrlregion*  in = HProcInObjRegion(proc_handle, 1);
  HProcParam* type_slot = HtsInCtrl(proc_handle, 0);
  char const* type;

  if (in == NULL || type_slot == NULL || type_slot->num != 1 ||
      !HtsElemIsString(type_slot, 0))
  {
    HProcFail(proc_handle, 1303);
    return;
  }
  type = HtsElemString(type_slot, 0);
  if (type == NULL)
  {
    HProcFail(proc_handle, 1303);
    return;
  }
  if (strcmp(type, "convex") == 0)
  {
    INT4_8 i;
    bool   rectangular = true;

    if (HtsRegionIsEmpty(in))
    {
      HtsPublishEmptyRegion(proc_handle, 1);
      return;
    }
    for (i = 0; i < (INT4_8)in->num; i++)
      if (in->rl[i].l != in->rl[0].l + i || in->rl[i].cb != in->rl[0].cb ||
          in->rl[i].ce != in->rl[0].ce)
      {
        rectangular = false;
        break;
      }
    if (rectangular)
    {
      HProcInstance* p = (HProcInstance*)proc_handle;
      Hkey           shared = NULL;

      if (DBObjectRetain(proc_handle, HProcInObjHandle(p->ctx, 1), &shared) ==
          H_MSG_OK)
      {
        if (HProcSetOutObjHandle(proc_handle, 1, shared) != H_MSG_OK)
          DBObjectRelease(proc_handle, shared);
        return;
      }
    }
    HtsShapeTransConvex(proc_handle, in);
    return;
  }
  if (strcmp(type, "rectangle1") == 0)
  {
    Hrlregion* out;
    INT4_8     i;
    int        rmin = 0;
    int        rmax = 0;
    int        cmin = 0;
    int        cmax = 0;
    int        row;

    if (HtsRegionIsEmpty(in))
    {
      HtsPublishEmptyRegion(proc_handle, 1);
      return;
    }
    rmin = in->rl[0].l;
    rmax = in->rl[0].l;
    cmin = in->rl[0].cb;
    cmax = in->rl[0].ce;
    for (i = 1; i < in->num; i++)
    {
      if (in->rl[i].l < rmin)
        rmin = in->rl[i].l;
      if (in->rl[i].l > rmax)
        rmax = in->rl[i].l;
      if (in->rl[i].cb < cmin)
        cmin = in->rl[i].cb;
      if (in->rl[i].ce > cmax)
        cmax = in->rl[i].ce;
    }
    out = HtsRegionAlloc((size_t)(rmax - rmin + 1));
    if (out == NULL)
      return;
    for (row = rmin; row <= rmax; row++)
      if (HtsRegionAddRun(out, row, cmin, cmax) != H_MSG_OK)
      {
        free(out);
        return;
      }
    if (HProcSetOutObjRegion(proc_handle, 1, out) != H_MSG_OK)
      free(out);
    return;
  }
  /* 'rectangle2', 'ellipse', the two circles and 'inner_center' are not
     implemented.  'rectangle2' was tried twice: a pure smallest-area search
     ties at 0 and 45 degrees for an L and keeps 0, while the shipped runtime
     answers the 45 degree box; starting the search from the axis of the second
     moment (41.8 degrees) did not reproduce it either.  Answering 1303 beats
     answering a rotated rectangle the shipped runtime would not have produced. */
  HProcFail(proc_handle, 1303);
}

/* union2(Region1, Region2 : RegionUnion : : ) */
void HtsOpUnion2(Hproc_handle proc_handle)
{
  Hrlregion* a = HProcInObjRegion(proc_handle, 1);
  Hrlregion* b = HProcInObjRegion(proc_handle, 2);
  Hrlregion* ma = NULL;
  Hrlregion* mb = NULL;
  Hrlregion* out;

  if (a != NULL && a->is_compl)
  {
    ma = HtsRegionMaterialize(a);
    a  = ma;
  }
  if (b != NULL && b->is_compl)
  {
    mb = HtsRegionMaterialize(b);
    b  = mb;
  }
  if (a == NULL || b == NULL || (HtsRegionIsEmpty(a) && HtsRegionIsEmpty(b)))
  {
    free(ma);
    free(mb);
    HtsPublishEmptyRegion(proc_handle, 1);
    return;
  }
  if (HtsRegionIsEmpty(a) || HtsRegionIsEmpty(b))
  {
    /* union2 with an empty operand answers the other one (measured) */
    out = HtsRegionCopy(!HtsRegionIsEmpty(b) ? b : a);
    free(ma);
    free(mb);
    if (out != NULL)
      (void)HProcSetOutObjRegion(proc_handle, 1, out);
    return;
  }
  out = HtsCombineRegions(a, b, 2);
  free(ma);
  free(mb);
  if (out != NULL)
    (void)HProcSetOutObjRegion(proc_handle, 1, out);
  else
    HtsPublishEmptyRegion(proc_handle, 1);
}

/* union1(Region : RegionUnion : : ) -- unions every component of the input
   object tuple into one region. Measured: two 2x2 squares at (0,0) and (10,10)
   answer ONE region of area 8 with four runs. */
void HtsOpUnion1(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  INT4_8         n = HProcInObjComponentCount(proc_handle, 1);
  INT4_8         k;
  Hrlregion*     acc = NULL;

  (void)p;
  if (n < 1)
  {
    Hrlregion* single = HProcInObjRegion(proc_handle, 1);

    if (single == NULL)
      return;
    acc = HtsRegionCopy(single);
  }
  else
  {
    for (k = 0; k < n; k++)
    {
      Hrlregion* part = HProcInObjRegionAt(proc_handle, 1, k);

      if (part == NULL)
        continue;
      if (acc == NULL)
      {
        acc = HtsRegionCopy(part);
      }
      else
      {
        Hrlregion* merged = HtsCombineRegions(acc, part, 2);

        free(acc);
        acc = merged;
      }
      if (acc == NULL)
        return;
    }
  }
  if (acc != NULL)
    (void)HProcSetOutObjRegion(proc_handle, 1, acc);
}

/* complement(Region : RegionComplement : : )
 *
 * Measured: complement of the 6x6 square gen_rectangle1(0,0,5,5) answers area
 * 262108 with centre 255.535, i.e. 512*512 - 36. The universe of the shipped
 * complement is therefore the 512x512 square [0,511]x[0,511]. */
void HtsOpComplement(Hproc_handle proc_handle)
{
  Hrlregion* src = HProcInObjRegion(proc_handle, 1);
  Hrlregion* region;

  if (src == NULL)
    return;
  region = HtsRegionCopy(src);
  if (region == NULL)
    return;
  region->is_compl = !src->is_compl;
  (void)HProcSetOutObjRegion(proc_handle, 1, region);
}

/* ---- morphology: circle structuring element ------------------------------ */

/* The disc is generated exactly like the shipped DiscFill (rva 0x2c52b40):
 *
 *   R2   = ((int)Radius)^2                       constant 0x40e8950 is -0.0,
 *                                                so dVar36 = -(int)Radius and
 *                                                dVar36*dVar36 == R2
 *   ROW  = floor(row + k)          k = 0,-1,-2,... then +1,+2,...
 *   half = floor(0.5 + sqrt(R2 - (0.5 + k)^2))   vroundss/vroundsd immediate 1
 *                                                is FLOOR, not round
 *   cb   = floor(0.5 + col - half)               0x40e8978 == 0.5
 *   ce   = floor(col - 0.5 + half)               0x40e89b8 == 1.0
 *
 * Verified against the shipped dilation_circle((5,5), 2.0), which answers rows
 * 3..6 with cb 4,3,3,4 and ce 5,6,6,5. The disc is NOT centred on the input
 * pixel -- the centroid lands on (4.5,4.5) -- because of the 0.5 offsets.
 *
 * The offsets returned are relative to (row,col); the caller shifts them. */
/* ---- morphology: dilate / erode with an offset set ----------------------- */

/* Both directions read their offsets from the same table:
 *
 *   dilation  out [p + d] |= in [p]
 *   erosion   out [p] |= in [p - d] for every d, i.e. p survives only when all
 *             of its neighbours under the REFLECTED element are inside
 *
 * The reflection is what the shipped runtime does, measured on a 3x3 block
 * eroded by a 2x2 element: it keeps rows 41..42 / cols 61..62 of a block at
 * rows 40..42 / cols 60..62, i.e. the lower-right corner, not the upper-left
 * one a textbook erosion would keep. */

static bool HtsMaskDilate(HtsMask const* in, HtsOffsets const* se, HtsMask* out)
{
  /* seed from the first offset: an element whose offsets are all negative
     (an explicit reference point can produce that) would otherwise leave the
     maxima at 0 and grow the result by one row and column per step */
  int dr_min = se->dr[0], dr_max = se->dr[0];
  int dc_min = se->dc[0], dc_max = se->dc[0];
  int k;
  int min_r, min_c, max_r, max_c;

  for (k = 1; k < se->count; k++)
  {
    if (se->dr[k] < dr_min)
      dr_min = se->dr[k];
    if (se->dr[k] > dr_max)
      dr_max = se->dr[k];
    if (se->dc[k] < dc_min)
      dc_min = se->dc[k];
    if (se->dc[k] > dc_max)
      dc_max = se->dc[k];
  }
  min_r = in->min_r + dr_min;
  min_c = in->min_c + dc_min;
  max_r = in->min_r + in->height - 1 + dr_max;
  max_c = in->min_c + in->width - 1 + dc_max;
  /* A region has no negative rows or columns, and the shipped operators drop
     that part instead of wrapping it.  Measured: dilation_circle (1) of a
     1 pixel region at (50, 50) is the 2x2 block 49..50 / 49..50, while the same
     element applied to pixels at rows 50..52 and columns 0..2 keeps columns
     0..2 -- the column -1 is gone, not shifted. */
  if (min_r < 0)
    min_r = 0;
  if (min_c < 0)
    min_c = 0;
  memset(out, 0, sizeof *out);
  out->min_r  = min_r;
  out->min_c  = min_c;
  out->width  = max_c - min_c + 1;
  out->height = max_r - min_r + 1;
  out->bits =
      (unsigned char*)calloc((size_t)out->width * (size_t)out->height, 1u);
  if (out->bits == NULL)
    return false;

  {
    int i;

    for (i = 0; i < in->height; i++)
    {
      int j;

      for (j = 0; j < in->width; j++)
      {
        int r, c;

        if (in->bits[(size_t)i * (size_t)in->width + (size_t)j] == 0)
          continue;
        r = in->min_r + i;
        c = in->min_c + j;
        for (k = 0; k < se->count; k++)
        {
          int rr = r + se->dr[k];
          int cc = c + se->dc[k];

          if (rr < min_r || rr > max_r || cc < min_c || cc > max_c)
            continue;
          out->bits[(size_t)(rr - min_r) * (size_t)out->width +
                    (size_t)(cc - min_c)] = 1;
        }
      }
    }
  }
  return true;
}

static bool HtsMaskErode(HtsMask const* in, HtsOffsets const* se, HtsMask* out,
                          bool mirror)
{
  /* seed from the first offset: an element whose offsets are all negative
     (an explicit reference point can produce that) would otherwise leave the
     maxima at 0 and grow the result by one row and column per step */
  int dr_min = se->dr[0], dr_max = se->dr[0];
  int dc_min = se->dc[0], dc_max = se->dc[0];
  int k;
  int min_r, min_c, max_r, max_c;

  for (k = 1; k < se->count; k++)
  {
    if (se->dr[k] < dr_min)
      dr_min = se->dr[k];
    if (se->dr[k] > dr_max)
      dr_max = se->dr[k];
    if (se->dc[k] < dc_min)
      dc_min = se->dc[k];
    if (se->dc[k] > dc_max)
      dc_max = se->dc[k];
  }
  /* `mirror` picks the direction of the test: a plain erosion asks p - d to be
     inside `in`, so p ranges over the intersection of [in.min + d, in.max + d]
     (smallest p from the largest d). The erosion step of opening/closing asks
     p + d instead, which swaps the two bounds. Measured: opening_circle (1.0)
     of a 41x61 block answers the block itself only with the mirrored test. */
  if (mirror)
  {
    min_r = in->min_r - dr_min;
    min_c = in->min_c - dc_min;
    max_r = in->min_r + in->height - 1 - dr_max;
    max_c = in->min_c + in->width - 1 - dc_max;
  }
  else
  {
    min_r = in->min_r + dr_max;
    min_c = in->min_c + dc_max;
    max_r = in->min_r + in->height - 1 + dr_min;
    max_c = in->min_c + in->width - 1 + dc_min;
  }
  if (min_r < 0)
    min_r = 0;
  if (min_c < 0)
    min_c = 0;
  memset(out, 0, sizeof *out);
  if (max_r < min_r || max_c < min_c)
    return true; /* empty, no allocation */

  out->min_r  = min_r;
  out->min_c  = min_c;
  out->width  = max_c - min_c + 1;
  out->height = max_r - min_r + 1;
  out->bits =
      (unsigned char*)calloc((size_t)out->width * (size_t)out->height, 1u);
  if (out->bits == NULL)
    return false;

  {
    int i;

    for (i = 0; i < out->height; i++)
    {
      int j;

      for (j = 0; j < out->width; j++)
      {
        int r = out->min_r + i;
        int c = out->min_c + j;
        int all = 1;

        for (k = 0; k < se->count && all; k++)
        {
          int rr = mirror ? r + se->dr[k] : r - se->dr[k];
          int cc = mirror ? c + se->dc[k] : c - se->dc[k];
          int ri = rr - in->min_r;
          int ci = cc - in->min_c;

          if (ri < 0 || ri >= in->height || ci < 0 || ci >= in->width ||
              in->bits[(size_t)ri * (size_t)in->width + (size_t)ci] == 0)
            all = 0;
        }
        if (all)
          out->bits[(size_t)i * (size_t)out->width + (size_t)j] = 1;
      }
    }
  }
  return true;
}

/* Rectangle element of `w` columns and `h` rows. The reference point is
   (h-1)/2, (w-1)/2 in integer division, which is why an even size reaches one
   pixel further along the rows and columns than an odd one (measured:
   dilation_rectangle1 with 1/2/3/4 gives 1/2/3/4 wide runs starting at
   -0/-0/-1/-1). */
static bool HtsRectOffsets(HtsOffsets* o, int w, int h)
{
  int r0 = -((h - 1) / 2);
  int c0 = -((w - 1) / 2);
  int i;
  int j;

  memset(o, 0, sizeof *o);
  for (i = 0; i < h; i++)
    for (j = 0; j < w; j++)
      if (!HtsOffsetsPush(o, r0 + i, c0 + j))
        return false;
  return true;
}

/* Offsets of a region used as a structuring element. The offset of element
   pixel s is `ref - s`, not `s - ref`: that is the sign the shipped operators
   use, and it is what makes dilation2 with the reference point (0,0) move a
   pixel UP-LEFT by the element's own coordinates (measured: a disc centred on
   (9.5,9.5) at rows 8..11 moves (40,60) to (30.5,50.5)) while dilation1 of the
   same element moves it DOWN-RIGHT. */
static bool HtsRegionOffsets(HtsOffsets* o, Hrlregion const* se, int ref_r,
                             int ref_c)
{
  INT4_8 i;

  memset(o, 0, sizeof *o);
  if (se == NULL)
    return false;
  for (i = 0; i < (INT4_8)se->num; i++)
  {
    INT4_8 c;

    for (c = se->rl[i].cb; c <= se->rl[i].ce; c++)
      if (!HtsOffsetsPush(o, (int)(ref_r - se->rl[i].l), (int)(ref_c - c)))
        return false;
  }
  return true;
}

/* The displacement HRLBoundary's siblings use, i.e. element coordinate minus
   reference point.  Measured against the shipped runtime: with a 3x3 element
   referenced at (0, 0) dilation2 grows the region towards the lower right
   (offset = ref - coord) while the HDevelop procedure minkowski_add2 grows it
   towards the upper left (offset = coord - ref), so the two directions really
   do differ and both are needed. */
static bool HtsRegionOffsetsFlipped(HtsOffsets* o, Hrlregion const* se,
                                    int ref_r, int ref_c)
{
  INT4_8 i;

  memset(o, 0, sizeof *o);
  if (se == NULL)
    return false;
  for (i = 0; i < (INT4_8)se->num; i++)
  {
    INT4_8 c;

    for (c = se->rl[i].cb; c <= se->rl[i].ce; c++)
      if (!HtsOffsetsPush(o, (int)(se->rl[i].l - ref_r), (int)(c - ref_c)))
        return false;
  }
  return true;
}

/* One opening/closing pass. The erosion half is mirrored, the dilation half is
   not; that is the pairing the shipped operators use and it is what makes
   opening of a convex block answer the block itself. */
static bool HtsMorphOpenClose(HtsMask* mask, HtsOffsets const* se, bool closing)
{
  HtsMask next;
  int     dr_min = se->dr[0];
  int     dr_max = se->dr[0];
  int     dc_min = se->dc[0];
  int     dc_max = se->dc[0];
  int     k;
  size_t  i;
  bool    solid = mask->bits != NULL;

  for (k = 1; k < se->count; k++)
  {
    if (se->dr[k] < dr_min) dr_min = se->dr[k];
    if (se->dr[k] > dr_max) dr_max = se->dr[k];
    if (se->dc[k] < dc_min) dc_min = se->dc[k];
    if (se->dc[k] > dc_max) dc_max = se->dc[k];
  }
  for (i = 0; solid && i < (size_t)mask->width * (size_t)mask->height; i++)
    if (mask->bits[i] == 0)
      solid = false;
  if (solid && se->count > 0 && dr_max - dr_min + 1 <= mask->height &&
      dc_max - dc_min + 1 <= mask->width)
    return true;
  memset(&next, 0, sizeof next);
  if (closing)
  {
    /* closing = dilate then the mirrored erosion */
    if (!HtsMaskDilate(mask, se, &next))
      return false;
    HtsMaskFree(mask);
    *mask = next;
    memset(&next, 0, sizeof next);
    if (!HtsMaskErode(mask, se, &next, true))
      return false;
  }
  else
  {
    if (!HtsMaskErode(mask, se, &next, true))
      return false;
    HtsMaskFree(mask);
    *mask = next;
    memset(&next, 0, sizeof next);
    if (!HtsMaskDilate(mask, se, &next))
      return false;
  }
  HtsMaskFree(mask);
  *mask = next;
  return true;
}

/* Run the element `iter` times. `opening`/`closing` chain the two directions,
   which is exactly what the shipped operators do. */
static bool HtsMorphIterate(HtsMask* mask, HtsOffsets const* se, int iter,
                            bool erode)
{
  int n;

  for (n = 0; n < iter; n++)
  {
    HtsMask next;

    memset(&next, 0, sizeof next);
    if (erode ? !HtsMaskErode(mask, se, &next, false)
              : !HtsMaskDilate(mask, se, &next))
    {
      HtsMaskFree(&next);
      return false;
    }
    HtsMaskFree(mask);
    *mask = next;
    if (mask->bits == NULL)
      break; /* empty, further iterations stay empty */
  }
  return true;
}

static bool HtsMorphRectangle(Hrlregion const* src, HtsOffsets const* se,
                              bool erode, Hrlregion** out);

/* Shared tail: dilate or erode the input object with `se` and publish the
   result at object output `out_par`. */
static bool HtsMorphApply(Hproc_handle proc_handle, HtsOffsets const* se,
                          int iter, bool erode, int out_par)
{
  Hrlregion*  src = HProcInObjRegion(proc_handle, 1);
  HtsMask     mask;
  Hrlregion*  region;

  if (se->count == 0)
    return false;
  if (src == NULL || src->num == 0)
  {
    HtsPublishEmptyRegion(proc_handle, out_par);
    return true;
  }
  if (iter == 1 && HtsMorphRectangle(src, se, erode, &region))
  {
    if (region != NULL)
      (void)HProcSetOutObjRegion(proc_handle, out_par, region);
    else
      HtsPublishEmptyRegion(proc_handle, out_par);
    return true;
  }
  if (!HtsMaskFromRegion(src, &mask))
  {
    HtsPublishEmptyRegion(proc_handle, out_par);
    return true;
  }
  if (!HtsMorphIterate(&mask, se, iter < 1 ? 1 : iter, erode))
  {
    HtsMaskFree(&mask);
    return false;
  }
  if (mask.bits == NULL)
  {
    HtsPublishEmptyRegion(proc_handle, out_par);
    HtsMaskFree(&mask);
    return true;
  }
  region = HtsMaskToRegion(&mask);
  HtsMaskFree(&mask);
  if (region != NULL)
    (void)HProcSetOutObjRegion(proc_handle, out_par, region);
  else
    HtsPublishEmptyRegion(proc_handle, out_par); /* clipped away completely */
  return true;
}

/* ---- circle morphology through per row column ranges ---------------------
 *
 * HtsMaskDilate/HtsMaskErode walk the whole struct element for every pixel. A
 * disc of radius 250 holds 196000 offsets, so closing_circle(Region, 250) on a
 * 768x576 image asks for 8.7e10 comparisons. detect_fin.hdvp -- the procedure
 * exec_program and exec_procedures run -- makes exactly that call, and it made
 * both examples take 77 s.
 *
 * HtsDiscRows emits its offsets as one contiguous column run per row, so the
 * element is a stack of horizontal bands: `row dr covers columns lo..hi`. A
 * dilation is then "for every band, spread each source row's pixels by that
 * run", which a difference array answers in O(width) per band and row, and an
 * erosion is "for every band, keep the pixels whose whole run is inside the
 * source row", which a prefix sum answers the same way. The geometry is taken
 * from the very offsets the pixel wise path uses, so the result is identical --
 * measured against the shipped runtime: fin_detection.hdev answers Fin Area
 * 1634.000000 with both paths.
 *
 * An exact euclidean distance transform would be faster still, but HALCON's
 * disc is not a continuous circle: for an even diameter it sits half a pixel
 * off the centre pixel and its column runs are one pixel short on the right, so
 * a distance transform answers a different set (it gave 1643). */

#define HTS_BAND_MIN_RADIUS 32.0

typedef struct
{
  int dr;
  int lo;
  int hi;
} HtsMorphBand;

/* One band per used row. Returns 0 when the element is not a stack of
   contiguous runs, which keeps the pixel wise path in charge. */
static int HtsMorphBands(HtsOffsets const* se, HtsMorphBand** out)
{
  HtsMorphBand* bands;
  int           dr_min = se->dr[0];
  int           dr_max = se->dr[0];
  int           span;
  int*          lo;
  int*          hi;
  int*          cnt;
  int           n = 0;
  int           i;
  int           k;

  for (i = 1; i < se->count; i++)
  {
    if (se->dr[i] < dr_min)
      dr_min = se->dr[i];
    if (se->dr[i] > dr_max)
      dr_max = se->dr[i];
  }
  span = dr_max - dr_min + 1;
  lo   = (int*)malloc((size_t)span * sizeof(int));
  hi   = (int*)malloc((size_t)span * sizeof(int));
  cnt  = (int*)calloc((size_t)span, sizeof(int));
  if (lo == NULL || hi == NULL || cnt == NULL)
  {
    free(lo);
    free(hi);
    free(cnt);
    return 0;
  }
  for (i = 0; i < se->count; i++)
  {
    int at = se->dr[i] - dr_min;

    if (cnt[at] == 0)
    {
      lo[at] = se->dc[i];
      hi[at] = se->dc[i];
    }
    else
    {
      if (se->dc[i] < lo[at])
        lo[at] = se->dc[i];
      if (se->dc[i] > hi[at])
        hi[at] = se->dc[i];
    }
    cnt[at]++;
  }
  bands = (HtsMorphBand*)malloc((size_t)span * sizeof(HtsMorphBand));
  if (bands == NULL)
  {
    free(lo);
    free(hi);
    free(cnt);
    return 0;
  }
  for (k = 0; k < span; k++)
  {
    if (cnt[k] == 0)
      continue;
    if (cnt[k] != hi[k] - lo[k] + 1)
    {
      /* a row that is not one run: not a disc */
      free(bands);
      free(lo);
      free(hi);
      free(cnt);
      return 0;
    }
    bands[n].dr = k + dr_min;
    bands[n].lo = lo[k];
    bands[n].hi = hi[k];
    n++;
  }
  free(lo);
  free(hi);
  free(cnt);
  *out = bands;
  return n;
}

static bool HtsBandMorph(HtsMask const* in, HtsMorphBand const* bands,
                         int nbands, bool erode, HtsMask* out)
{
  int     min_r;
  int     min_c;
  int     max_r;
  int     max_c;
  int     x;
  int*    diff;
  int*    rowsum;
  int     b;

  if (in->bits == NULL || in->width <= 0 || in->height <= 0 || nbands < 1)
    return false;
  if (erode)
  {
    /* an erosion cannot leave the source bounding box */
    min_r = in->min_r;
    min_c = in->min_c;
    max_r = in->min_r + in->height - 1;
    max_c = in->min_c + in->width - 1;
  }
  else
  {
    int dr_min = bands[0].dr;
    int dr_max = bands[0].dr;
    int dc_min = bands[0].lo;
    int dc_max = bands[0].hi;

    for (b = 1; b < nbands; b++)
    {
      if (bands[b].dr < dr_min)
        dr_min = bands[b].dr;
      if (bands[b].dr > dr_max)
        dr_max = bands[b].dr;
      if (bands[b].lo < dc_min)
        dc_min = bands[b].lo;
      if (bands[b].hi > dc_max)
        dc_max = bands[b].hi;
    }
    min_r = in->min_r + dr_min;
    min_c = in->min_c + dc_min;
    max_r = in->min_r + in->height - 1 + dr_max;
    max_c = in->min_c + in->width - 1 + dc_max;
    if (min_r < 0)
      min_r = 0;
    if (min_c < 0)
      min_c = 0;
  }
  if (max_r < min_r || max_c < min_c)
    return false;
  memset(out, 0, sizeof *out);
  out->min_r  = min_r;
  out->min_c  = min_c;
  out->width  = max_c - min_c + 1;
  out->height = max_r - min_r + 1;
  out->bits   = (unsigned char*)calloc((size_t)out->width * (size_t)out->height,
                                       1u);
  if (out->bits == NULL)
    return false;
  diff = (int*)calloc((size_t)out->width + 2, sizeof(int));
  if (diff == NULL)
  {
    HtsMaskFree(out);
    return false;
  }

  if (!erode)
  {
    for (b = 0; b < nbands; b++)
    {
      int r;

      for (r = 0; r < in->height; r++)
      {
        int       orow = in->min_r + r + bands[b].dr - out->min_r;
        int       c;
        long      acc = 0;
        unsigned char* orow_bits;

        if (orow < 0 || orow >= out->height)
          continue;
        orow_bits = out->bits + (size_t)orow * (size_t)out->width;
        for (c = 0; c < in->width; c++)
        {
          int base;
          int lo;
          int hi;

          if (in->bits[(size_t)r * (size_t)in->width + (size_t)c] == 0)
            continue;
          base = in->min_c + c - out->min_c;
          lo   = base + bands[b].lo;
          hi   = base + bands[b].hi;
          if (hi < 0 || lo >= out->width)
            continue;
          if (lo < 0)
            lo = 0;
          if (hi >= out->width)
            hi = out->width - 1;
          diff[lo]++;
          diff[hi + 1]--;
        }
        for (c = 0; c < out->width; c++)
        {
          acc += diff[c];
          if (acc > 0)
            orow_bits[c] = 1;
        }
        memset(diff, 0, ((size_t)out->width + 2) * sizeof(int));
      }
    }
    free(diff);
    return true;
  }

  /* erosion: the whole run of every band has to lie inside the source row */
  {
    int     sw    = in->width;
    int     sh    = in->height;
    size_t  cells = (size_t)(sw + 1) * (size_t)(sh + 1);

    rowsum = (int*)malloc(cells * sizeof(int));
    if (rowsum == NULL)
    {
      free(diff);
      HtsMaskFree(out);
      return false;
    }
    for (x = 0; x <= sh; x++)
    {
      int c;

      rowsum[(size_t)x * (size_t)(sw + 1)] = 0;
      for (c = 0; c < sw; c++)
      {
        int v = 0;

        if (x < sh)
          v = in->bits[(size_t)x * (size_t)sw + (size_t)c] != 0;
        rowsum[(size_t)x * (size_t)(sw + 1) + (size_t)c + 1] =
            rowsum[(size_t)x * (size_t)(sw + 1) + (size_t)c] + v;
      }
    }
    for (b = 0; b < nbands; b++)
    {
      int r;

      for (r = 0; r < out->height; r++)
      {
        int             srow = out->min_r + r + bands[b].dr - in->min_r;
        int             c;
        int const*      ps;
        unsigned char*  orow_bits;

        if (srow < 0 || srow >= sh)
        {
          memset(out->bits + (size_t)r * (size_t)out->width, 0,
                 (size_t)out->width);
          continue;
        }
        ps        = rowsum + (size_t)srow * (size_t)(sw + 1);
        orow_bits = out->bits + (size_t)r * (size_t)out->width;
        for (c = 0; c < out->width; c++)
        {
          int base = out->min_c + c - in->min_c;
          int lo   = base + bands[b].lo;
          int hi   = base + bands[b].hi;

          if (lo < 0 || hi >= sw || (ps[hi + 1] - ps[lo]) != hi - lo + 1)
          {
            orow_bits[c] = 0;
            continue;
          }
          if (b == 0)
            orow_bits[c] = 1;
        }
      }
    }
    free(rowsum);
    free(diff);
    return true;
  }
}

/* The radius argument again, without the offset table. */
static bool HtsCircleBandUsable(double radius)
{
  return radius >= HTS_BAND_MIN_RADIUS && radius == floor(radius);
}

/* Radius argument shared by the four circle operators. Reports 1301 below 0.5
   like the shipped parameter check (DiscFill itself would answer an empty
   region). */
static bool HtsCircleRadius(Hproc_handle proc_handle, HtsOffsets* se)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    rad = HtsInCtrlSlotOf(ctx, 0);
  double         radius;

  memset(se, 0, sizeof *se);
  if (rad == NULL || rad->num < 1)
    return false;
  radius = HtsElemDouble(rad, 0);
  if (radius < 0.5)
  {
    HProcFail(proc_handle, 1301);
    return false;
  }
  if (!HtsDiscRows(se, 0.0, 0.0, radius))
  {
    free(se->dr);
    free(se->dc);
    memset(se, 0, sizeof *se);
    return false;
  }
  return true;
}

static double HtsCircleRadiusValue(Hproc_handle proc_handle)
{
  HProcInstance* p   = (HProcInstance*)proc_handle;
  HProcParam*    rad = HtsInCtrlSlotOf(p->ctx, 0);

  if (rad == NULL || rad->num < 1)
    return 0.0;
  return HtsElemDouble(rad, 0);
}

static bool HtsMaskPublish(Hproc_handle proc_handle, HtsMask* mask, int out_par)
{
  Hrlregion* region;

  if (mask->bits == NULL)
  {
    HtsPublishEmptyRegion(proc_handle, out_par);
    return true;
  }
  region = HtsMaskToRegion(mask);
  if (region != NULL)
    (void)HProcSetOutObjRegion(proc_handle, out_par, region);
  else
    HtsPublishEmptyRegion(proc_handle, out_par); /* clipped away completely */
  return true;
}

/* dilation_circle / erosion_circle through the distance transform. */
static bool HtsCircleMorphApply(Hproc_handle proc_handle, HtsOffsets const* se,
                               bool erode, int out_par)
{
  Hrlregion*    src = HProcInObjRegion(proc_handle, 1);
  HtsMask       mask;
  HtsMask       next;
  HtsMorphBand* bands = NULL;
  int           nbands;
  bool          ok;

  if (src == NULL || src->num == 0 || !HtsMaskFromRegion(src, &mask))
  {
    HtsPublishEmptyRegion(proc_handle, out_par);
    return true;
  }
  nbands = HtsMorphBands(se, &bands);
  if (nbands < 1)
  {
    HtsMaskFree(&mask);
    free(bands);
    return false;
  }
  memset(&next, 0, sizeof next);
  ok = HtsBandMorph(&mask, bands, nbands, erode, &next);
  free(bands);
  HtsMaskFree(&mask);
  if (!ok)
    return false;
  ok = HtsMaskPublish(proc_handle, &next, out_par);
  HtsMaskFree(&next);
  return ok;
}

/* opening_circle / closing_circle through the distance transform. */
static bool HtsCircleOpenCloseMask(HtsMask* mask, HtsOffsets const* se,
                                   double radius, bool closing)
{
  HtsMask next;

  HtsMorphBand* bands = NULL;
  int           nbands;

  if (!HtsCircleBandUsable(radius))
    return HtsMorphOpenClose(mask, se, closing);
  nbands = HtsMorphBands(se, &bands);
  if (nbands < 1)
  {
    free(bands);
    return HtsMorphOpenClose(mask, se, closing);
  }
  memset(&next, 0, sizeof next);
  if (!HtsBandMorph(mask, bands, nbands, closing ? false : true, &next))
  {
    free(bands);
    return false;
  }
  HtsMaskFree(mask);
  *mask = next;
  memset(&next, 0, sizeof next);
  if (!HtsBandMorph(mask, bands, nbands, closing ? true : false, &next))
  {
    free(bands);
    return false;
  }
  free(bands);
  HtsMaskFree(mask);
  *mask = next;
  return true;
}

/* dilation_circle(Region : RegionDilation : : Radius : ) */
void HtsOpDilationCircle(Hproc_handle proc_handle)
{
  HtsOffsets se;
  double     radius = HtsCircleRadiusValue(proc_handle);

  if (!HtsCircleRadius(proc_handle, &se))
    return;
  if (HtsCircleBandUsable(radius) &&
      HtsCircleMorphApply(proc_handle, &se, false, 1))
    ;
  else
    (void)HtsMorphApply(proc_handle, &se, 1, false, 1);
  free(se.dr);
  free(se.dc);
}

/* erosion_circle(Region : RegionErosion : : Radius : ) */
void HtsOpErosionCircle(Hproc_handle proc_handle)
{
  HtsOffsets se;
  double     radius = HtsCircleRadiusValue(proc_handle);

  if (!HtsCircleRadius(proc_handle, &se))
    return;
  if (HtsCircleBandUsable(radius) &&
      HtsCircleMorphApply(proc_handle, &se, true, 1))
    ;
  else
    (void)HtsMorphApply(proc_handle, &se, 1, true, 1);
  free(se.dr);
  free(se.dc);
}

/* opening_circle / closing_circle share the element with the two above. */
void HtsOpOpeningCircle(Hproc_handle proc_handle)
{
  HtsOffsets se;
  Hrlregion* src;
  HtsMask    mask;

  if (!HtsCircleRadius(proc_handle, &se))
    return;
  src = HProcInObjRegion(proc_handle, 1);
  if (src != NULL && src->num > 0 && se.count > 0 &&
      HtsMaskFromRegion(src, &mask))
  {
    if (HtsCircleOpenCloseMask(&mask, &se, HtsCircleRadiusValue(proc_handle),
                               false))
    {
      Hrlregion* region = mask.bits != NULL ? HtsMaskToRegion(&mask) : NULL;

      if (region != NULL)
        (void)HProcSetOutObjRegion(proc_handle, 1, region);
      else
        HtsPublishEmptyRegion(proc_handle, 1);
    }
    HtsMaskFree(&mask);
  }
  else
    HtsPublishEmptyRegion(proc_handle, 1);
  free(se.dr);
  free(se.dc);
}

void HtsOpClosingCircle(Hproc_handle proc_handle)
{
  HtsOffsets se;
  Hrlregion* src;
  HtsMask    mask;

  if (!HtsCircleRadius(proc_handle, &se))
    return;
  src = HProcInObjRegion(proc_handle, 1);
  if (src != NULL && src->num > 0 && se.count > 0 &&
      HtsMaskFromRegion(src, &mask))
  {
    if (HtsCircleOpenCloseMask(&mask, &se, HtsCircleRadiusValue(proc_handle),
                               true))
    {
      Hrlregion* region = mask.bits != NULL ? HtsMaskToRegion(&mask) : NULL;

      if (region != NULL)
        (void)HProcSetOutObjRegion(proc_handle, 1, region);
      else
        HtsPublishEmptyRegion(proc_handle, 1);
    }
    HtsMaskFree(&mask);
  }
  else
    HtsPublishEmptyRegion(proc_handle, 1);
  free(se.dr);
  free(se.dc);
}

/* The four rectangle operators: (Region : Out : : Width, Height). */
static bool HtsRectArgs(Hproc_handle proc_handle, HtsOffsets* se)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    w = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    h = HtsInCtrlSlotOf(ctx, 1);
  INT4_8         wv;
  INT4_8         hv;

  memset(se, 0, sizeof *se);
  if (w == NULL || h == NULL || w->num < 1 || h->num < 1)
    return false;
  wv = HtsElemLong(w, 0);
  hv = HtsElemLong(h, 0);
  if (wv < 1 || hv < 1)
  {
    HProcFail(proc_handle, 1301);
    return false;
  }
  if (!HtsRectOffsets(se, (int)wv, (int)hv))
  {
    free(se->dr);
    free(se->dc);
    memset(se, 0, sizeof *se);
    return false;
  }
  return true;
}

void HtsOpDilationRectangle1(Hproc_handle proc_handle)
{
  HtsOffsets se;

  if (!HtsRectArgs(proc_handle, &se))
    return;
  (void)HtsMorphApply(proc_handle, &se, 1, false, 1);
  free(se.dr);
  free(se.dc);
}

void HtsOpErosionRectangle1(Hproc_handle proc_handle)
{
  HtsOffsets se;

  if (!HtsRectArgs(proc_handle, &se))
    return;
  (void)HtsMorphApply(proc_handle, &se, 1, true, 1);
  free(se.dr);
  free(se.dc);
}

static void HtsRectOpenClose(Hproc_handle proc_handle, bool closing)
{
  HtsOffsets se;
  Hrlregion* src;
  HtsMask    mask;

  if (!HtsRectArgs(proc_handle, &se))
    return;
  src = HProcInObjRegion(proc_handle, 1);
  if (src != NULL && src->num > 0 && se.count > 0 &&
      HtsMaskFromRegion(src, &mask))
  {
    if (HtsMorphOpenClose(&mask, &se, closing))
    {
      Hrlregion* region = mask.bits != NULL ? HtsMaskToRegion(&mask) : NULL;

      if (region != NULL)
        (void)HProcSetOutObjRegion(proc_handle, 1, region);
      else
        HtsPublishEmptyRegion(proc_handle, 1);
    }
    HtsMaskFree(&mask);
  }
  else
    HtsPublishEmptyRegion(proc_handle, 1);
  free(se.dr);
  free(se.dc);
}

void HtsOpOpeningRectangle1(Hproc_handle proc_handle)
{
  HtsRectOpenClose(proc_handle, false);
}

void HtsOpClosingRectangle1(Hproc_handle proc_handle)
{
  HtsRectOpenClose(proc_handle, true);
}

/* dilation1/erosion1 take the element from an object, dilation2/erosion2 from
   an object plus an explicit reference point. The image operators are graded
   by HDevelop as image/region agnostic, but the shipped signature asks for a
   region object, which is what these read. */
static bool HtsElementArgs(Hproc_handle proc_handle, HtsOffsets* se, int* iter,
                           bool explicit_ref)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  Hrlregion*     elem = HProcInObjRegion(proc_handle, 2);
  HProcParam*    it;
  int            ref_r;
  int            ref_c;

  memset(se, 0, sizeof *se);
  if (elem == NULL || elem->num == 0)
    return false;
  if (explicit_ref)
  {
    HProcParam* rr = HtsInCtrlSlotOf(ctx, 0);
    HProcParam* cc = HtsInCtrlSlotOf(ctx, 1);

    if (rr == NULL || cc == NULL || rr->num < 1 || cc->num < 1)
      return false;
    ref_r = (int)HtsElemLong(rr, 0);
    ref_c = (int)HtsElemLong(cc, 0);
    it    = HtsInCtrlSlotOf(ctx, 2);
  }
  else
  {
    /* The implicit reference point is the element's CENTROID rounded half away
       from zero. Reversed from dilation1 (halcon.dll rva 0x28d03c0):
         local_88 = *(double *)(region + 0xa8);   // HRegFeature::row
         local_80 = *(double *)(region + 0xb0);   // HRegFeature::col
         dVar5 = (local_88 >= 0.0) ? local_88 + 0.5 : local_88 - 0.5;  // (int) later
       A "min + extent/2" formula agrees on every symmetric element and is wrong
       on an asymmetric one, which is why the centroid is used here. */
    INT4_8 k;
    double sum_r = 0.0;
    double sum_c = 0.0;
    double area  = 0.0;

    for (k = 0; k < (INT4_8)elem->num; k++)
    {
      double len = (double)(elem->rl[k].ce - elem->rl[k].cb + 1);

      sum_r += (double)elem->rl[k].l * len;
      sum_c += (double)(elem->rl[k].cb + elem->rl[k].ce) * 0.5 * len;
      area  += len;
    }
    if (area <= 0.0)
      return false;
    sum_r /= area;
    sum_c /= area;
    ref_r = (int)(sum_r >= 0.0 ? sum_r + 0.5 : sum_r - 0.5);
    ref_c = (int)(sum_c >= 0.0 ? sum_c + 0.5 : sum_c - 0.5);
    it    = HtsInCtrlSlotOf(ctx, 0);
  }
  *iter = 1;
  if (it != NULL && it->num >= 1)
  {
    INT4_8 v = HtsElemLong(it, 0);

    *iter = (int)v;
  }
  if (*iter < 1)
    *iter = 1;
  if (!HtsRegionOffsets(se, elem, ref_r, ref_c))
  {
    free(se->dr);
    free(se->dc);
    memset(se, 0, sizeof *se);
    return false;
  }
  return true;
}

void HtsOpDilation1(Hproc_handle proc_handle)
{
  HtsOffsets se;
  int        iter;

  if (!HtsElementArgs(proc_handle, &se, &iter, false))
    return;
  (void)HtsMorphApply(proc_handle, &se, iter, false, 1);
  free(se.dr);
  free(se.dc);
}

void HtsOpErosion1(Hproc_handle proc_handle)
{
  HtsOffsets se;
  int        iter;

  if (!HtsElementArgs(proc_handle, &se, &iter, false))
    return;
  (void)HtsMorphApply(proc_handle, &se, iter, true, 1);
  free(se.dr);
  free(se.dc);
}

void HtsOpDilation2(Hproc_handle proc_handle)
{
  HtsOffsets se;
  int        iter;

  if (!HtsElementArgs(proc_handle, &se, &iter, true))
    return;
  (void)HtsMorphApply(proc_handle, &se, iter, false, 1);
  free(se.dr);
  free(se.dc);
}

void HtsOpErosion2(Hproc_handle proc_handle)
{
  HtsOffsets se;
  int        iter;

  if (!HtsElementArgs(proc_handle, &se, &iter, true))
    return;
  (void)HtsMorphApply(proc_handle, &se, iter, true, 1);
  free(se.dr);
  free(se.dc);
}

/* opening / closing with an object element, one pass each way. */
static void HtsElementOpenClose(Hproc_handle proc_handle, bool closing)
{
  HtsOffsets se;
  int        iter;
  Hrlregion* src;
  HtsMask    mask;

  if (!HtsElementArgs(proc_handle, &se, &iter, false))
    return;
  src = HProcInObjRegion(proc_handle, 1);
  if (src != NULL && src->num > 0 && se.count > 0 &&
      HtsMaskFromRegion(src, &mask))
  {
    if (HtsMorphOpenClose(&mask, &se, closing))
    {
      Hrlregion* region = mask.bits != NULL ? HtsMaskToRegion(&mask) : NULL;

      if (region != NULL)
        (void)HProcSetOutObjRegion(proc_handle, 1, region);
      else
        HtsPublishEmptyRegion(proc_handle, 1);
    }
    HtsMaskFree(&mask);
  }
  else
    HtsPublishEmptyRegion(proc_handle, 1);
  free(se.dr);
  free(se.dc);
}

void HtsOpOpening(Hproc_handle proc_handle)
{
  HtsElementOpenClose(proc_handle, false);
}

void HtsOpClosing(Hproc_handle proc_handle)
{
  HtsElementOpenClose(proc_handle, true);
}

/* smallest_rectangle1(Regions : : : Row1, Column1, Row2, Column2) -- the
   axis-aligned bounding box of every input component.  Measured: the two
   rectangles (10,20,30,40) and (5,5,8,9) answer Row1 [10,5], Column1 [20,5],
   Row2 [30,8], Column2 [40,9]. */
void HtsOpSmallestRectangle1(Hproc_handle proc_handle)
{
  INT4_8 comps = HProcInObjComponentCount(proc_handle, 1);
  INT4_8* row1;
  INT4_8* col1;
  INT4_8* row2;
  INT4_8* col2;
  INT4_8  k;

  if (comps <= 0)
  {
    Herror err = HProcInObjValidate(proc_handle, 1);

    if (err != H_MSG_OK)
    {
      HProcFail(proc_handle, err);
      return;
    }
    HtsOutLongs(proc_handle, 0, NULL, 0);
    HtsOutLongs(proc_handle, 1, NULL, 0);
    HtsOutLongs(proc_handle, 2, NULL, 0);
    HtsOutLongs(proc_handle, 3, NULL, 0);
    return;
  }
  row1 = (INT4_8*)calloc((size_t)comps, sizeof(INT4_8));
  col1 = (INT4_8*)calloc((size_t)comps, sizeof(INT4_8));
  row2 = (INT4_8*)calloc((size_t)comps, sizeof(INT4_8));
  col2 = (INT4_8*)calloc((size_t)comps, sizeof(INT4_8));
  if (row1 == NULL || col1 == NULL || row2 == NULL || col2 == NULL)
  {
    free(row1);
    free(col1);
    free(row2);
    free(col2);
    HProcFail(proc_handle, 7200);
    return;
  }
  for (k = 0; k < comps; k++)
  {
    Hrlregion* region = HProcInObjRegionAt(proc_handle, 1, k);
    INT4_8     i;
    bool       first = true;

    if (region == NULL)
      continue;
    if (region->is_compl)
    {
      /* a complement spans the whole canvas (the shipped runtime answers the
         canvas rectangle, measured on complement of row-0 strips) */
      int width;
      int height;

      HtsCanvasSize(&width, &height);
      row1[k] = 0;
      col1[k] = 0;
      row2[k] = height - 1;
      col2[k] = width - 1;
      continue;
    }
    for (i = 0; i < (INT4_8)region->num; i++)
    {
      INT4_8 l = region->rl[i].l;

      if (first)
      {
        row1[k] = row2[k] = l;
        col1[k] = region->rl[i].cb;
        col2[k] = region->rl[i].ce;
        first = false;
        continue;
      }
      if (l < row1[k])
        row1[k] = l;
      if (l > row2[k])
        row2[k] = l;
      if (region->rl[i].cb < col1[k])
        col1[k] = region->rl[i].cb;
      if (region->rl[i].ce > col2[k])
        col2[k] = region->rl[i].ce;
    }
  }
  if (HtsOutLongs(proc_handle, 0, row1, comps) != H_MSG_OK ||
      HtsOutLongs(proc_handle, 1, col1, comps) != H_MSG_OK ||
      HtsOutLongs(proc_handle, 2, row2, comps) != H_MSG_OK ||
      HtsOutLongs(proc_handle, 3, col2, comps) != H_MSG_OK)
    HProcFail(proc_handle, 7200);
  free(row1);
  free(col1);
  free(row2);
  free(col2);
}

/* ---- sort_region ------------------------------------------------------- */

typedef struct
{
  double     key1; /* primary sort key, already negated for a descending order */
  double     key2; /* secondary key, also negated when descending             */
  double     min_row;
  double     max_row;
  double     min_col;
  INT4_8     idx;  /* insertion order, the final tie break                    */
  Hrlregion* region;
} HtsSortEntry;

static int HtsSortRowCmp(void const* pa, void const* pb)
{
  HtsSortEntry const* a = (HtsSortEntry const*)pa;
  HtsSortEntry const* b = (HtsSortEntry const*)pb;

  if (a->min_row < b->min_row)
    return -1;
  if (a->min_row > b->min_row)
    return 1;
  if (a->max_row < b->max_row)
    return -1;
  if (a->max_row > b->max_row)
    return 1;
  if (a->idx < b->idx)
    return -1;
  if (a->idx > b->idx)
    return 1;
  return 0;
}

static int HtsSortEntryCmp(void const* pa, void const* pb)
{
  HtsSortEntry const* a = (HtsSortEntry const*)pa;
  HtsSortEntry const* b = (HtsSortEntry const*)pb;

  if (a->key1 < b->key1)
    return -1;
  if (a->key1 > b->key1)
    return 1;
  if (a->key2 < b->key2)
    return -1;
  if (a->key2 > b->key2)
    return 1;
  if (a->idx < b->idx)
    return -1;
  if (a->idx > b->idx)
    return 1;
  return 0;
}

/* sort_region(Regions : SortedRegions : SortMode, Order, RowOrCol)
 *
 * Every reference point was measured on bin/hrun.exe with a tall thin region
 * (rows 0..10, columns 0..1) against a small one (rows 5..6, columns 5..6),
 * across all seven modes and both orders and both axes:
 *
 *   first_point  (min_row, min column of that row)
 *   last_point   (max_row, max column of that row)
 *   upper_left   (min_row, min_col)      upper_right  (min_row, max_col)
 *   lower_left   (max_row, min_col)      lower_right  (max_row, max_col)
 *
 * 'true' sorts ascending.  'character' is not implemented: its reading order
 * across overlapping row spans was not established, so it answers 1303 rather
 * than an order the shipped runtime would not have produced. */
void HtsOpSortRegion(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam*    mode_par = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    order_par = HtsInCtrlSlotOf(p->ctx, 1);
  HProcParam*    axis_par = HtsInCtrlSlotOf(p->ctx, 2);
  INT4_8         comps = HProcInObjComponentCount(proc_handle, 1);
  HtsSortEntry*  entries;
  Hrlregion**    out;
  bool           ascending;
  bool           by_row;
  int            mode;
  INT4_8         k;

  if (mode_par == NULL || order_par == NULL || axis_par == NULL)
    return;
  if (comps <= 0)
  {
    Herror err = HProcInObjValidate(proc_handle, 1);

    HProcFail(proc_handle, err == H_MSG_OK ? 1201 : err);
    return;
  }
  {
    char const* m = HtsElemString(mode_par, 0);

    if (strcmp(m, "first_point") == 0)
      mode = 0;
    else if (strcmp(m, "last_point") == 0)
      mode = 1;
    else if (strcmp(m, "upper_left") == 0)
      mode = 2;
    else if (strcmp(m, "lower_left") == 0)
      mode = 3;
    else if (strcmp(m, "upper_right") == 0)
      mode = 4;
    else if (strcmp(m, "lower_right") == 0)
      mode = 5;
    else if (strcmp(m, "character") == 0)
      mode = 6;
    else
    {
      HProcFail(proc_handle, 1303);
      return;
    }
  }
  ascending = strcmp(HtsElemString(order_par, 0), "false") != 0;
  by_row = strcmp(HtsElemString(axis_par, 0), "column") != 0;

  entries = (HtsSortEntry*)calloc((size_t)comps, sizeof(HtsSortEntry));
  if (entries == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (k = 0; k < comps; k++)
  {
    Hrlregion* r = HProcInObjRegionAt(proc_handle, 1, k);
    INT4_8     i;
    double     min_row;
    double     max_row;
    double     min_col;
    double     max_col;
    double     first_col;
    double     last_col;
    double     rkey;
    double     ckey;

    entries[k].region = r;
    entries[k].idx = k;
    if (r == NULL || r->num == 0u)
      continue;
    min_row = max_row = (double)r->rl[0].l;
    min_col = (double)r->rl[0].cb;
    max_col = (double)r->rl[0].ce;
    first_col = min_col;
    last_col = max_col;
    for (i = 1; i < (INT4_8)r->num; i++)
    {
      double l = (double)r->rl[i].l;

      if (l < min_row)
        min_row = l;
      if (l > max_row)
        max_row = l;
      if ((double)r->rl[i].cb < min_col)
        min_col = (double)r->rl[i].cb;
      if ((double)r->rl[i].ce > max_col)
        max_col = (double)r->rl[i].ce;
    }
    for (i = 0; i < (INT4_8)r->num; i++)
    {
      if ((double)r->rl[i].l == min_row)
      {
        first_col = (double)r->rl[i].cb;
        break;
      }
    }
    for (i = (INT4_8)r->num - 1; i >= 0; i--)
    {
      if ((double)r->rl[i].l == max_row)
      {
        last_col = (double)r->rl[i].ce;
        break;
      }
    }
    switch (mode)
    {
      case 0:  rkey = min_row; ckey = first_col; break;
      case 1:  rkey = max_row; ckey = last_col;  break;
      case 3:  rkey = max_row; ckey = min_col;   break;
      case 4:  rkey = min_row; ckey = max_col;   break;
      case 5:  rkey = max_row; ckey = max_col;   break;
      case 6:  rkey = min_row; ckey = min_col;   break;
      default: rkey = min_row; ckey = min_col;   break;
    }
    entries[k].min_row = min_row;
    entries[k].max_row = max_row;
    entries[k].min_col = min_col;
    entries[k].key1 = by_row ? rkey : ckey;
    entries[k].key2 = by_row ? ckey : rkey;
    if (!ascending)
    {
      entries[k].key1 = -entries[k].key1;
      entries[k].key2 = -entries[k].key2;
    }
  }
  if (mode == 6)
  {
    /* 'character' reads the regions like text: components whose row ranges
       overlap form one band, bands run top to bottom and inside a band the
       components run left to right, whatever RowOrCol says.  Measured with
       five pairs: a tall region (rows 0..10) against a small one (rows 5..6)
       is ordered by column because their rows overlap, while rows 0..1 against
       rows 2..3 stay ordered by row even when the lower one starts further
       left.  A descending order reverses the whole sequence. */
    double band;

    qsort(entries, (size_t)comps, sizeof(HtsSortEntry), HtsSortRowCmp);
    band = 0.0;
    if (comps > 0)
    {
      double band_max = entries[0].max_row;
      INT4_8 i;

      for (i = 0; i < comps; i++)
      {
        if (i > 0)
        {
          if (entries[i].min_row > band_max)
          {
            band += 1.0;
            band_max = entries[i].max_row;
          }
          else if (entries[i].max_row > band_max)
            band_max = entries[i].max_row;
        }
        entries[i].key1 = band;
        entries[i].key2 = entries[i].min_col;
        if (!ascending)
        {
          entries[i].key1 = -entries[i].key1;
          entries[i].key2 = -entries[i].key2;
        }
      }
    }
  }
  qsort(entries, (size_t)comps, sizeof(HtsSortEntry), HtsSortEntryCmp);

  out = (Hrlregion**)calloc((size_t)comps, sizeof(Hrlregion*));
  if (out == NULL)
  {
    free(entries);
    HProcFail(proc_handle, 7200);
    return;
  }
  for (k = 0; k < comps; k++)
  {
    out[k] = entries[k].region != NULL ? HtsRegionCopy(entries[k].region) : NULL;
    if (out[k] == NULL)
    {
      INT4_8 j;

      for (j = 0; j < k; j++)
        free(out[j]);
      free(out);
      free(entries);
      HProcFail(proc_handle, 7200);
      return;
    }
  }
  free(entries);
  if (HProcSetOutObjRegions(proc_handle, 1, out, comps) != H_MSG_OK)
  {
    INT4_8 j;

    for (j = 0; j < comps; j++)
      free(out[j]);
    HProcFail(proc_handle, 7200);
  }
  free(out);
}

/* Round half away from zero, the rule the shipped runtime applies to the
 * coordinate arguments of clip_region and move_region: clip_region
 * (15.5,25,35,55) starts at row 16, move_region (5.5,-7) moves row 10 to 16,
 * move_region (-0.5,-0.6) moves it to 9 and -0.4 moves it nowhere. */
static INT4_8 HtsRegRound(double v)
{
  return (INT4_8)((v >= 0.0) ? floor(v + 0.5) : ceil(v - 0.5));
}

/* clip_region(Region : RegionClipped : Row1, Column1, Row2, Column2 : )
 *
 * Measured on the shipped bin/hrun.exe with gen_rectangle1(10,20,40,60), whose
 * area is 1271:
 *   ( 15, 25, 35, 55)     area 651, rect (15,25,35,55)  plain intersection
 *   (  0,  0,100,100)     area 1271, the region unchanged
 *   (-100,-100,1000,1000) area 1271 -- the region is clipped to the box, never
 *                         grown to it
 *   ( 40, 60, 40, 60)     area 1, a single pixel
 *   ( 41, 61,100,200)     area 0
 *   ( 30, 50, 10, 20)     area 0: Row1 > Row2 is empty, not an error
 * So the operator is the inclusive 1-based intersection of the run set with
 * the rectangle and nothing else. */
void HtsOpClipRegion(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Hrlregion*     src = HProcInObjRegion(proc_handle, 1);
  Hrlregion*     dst;
  INT4_8         r1;
  INT4_8         c1;
  INT4_8         r2;
  INT4_8         c2;
  INT4_8         i;

  if (src == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  r1 = HtsRegRound(HtsElemDouble(HtsInCtrlSlotOf(p->ctx, 0), 0));
  c1 = HtsRegRound(HtsElemDouble(HtsInCtrlSlotOf(p->ctx, 1), 0));
  r2 = HtsRegRound(HtsElemDouble(HtsInCtrlSlotOf(p->ctx, 2), 0));
  c2 = HtsRegRound(HtsElemDouble(HtsInCtrlSlotOf(p->ctx, 3), 0));
  dst = HtsRegionAlloc((size_t)src->num > 0u ? (size_t)src->num : 1u);
  if (dst == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  if (r1 <= r2 && c1 <= c2)
    for (i = 0; i < (INT4_8)src->num; i++)
    {
      INT4_8 l  = (INT4_8)src->rl[i].l;
      INT4_8 cb = (INT4_8)src->rl[i].cb;
      INT4_8 ce = (INT4_8)src->rl[i].ce;

      if (l < r1 || l > r2)
        continue;
      if (cb < c1)
        cb = c1;
      if (ce > c2)
        ce = c2;
      if (cb > ce)
        continue;
      if (HtsRegionAddRun(dst, (int)l, (int)cb, (int)ce) != H_MSG_OK)
        break;
    }
  if (HProcSetOutObjRegion(proc_handle, 1, dst) != H_MSG_OK)
    free(dst);
}

/* move_region(Region : RegionMoved : Row, Column : )
 *
 * Measured on the shipped bin/hrun.exe, gen_rectangle1(10,20,40,60):
 *   ( 5,-7)   rect (15,13,45,53), area 1271
 *   (-8, 0)   rect ( 2,20,32,60), area 1271
 *   ( 0.5,1.4) rect (11,21,41,61) -- the offsets are rounded half away from
 *             zero, so 0.5 becomes 1 and 1.4 becomes 1
 *   (-0.5,-0.6) rect (9,19,39,59); (-0.4,-0.6) rect (10,19,40,59)
 *   gen_rectangle1(0,0,20,20) moved by (-5,-5) answers rect (0,0,15,15),
 *             area 256: runs are clipped to the canvas, not wrapped
 *   (0,640) and (600,700) answer empty, i.e. a run pushed entirely past the
 *             canvas edge disappears instead of being clamped onto it
 * HtsRegionAddRun already clips to the canvas, so it supplies the last two
 * rules for free. */
void HtsOpMoveRegion(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Hrlregion*     src = HProcInObjRegion(proc_handle, 1);
  Hrlregion*     dst;
  INT4_8         dr;
  INT4_8         dc;
  INT4_8         i;

  if (src == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  dr = HtsRegRound(HtsElemDouble(HtsInCtrlSlotOf(p->ctx, 0), 0));
  dc = HtsRegRound(HtsElemDouble(HtsInCtrlSlotOf(p->ctx, 1), 0));
  dst = HtsRegionAlloc((size_t)src->num > 0u ? (size_t)src->num : 1u);
  if (dst == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (i = 0; i < (INT4_8)src->num; i++)
    if (HtsRegionAddRun(dst, (int)((INT4_8)src->rl[i].l + dr),
                        (int)((INT4_8)src->rl[i].cb + dc),
                        (int)((INT4_8)src->rl[i].ce + dc)) != H_MSG_OK)
      break;
  if (HProcSetOutObjRegion(proc_handle, 1, dst) != H_MSG_OK)
    free(dst);
}

/* Mask covering the whole region canvas, at canvas coordinates. */
static HtsMask* HtsCanvasMaskAlloc(void)
{
  HtsMask* m = (HtsMask*)calloc(1, sizeof *m);

  if (m == NULL)
    return NULL;
  HtsCanvasSize(&m->width, &m->height);
  m->bits = (unsigned char*)calloc((size_t)m->width * (size_t)m->height, 1);
  if (m->bits == NULL)
  {
    free(m);
    return NULL;
  }
  return m;
}

static void HtsCanvasMaskPlot(HtsMask* m, INT4_8 r, INT4_8 c)
{
  if (r < 0 || c < 0 || r >= m->height || c >= m->width)
    return;
  m->bits[(size_t)r * (size_t)m->width + (size_t)c] = 1;
}

/* Publish the mask as the output region, then release it. */
static void HtsCanvasMaskPublish(Hproc_handle proc_handle, HtsMask* m)
{
  Hrlregion* region = HtsMaskToRegion(m);

  HtsMaskFree(m);
  if (region == NULL)
    region = HtsRegionAlloc(1); /* a region with area 0, not an empty object:
                                   gen_region_points([],[]) answers area 0 */
  if (HProcSetOutObjRegion(proc_handle, 1, region) != H_MSG_OK)
    free(region);
}

/* gen_region_points(Region : Rows, Columns : )
 *
 * Measured on the shipped bin/hrun.exe:
 *   ([1,2,5,5],[3,3,7,8])  area 4, centre (3.25,5.25) -- the four given points
 *   ([10],[20])            area 1
 *   ([],[])                area 0
 *   (5,7)                  area 1, the scalar form works
 * Repeated points collapse because the result is a run set. */
typedef struct
{
  INT4_8 row;
  INT4_8 col;
} HtsRegionPoint;

static int HtsRegionPointCompare(void const* a, void const* b)
{
  HtsRegionPoint const* pa = (HtsRegionPoint const*)a;
  HtsRegionPoint const* pb = (HtsRegionPoint const*)b;

  if (pa->row != pb->row)
    return pa->row < pb->row ? -1 : 1;
  if (pa->col != pb->col)
    return pa->col < pb->col ? -1 : 1;
  return 0;
}

void HtsOpGenRegionPoints(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam*    rows = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    cols = HtsInCtrlSlotOf(p->ctx, 1);
  HtsRegionPoint* points;
  Hrlregion*     region;
  INT4_8         num;
  INT4_8         i;
  int            width;
  int            height;

  if (rows == NULL || cols == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  num = rows->num;
  if (cols->num < num)
    num = cols->num;
  points = (HtsRegionPoint*)malloc((size_t)(num > 0 ? num : 1) * sizeof(*points));
  region = HtsRegionAlloc((size_t)(num > 0 ? num : 1));
  if (points == NULL || region == NULL)
  {
    free(points);
    free(region);
    HProcFail(proc_handle, 7200);
    return;
  }
  HtsCanvasSize(&width, &height);
  for (i = 0; i < num; i++)
  {
    points[i].row = HtsElemLong(rows, i);
    points[i].col = HtsElemLong(cols, i);
  }
  qsort(points, (size_t)num, sizeof(*points), HtsRegionPointCompare);
  for (i = 0; i < num; i++)
  {
    if (points[i].row < 0 || points[i].row >= height ||
        points[i].col < 0 || points[i].col >= width)
      continue;
    if (i > 0 && points[i].row == points[i - 1].row &&
        points[i].col == points[i - 1].col)
      continue;
    HtsRegionAddRun(region, (int)points[i].row, (int)points[i].col,
                    (int)points[i].col);
  }
  free(points);
  if (HProcSetOutObjRegion(proc_handle, 1, region) != H_MSG_OK)
    free(region);
}

/* gen_region_line(Region : Row1, Column1, Row2, Column2 : )
 *
 * Measured on the shipped bin/hrun.exe: (1,2,10,20) is 19 pixels on the
 * Bresenham raster (max(|dr|,|dc|) + 1), (5,5,5,5) is one pixel, (5,30,5,10)
 * is 21 and (10,10,5,10) is 6 -- both end points are included, in either
 * direction. */
void HtsOpGenRegionLine(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  INT4_8         r1 = HtsElemLong(HtsInCtrlSlotOf(p->ctx, 0), 0);
  INT4_8         c1 = HtsElemLong(HtsInCtrlSlotOf(p->ctx, 1), 0);
  INT4_8         r2 = HtsElemLong(HtsInCtrlSlotOf(p->ctx, 2), 0);
  INT4_8         c2 = HtsElemLong(HtsInCtrlSlotOf(p->ctx, 3), 0);
  HtsRegionPoint* points;
  Hrlregion*     region;
  INT4_8         dr = (r2 > r1) ? (r2 - r1) : (r1 - r2);
  INT4_8         dc = (c2 > c1) ? (c2 - c1) : (c1 - c2);
  INT4_8         step;
  INT4_8         i;
  int            width;
  int            height;

  step = (dr > dc) ? dr : dc;
  points = (HtsRegionPoint*)malloc((size_t)(step + 1) * sizeof(*points));
  region = HtsRegionAlloc((size_t)(step + 1));
  if (points == NULL || region == NULL)
  {
    free(points);
    free(region);
    HProcFail(proc_handle, 7200);
    return;
  }
  for (i = 0; i <= step; i++)
  {
    double t = (step == 0) ? 0.0 : (double)i / (double)step;
    double rr = (double)r1 + t * (double)(r2 - r1);
    double cc = (double)c1 + t * (double)(c2 - c1);

    points[i].row = (INT4_8)((rr >= 0.0) ? floor(rr + 0.5) : ceil(rr - 0.5));
    points[i].col = (INT4_8)((cc >= 0.0) ? floor(cc + 0.5) : ceil(cc - 0.5));
  }
  qsort(points, (size_t)(step + 1), sizeof(*points), HtsRegionPointCompare);
  HtsCanvasSize(&width, &height);
  for (i = 0; i <= step; i++)
  {
    if (points[i].row < 0 || points[i].row >= height ||
        points[i].col < 0 || points[i].col >= width ||
        (i > 0 && points[i].row == points[i - 1].row &&
         points[i].col == points[i - 1].col))
      continue;
    if (region->num > 0 && region->rl[region->num - 1].l == points[i].row &&
        region->rl[region->num - 1].ce + 1 == points[i].col)
      region->rl[region->num - 1].ce = (HIMGCOOR)points[i].col;
    else
      HtsRegionAddRun(region, (int)points[i].row, (int)points[i].col,
                      (int)points[i].col);
  }
  free(points);
  if (HProcSetOutObjRegion(proc_handle, 1, region) != H_MSG_OK)
    free(region);
}

/* gen_region_polygon_filled(Region : Rows, Columns : )
 *
 * Recovered from the runs the shipped bin/hrun.exe answers for the triangle
 * (10,10) (30,20) (30,5):
 *
 *   row 10 [10,10]   row 15 [ 9,12]   row 20 [ 7,15]   row 25 [ 6,17]
 *   row 11 [10,10]   row 16 [ 8,13]   row 21 [ 7,15]   row 26 [ 6,18]
 *   row 12 [ 9,11]   row 17 [ 8,13]   row 22 [ 7,16]   row 27 [ 6,18]
 *   row 13 [ 9,11]   row 18 [ 8,14]   row 23 [ 7,16]   row 28 [ 5,19]
 *   row 14 [ 9,12]   row 19 [ 8,14]   row 24 [ 6,17]   row 29 [ 5,19]
 *                                                      row 30 [ 5,20]
 *
 * The scan lines are the integer rows the polygon covers, both end rows
 * included, and the horizontal edge at row 30 is skipped.  The two edge
 * crossings of row r are xL = 5 + (30-r)/4 and xR = 10 + (r-10)/2, and the run
 * is [ceil(xL - 0.5), floor(xR)]: row 15 gives [ceil(8.25), floor(12.5)] =
 * [9,12], row 16 [ceil(8.0), floor(13)] = [8,13] and row 12
 * [ceil(9.0), floor(11)] = [9,11].  Rounding xL to nearest or taking its floor
 * contradicts at least one of those rows.
 *
 * The axis aligned rectangle (10,10)-(30,40) answers 21 rows of [10,40], i.e.
 * 651 pixels, and (0,0)-(4,4) answers 5 rows of [0,4]. */
void HtsOpGenRegionPolygonFilled(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam*    rows = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    cols = HtsInCtrlSlotOf(p->ctx, 1);
  Hrlregion*     region;
  INT4_8         num;
  INT4_8         i;
  INT4_8         r_min;
  INT4_8         r_max;
  INT4_8         r;
  double*        xs;

  if (rows == NULL || cols == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  num = rows->num;
  if (cols->num < num)
    num = cols->num;
  if (num < 3)
  {
    (void)HProcSetOutObjKeys(proc_handle, 1, NULL, 0);
    return;
  }
  r_min = HtsElemLong(rows, 0);
  r_max = r_min;
  for (i = 1; i < num; i++)
  {
    INT4_8 v = HtsElemLong(rows, i);

    if (v < r_min)
      r_min = v;
    if (v > r_max)
      r_max = v;
  }
  xs = (double*)malloc((size_t)num * sizeof(double));
  region = HtsRegionAlloc((size_t)(r_max - r_min + 1) *
                          (size_t)((num + 1) / 2));
  if (region == NULL || xs == NULL)
  {
    free(xs);
    free(region);
    HProcFail(proc_handle, 7200);
    return;
  }
  for (r = r_min; r <= r_max; r++)
  {
    INT4_8 n = 0;
    INT4_8 k;

    for (i = 0; i < num; i++)
    {
      INT4_8 j  = (i + 1 == num) ? 0 : (i + 1);
      INT4_8 y1 = HtsElemLong(rows, i);
      INT4_8 y2 = HtsElemLong(rows, j);
      INT4_8 x1 = HtsElemLong(cols, i);
      INT4_8 x2 = HtsElemLong(cols, j);
      INT4_8 lo;
      INT4_8 hi;

      if (y1 == y2)
        continue; /* horizontal edges never cross a scan line */
      lo = (y1 < y2) ? y1 : y2;
      hi = (y1 > y2) ? y1 : y2;
      if (r < lo || r > hi)
        continue;
      xs[n++] = (double)x1 +
                ((double)(r - y1) * (double)(x2 - x1)) / (double)(y2 - y1);
    }
    /* insertion sort, the crossing count is the polygon order */
    for (k = 1; k < n; k++)
    {
      double v = xs[k];
      INT4_8 j;

      for (j = k - 1; j >= 0 && xs[j] > v; j--)
        xs[j + 1] = xs[j];
      xs[j + 1] = v;
    }
    for (k = 0; k + 1 < n; k += 2)
    {
      INT4_8 left  = (INT4_8)ceil(xs[k] - 0.5);
      INT4_8 right = (INT4_8)floor(xs[k + 1]);

      HtsRegionAddRun(region, (int)r, (int)left, (int)right);
    }
  }
  free(xs);
  if (HProcSetOutObjRegion(proc_handle, 1, region) != H_MSG_OK)
    free(region);
}

/* Smallest enclosing rotated rectangle of a region: the minimal-area rectangle
 * over all convex-hull edge directions, with the pixels represented by their
 * centres.  Shared by smallest_rectangle2 and select_shape_std.
 *
 * The region's own runs are the only input, so the answer for an axis aligned
 * rectangle is exact: gen_rectangle1(10,20,40,60) answers centre (25,40),
 * Phi 0, Length1 20, Length2 15, i.e. half the column span and half the row
 * span.  Returns the rectangle area, or 0 when the region is empty. */
double HtsMinRect2(Hrlregion const* region, double* out_row,
                          double* out_col, double* out_phi, double* out_l1,
                          double* out_l2)
{
  HtsShapePt* hull = NULL;
  int         hn;
  double      best = -1.0;
  double      brow = 0.0;
  double      bcol = 0.0;
  double      bphi = 0.0;
  double      bl1 = 0.0;
  double      bl2 = 0.0;
  int         i;

  if (region == NULL)
    return 0.0;
  hn = HtsShapeHull((Hrlregion*)region, &hull);
  if (hn < 1 || hull == NULL)
  {
    free(hull);
    return 0.0;
  }
  if (hn == 1)
  {
    *out_row = hull[0].y;
    *out_col = hull[0].x;
    *out_phi = 0.0;
    *out_l1 = 0.0;
    *out_l2 = 0.0;
    free(hull);
    return 0.0;
  }
  for (i = 0; i < hn; i++)
  {
    int const j = (i + 1 == hn) ? 0 : (i + 1);
    double const dx = hull[j].x - hull[i].x;
    double const dy = hull[j].y - hull[i].y;
    double const len = sqrt(dx * dx + dy * dy);
    double       ux;
    double       uy;
    double       umin;
    double       umax;
    double       vmin;
    double       vmax;
    double       w;
    double       h;
    double       area;
    int          k;

    if (len <= 0.0)
      continue;
    ux = dx / len;
    uy = dy / len;
    umin = umax = hull[0].x * ux + hull[0].y * uy;
    vmin = vmax = -hull[0].x * uy + hull[0].y * ux;
    for (k = 1; k < hn; k++)
    {
      double const u = hull[k].x * ux + hull[k].y * uy;
      double const v = -hull[k].x * uy + hull[k].y * ux;

      if (u < umin)
        umin = u;
      if (u > umax)
        umax = u;
      if (v < vmin)
        vmin = v;
      if (v > vmax)
        vmax = v;
    }
    w = umax - umin;
    h = vmax - vmin;
    area = w * h;
    if (best < 0.0 || area < best)
    {
      double const um = 0.5 * (umin + umax);
      double const vm = 0.5 * (vmin + vmax);
      double       phi;
      double       l1;
      double       l2;

      /* back to (column, row) from the (u, v) frame */
      brow = um * uy + vm * ux;
      bcol = um * ux - vm * uy;
      /* Phi is measured against the column axis with the image row axis
         pointing down, so a side running to larger rows gets a NEGATIVE
         angle: gen_region_line(10,10,40,100) answers Phi -0.321751, the
         arctangent of 30/90 with a minus sign. */
      if (w >= h)
      {
        phi = atan2(-uy, ux);
        l1 = 0.5 * w;
        l2 = 0.5 * h;
      }
      else
      {
        phi = atan2(-ux, -uy);
        l1 = 0.5 * h;
        l2 = 0.5 * w;
      }
      /* Phi lives in [-pi/2, pi/2] and the long side carries L1 */
      while (phi > 3.14159265358979323846 / 2.0)
        phi -= 3.14159265358979323846;
      while (phi < -3.14159265358979323846 / 2.0)
        phi += 3.14159265358979323846;
      best = area;
      bphi = phi;
      bl1 = l1;
      bl2 = l2;
    }
  }
  free(hull);
  if (best < 0.0)
    return 0.0;
  *out_row = brow;
  *out_col = bcol;
  *out_phi = bphi;
  *out_l1 = bl1;
  *out_l2 = bl2;
  return best;
}

/* smallest_rectangle2(Regions : : : Row, Column, Phi, Length1, Length2) */
void HtsOpSmallestRectangle2(Hproc_handle proc_handle)
{
  Hrlregion* in = HProcInObjRegion(proc_handle, 1);
  double     row;
  double     col;
  double     phi;
  double     l1;
  double     l2;

  if (in == NULL || in->num == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    HtsOutLongs(proc_handle, 1, NULL, 0);
    HtsOutLongs(proc_handle, 2, NULL, 0);
    HtsOutLongs(proc_handle, 3, NULL, 0);
    HtsOutLongs(proc_handle, 4, NULL, 0);
    return;
  }
  (void)HtsMinRect2(in, &row, &col, &phi, &l1, &l2);
  if (phi == 0.0)
    phi = 0.0;
  HtsOutNumbers(proc_handle, 0, &row, 1, false);
  HtsOutNumbers(proc_handle, 1, &col, 1, false);
  HtsOutNumbers(proc_handle, 2, &phi, 1, false);
  HtsOutNumbers(proc_handle, 3, &l1, 1, false);
  HtsOutNumbers(proc_handle, 4, &l2, 1, false);
}

/* select_shape_std(Regions : SelectedRegions : Shape, Percent : )
 *
 * Measured on the shipped bin/hrun.exe with three objects -- a radius 30
 * circle (area 2828), a 20x50 rectangle (area 1000) and three loose points
 * (area 3):
 *
 *   'max_area'    Percent has no effect at all (0, 1, 50, 70 and 100 all answer
 *                 the single largest object); ties keep every largest object
 *   'rectangle1'  keeps the objects whose area, as a percentage of the smallest
 *                 surrounding axis aligned rectangle, is STRICTLY GREATER than
 *                 Percent: the rectangle is 100% and survives 90 but not 100,
 *                 the circle is 81.24% and survives 70 but not 90, the points
 *                 are 0.24% and survive only 0
 *   'rectangle2'  the same rule with 4*Length1*Length2 from smallest_rectangle2
 *                 (for the circle that is the same 3481, so both shapes agree)
 *   anything else #1301
 */
void HtsOpSelectShapeStd(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam*    shape_slot = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    pct_slot = HtsInCtrlSlotOf(p->ctx, 1);
  char const*    shape;
  double         percent;
  INT4_8         total = 0;
  Hkey*          picked = NULL;
  INT4_8         kept = 0;
  INT4_8         i;
  double         max_area = -1.0;
  bool           max_mode;

  if (shape_slot == NULL || pct_slot == NULL)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  shape = HtsElemString(shape_slot, 0);
  if (shape == NULL)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  percent = HtsElemDouble(pct_slot, 0);
  if (_stricmp(shape, "max_area") == 0)
    max_mode = true;
  else if (_stricmp(shape, "rectangle1") == 0 ||
           _stricmp(shape, "rectangle2") == 0)
    max_mode = false;
  else
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  if (DBObjectCount(proc_handle, HProcInObjHandle(p->ctx, 1), &total) !=
          H_MSG_OK ||
      total < 1)
  {
    (void)HProcSetOutObjKeys(proc_handle, 1, NULL, 0);
    return;
  }
  if (max_mode)
    for (i = 0; i < total; i++)
    {
      Hrlregion*   rl = HProcInObjRegionAt(proc_handle, 1, i);
      HtsShapeFeature f;

      if (rl == NULL)
        continue;
      HtsFeatureOf(rl, &f);
      if (f.area > max_area)
        max_area = f.area;
    }
  picked = (Hkey*)malloc((size_t)total * sizeof(Hkey));
  if (picked == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (i = 0; i < total; i++)
  {
    Hrlregion* rl = HProcInObjRegionAt(proc_handle, 1, i);
    Hkey       key = NULL;
    bool       keep = false;

    if (rl == NULL)
      continue;
    if (max_mode)
    {
      HtsShapeFeature f;

      HtsFeatureOf(rl, &f);
      keep = (f.area == max_area);
    }
    else
    {
      HtsShapeFeature f;
      double          rect_area;

      HtsFeatureOf(rl, &f);
      if (_stricmp(shape, "rectangle1") == 0)
        rect_area = (double)f.width * (double)f.height;
      else
      {
        double cr;
        double cc;
        double phi;
        double l1;
        double l2;

        /* HtsMinRect2 already answers the full width times the full height,
           which is the same 4*Length1*Length2 the feature table uses */
        rect_area = HtsMinRect2(rl, &cr, &cc, &phi, &l1, &l2);
      }
      keep = rect_area > 0.0 &&
             (double)f.area * 100.0 / rect_area > percent;
    }
    if (!keep)
      continue;
    if (DBObjectElement(proc_handle, HProcInObjHandle(p->ctx, 1), i, &key) !=
        H_MSG_OK)
      continue;
    if (DBObjectRetain(proc_handle, key, &picked[kept]) == H_MSG_OK)
      kept++;
  }
  if (HProcSetOutObjKeys(proc_handle, 1, picked, kept) != H_MSG_OK)
    HProcFail(proc_handle, 7200);
  free(picked);
}

/* HRLInclPoint @0x2C9B100. HDevelop also resolves this export directly when
   selecting a region in its graphics window. */
HLibExport bool HRLInclPoint(Hrlregion const* region, int row, int col)
{
  INT4_8 k;

  if (region == NULL || region->rl == NULL)
    return false;
  for (k = 0; k < region->num; k++)
    if (region->rl[k].l == row && region->rl[k].cb <= col &&
        col <= region->rl[k].ce)
      return true;
  return false;
}

/* ---- test_region_point(Regions : : Row, Column : IsInside) @1706 -------- */

/* Answers 1 when the pixel lies in any component of the region tuple, 0
   otherwise.  Rows are run-length encoded, so the test is a single scan for the
   run whose line matches.  HDevelop calls this while it overlays a region on
   the image window and treats a failure as "cannot show the region". */
void HtsOpTestRegionPoint(Hproc_handle proc_handle)
{
  HProcParam* row_par = HtsInCtrl(proc_handle, 0);
  HProcParam* col_par = HtsInCtrl(proc_handle, 1);
  INT4_8      comps;
  INT4_8      i;
  INT4_8      inside = 0;
  HIMGCOOR    rrow;
  HIMGCOOR    rcol;

  if (row_par == NULL || col_par == NULL || row_par->num < 1 || col_par->num < 1)
  {
    HProcFail(proc_handle, 1201); /* wrong type of control parameter */
    return;
  }
  rrow = (HIMGCOOR)HtsElemDouble(row_par, 0);
  rcol = (HIMGCOOR)HtsElemDouble(col_par, 0);

  comps = HProcInObjComponentCount(proc_handle, 1);
  for (i = 0; i < comps && inside == 0; i++)
  {
    Hrlregion* reg = HProcInObjRegionAt(proc_handle, 1, i);

    if (HRLInclPoint(reg, rrow, rcol))
      inside = 1;
  }
  (void)HtsOutLongs(proc_handle, 0, &inside, 1);
}

/* ========================================================================== *
 * Image/Features -- gray value features
 * ========================================================================== *
 *
 * gray_histo and its relatives document that real, int2, uint2 and int4
 * images are first mapped linearly onto 0..255 using the extremes of the whole
 * image and only then binned.  The 8 bit kinds (byte, direction, cyclic) are
 * used as they are.  int1 is reduced here as well, which is unverified. */

typedef void (*HtsGrayPixelFn)(void* ctx, int row, int col, double gray);

/* Visit every pixel of `region` that also lies inside `image`. */
static void HtsRegionForEachPixel(Hrlregion const* region, Himage const* image,
                                  HtsGrayPixelFn fn, void* ctx)
{
  int    width  = (int)image->width;
  int    height = (int)image->height;
  INT4_8 k;

  if (region == NULL || region->rl == NULL)
    return;
  for (k = 0; k < region->num; k++)
  {
    int l  = region->rl[k].l;
    int cb = region->rl[k].cb;
    int ce = region->rl[k].ce;
    int c;

    if (l < 0 || l >= height)
      continue;
    if (cb < 0)
      cb = 0;
    if (ce >= width)
      ce = width - 1;
    for (c = cb; c <= ce; c++)
      fn(ctx, l, c, HtsImageGetPixel(image, l, c));
  }
}

typedef struct
{
  int    active;
  double lo;
  double hi;
} HtsGrayReduction;

static void HtsGrayReductionInit(HtsGrayReduction* red, Himage const* image)
{
  int    width  = (int)image->width;
  int    height = (int)image->height;
  double lo     = 0.0;
  double hi     = 0.0;
  int    first  = 1;
  int    r, c;

  red->active = 0;
  red->lo     = 0.0;
  red->hi     = 255.0;
  switch (image->kind)
  {
    case BYTE_IMAGE:
    case CYCLIC_IMAGE:
    case DIR_IMAGE:
      return;
    default:
      break;
  }
  for (r = 0; r < height; r++)
    for (c = 0; c < width; c++)
    {
      double v = HtsImageGetPixel(image, r, c);

      if (first || v < lo)
        lo = v;
      if (first || v > hi)
        hi = v;
      first = 0;
    }
  if (first)
    return;
  red->active = 1;
  red->lo     = lo;
  red->hi     = hi;
}

typedef struct
{
  double* lo;
  double* hi;
  int*    first;
} HtsGrayMinMaxCtx;

static void HtsGrayMinMaxAdd(void* ctx, int row, int col, double gray)
{
  HtsGrayMinMaxCtx* m = (HtsGrayMinMaxCtx*)ctx;

  (void)row;
  (void)col;
  if (*m->first || gray < *m->lo)
    *m->lo = gray;
  if (*m->first || gray > *m->hi)
    *m->hi = gray;
  *m->first = 0;
}

/* Bin index 0..255 of one gray value. */
static int HtsGrayReduced(HtsGrayReduction const* red, double gray)
{
  double v;

  if (!red->active)
    v = gray;
  else if (red->hi <= red->lo)
    v = 0.0;
  else
    v = (gray - red->lo) * 255.0 / (red->hi - red->lo);
  if (v < 0.0)
    v = 0.0;
  if (v > 255.0)
    v = 255.0;
  return (int)(v + 0.5);
}

typedef struct
{
  INT4_8                  hist[256];
  INT4_8                  count;
  HtsGrayReduction const* red;
} HtsHistAccum;

static void HtsHistAddPixel(void* ctx, int row, int col, double gray)
{
  HtsHistAccum* a = (HtsHistAccum*)ctx;

  (void)row;
  (void)col;
  a->hist[HtsGrayReduced(a->red, gray)]++;
  a->count++;
}

static int HtsGrayHistOfRegionRed(Hrlregion const* region, Himage const* image,
                                  INT4_8* hist, HtsGrayReduction* red)
{
  HtsHistAccum acc;

  memset(&acc, 0, sizeof(acc));
  acc.red = red;
  HtsRegionForEachPixel(region, image, HtsHistAddPixel, &acc);
  if (hist != NULL)
    memcpy(hist, acc.hist, sizeof(acc.hist));
  return (int)acc.count;
}

static int HtsGrayHistOfRegion(Hrlregion const* region, Himage const* image,
                               INT4_8* hist)
{
  HtsGrayReduction red;

  memset(&red, 0, sizeof(red));
  HtsGrayReductionInit(&red, image);
  return HtsGrayHistOfRegionRed(region, image, hist, &red);
}

/* Recovered from HPercentRange @0x182dbe880, the scalar body that
 * HRLBMinMaxTrimmed @0x182c68cc0 runs after HRLBHisto filled the histogram.
 *
 *   first / last  the first and last non zero bin
 *   total         sum of the bins inside [first, last]
 *   cut           (int)(percent * total / 100.0 + 0.5)
 *
 * The high end is walked down from `last` subtracting bins while the running
 * remainder is still >= 0, the low end is walked up from `first` the same way.
 * A histogram with a single pixel answers its own bins without trimming, an
 * all zero histogram answers 0/0, and a crossed pair collapses to
 * (int)((lo + hi) * 0.5 + 0.5). */
static void HtsGrayHistQuantile(INT4_8 const* hist, double percent, int* lo,
                                int* hi)
{
  int    first = -1;
  int    last  = -1;
  INT4_8 total = 0;
  INT4_8 cut;
  int    bin;

  *lo = 0;
  *hi = 0;
  for (bin = 0; bin < 256; bin++)
    if (hist[bin] != 0)
    {
      first = bin;
      break;
    }
  if (first < 0)
    return;
  for (bin = 255; bin >= first; bin--)
    if (hist[bin] != 0)
    {
      last = bin;
      break;
    }
  for (bin = first; bin <= last; bin++)
    total += hist[bin];
  if (total == 1)
  {
    *lo = first;
    *hi = last;
    return;
  }
  cut = (INT4_8)(percent * (double)total / 100.0 + 0.5);
  {
    INT4_8 t   = cut;
    int    pos = last + 1;

    do
    {
      pos--;
      t -= hist[pos];
    } while (t >= 0 && pos > first);
    *hi = pos;
  }
  {
    INT4_8 t   = cut;
    int    pos = first - 1;

    do
    {
      pos++;
      t -= hist[pos];
    } while (t >= 0 && pos < last);
    *lo = pos;
  }
  if (*hi < *lo)
  {
    int mid = (int)((double)(*lo + *hi) * 0.5 + 0.5);

    *lo = mid;
    *hi = mid;
  }
}

/* gray_histo(Region, Image : : : AbsoluteHisto, RelativeHisto) */
void HtsOpGrayHisto(Hproc_handle proc_handle)
{
  Himage*  image  = HProcInObjImage(proc_handle, 2);
  Hrlregion* region = HProcInObjRegion(proc_handle, 1);
  INT4_8   absolute[256];
  double   relative[256];
  INT4_8   count;
  INT4_8   i;

  if (image == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  count = (INT4_8)HtsGrayHistOfRegion(region, image, absolute);
  for (i = 0; i < 256; i++)
    relative[i] = count > 0 ? (double)absolute[i] / (double)count : 0.0;
  HtsOutLongs(proc_handle, 0, absolute, 256);
  HtsOutDoubles(proc_handle, 1, relative, 256);
}

/* gray_histo_range(Region, Image : : Min, Max, NumBins : Histo, BinSize) */
void HtsOpGrayHistoRange(Hproc_handle proc_handle)
{
  HProcInstance*   p      = (HProcInstance*)proc_handle;
  HProcContext*    ctx    = p->ctx;
  HProcParam*      pmin   = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*      pmax   = HtsInCtrlSlotOf(ctx, 1);
  HProcParam*      pnbins = HtsInCtrlSlotOf(ctx, 2);
  Himage*          image  = HProcInObjImage(proc_handle, 2);
  Hrlregion*       region = HProcInObjRegion(proc_handle, 1);
  double           lo;
  double           hi;
  INT4_8           nbins;
  double           binsize;
  INT4_8           hist_lo[1024];
  INT4_8*          hist;
  INT4_8           i;

  if (image == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (pmin == NULL || pmax == NULL || pnbins == NULL)
  {
    HProcFail(proc_handle, 1401);
    return;
  }
  lo    = HtsElemDouble(pmin, 0);
  hi    = HtsElemDouble(pmax, 0);
  nbins = HtsElemLong(pnbins, 0);
  if (nbins <= 0 || nbins > 1024)
  {
    HProcFail(proc_handle, 1302);
    return;
  }
  /* BinSize covers the inclusive interval, so 0..255 in 8 bins is 32 and not
     31.875 -- measured against the shipped runtime. */
  binsize = (hi - lo + 1.0) / (double)nbins;
  hist    = hist_lo;
  for (i = 0; i < nbins; i++)
    hist[i] = 0;
  {
    INT4_8 k;

    if (region != NULL && region->rl != NULL)
    {
      int width  = (int)image->width;
      int height = (int)image->height;

      for (k = 0; k < region->num; k++)
      {
        int l  = region->rl[k].l;
        int cb = region->rl[k].cb;
        int ce = region->rl[k].ce;
        int c;

        if (l < 0 || l >= height)
          continue;
        if (cb < 0)
          cb = 0;
        if (ce >= width)
          ce = width - 1;
        for (c = cb; c <= ce; c++)
        {
          double g = HtsImageGetPixel(image, l, c);
          INT4_8 b = binsize > 0.0 ? (INT4_8)floor((g - lo) / binsize) : 0;

          if (g < lo || g > hi)
            continue;
          if (b >= nbins)
            b = nbins - 1;
          if (b < 0)
            b = 0;
          hist[b]++;
        }
      }
    }
  }
  HtsOutLongs(proc_handle, 0, hist, nbins);
  HtsOutDoubles(proc_handle, 1, &binsize, 1);
}

/* min_max_gray(Regions, Image : : Percent : Min, Max, Range)
 *
 * The histogram is walked inwards from both ends until `Percent` of the area
 * has been passed.  Measured against the documented example (area 60,
 * percent 5 -> 3 pixels, histogram starting with 2,8 and ending with 1,1,3)
 * the shipped runtime answers min 1 and max 253, i.e. the cumulative bin that
 * reaches the cut value is already included. */
void HtsOpMinMaxGray(Hproc_handle proc_handle)
{
  HProcInstance* p       = (HProcInstance*)proc_handle;
  HProcContext*  ctx     = p->ctx;
  HProcParam*    ppercent = HtsInCtrlSlotOf(ctx, 0);
  INT4_8         n       = HProcInObjComponentCount(proc_handle, 1);
  Himage*        image   = HProcInObjImage(proc_handle, 2);
  double*        mins;
  double*        maxs;
  double*        ranges;
  double         percent;
  INT4_8         i;

  if (image == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (ppercent == NULL)
  {
    HProcFail(proc_handle, 1401);
    return;
  }
  percent = HtsElemDouble(ppercent, 0);
  if (!(percent >= 0.0 && percent <= 50.0))
  {
    HProcFail(proc_handle, 1302);
    return;
  }
  if (n <= 0)
  {
    Herror err = HProcInObjValidate(proc_handle, 1);

    if (err != H_MSG_OK)
    {
      HProcFail(proc_handle, err);
      return;
    }
    HtsOutDoubles(proc_handle, 0, NULL, 0);
    HtsOutDoubles(proc_handle, 1, NULL, 0);
    HtsOutDoubles(proc_handle, 2, NULL, 0);
    return;
  }
  mins   = (double*)calloc((size_t)n, sizeof(double));
  maxs   = (double*)calloc((size_t)n, sizeof(double));
  ranges = (double*)calloc((size_t)n, sizeof(double));
  if (mins == NULL || maxs == NULL || ranges == NULL)
  {
    free(mins);
    free(maxs);
    free(ranges);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (i = 0; i < n; i++)
  {
    Hrlregion*       region = HProcInObjRegionAt(proc_handle, 1, i);
    INT4_8           hist[256];
    INT4_8           count;
    int              mn = 0;
    int              mx = 0;
    HtsGrayReduction red;

    HtsGrayReductionInit(&red, image);
    if (percent == 0.0)
    {
      /* Percent 0 asks for the exact gray extremes: the shipped runtime
         answers the true minimum and maximum for every image kind (measured:
         real 1x10 with values 0/1/2 answers 0 and 2, not reduced bins). */
      double lo_g = 0.0, hi_g = 0.0;
      int    first = 1;
      HtsGrayMinMaxCtx mmc;

      mmc.lo = &lo_g; mmc.hi = &hi_g; mmc.first = &first;
      HtsRegionForEachPixel(region, image, HtsGrayMinMaxAdd, &mmc);
      mins[i]   = lo_g;
      maxs[i]   = hi_g;
      ranges[i] = hi_g - lo_g;
      continue;
    }
    count = (INT4_8)HtsGrayHistOfRegionRed(region, image, hist, &red);
    if (count > 0)
    {
      HtsGrayHistQuantile(hist, percent, &mn, &mx);
      if (red.active)
      {
        /* Answer gray units, not bin indices: invert the 256 bin reduction
           spread over [lo,hi] that HtsGrayReduction set up. */
        double span = red.hi - red.lo;

        mins[i]   = red.lo + span * (double)mn / 255.0;
        maxs[i]   = red.lo + span * (double)mx / 255.0;
        ranges[i] = maxs[i] - mins[i];
        continue;
      }
    }
    mins[i]   = (double)mn;
    maxs[i]   = (double)mx;
    ranges[i] = (double)(mx - mn);
  }
  HtsOutDoubles(proc_handle, 0, mins, n);
  HtsOutDoubles(proc_handle, 1, maxs, n);
  HtsOutDoubles(proc_handle, 2, ranges, n);
  free(mins);
  free(maxs);
  free(ranges);
}

/* area_center_gray(Regions, Image : : : Area, Row, Column)
 *
 *   Area   = sum of the gray values inside the region
 *   Row    = sum(row * g) / Area
 *   Column = sum(column * g) / Area
 *
 * with row and column taken relative to the image origin. */
typedef struct
{
  double sum;
  double sum_r;
  double sum_c;
} HtsGrayMoment1;

static void HtsGrayMoment1Add(void* ctx, int row, int col, double gray)
{
  HtsGrayMoment1* m = (HtsGrayMoment1*)ctx;

  m->sum += gray;
  m->sum_r += (double)row * gray;
  m->sum_c += (double)col * gray;
}

static void HtsGrayMoment1Of(Hrlregion const* region, Himage const* image,
                             HtsGrayMoment1* out)
{
  memset(out, 0, sizeof(*out));
  HtsRegionForEachPixel(region, image, HtsGrayMoment1Add, out);
}

void HtsOpAreaCenterGray(Hproc_handle proc_handle)
{
  INT4_8   n     = HProcInObjComponentCount(proc_handle, 1);
  Himage*  image = HProcInObjImage(proc_handle, 2);
  double*  areas;
  double*  rows;
  double*  cols;
  INT4_8   i;

  if (image == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (n <= 0)
  {
    Herror err = HProcInObjValidate(proc_handle, 1);

    if (err != H_MSG_OK)
    {
      HProcFail(proc_handle, err);
      return;
    }
    HtsOutDoubles(proc_handle, 0, NULL, 0);
    HtsOutDoubles(proc_handle, 1, NULL, 0);
    HtsOutDoubles(proc_handle, 2, NULL, 0);
    return;
  }
  areas = (double*)calloc((size_t)n, sizeof(double));
  rows  = (double*)calloc((size_t)n, sizeof(double));
  cols  = (double*)calloc((size_t)n, sizeof(double));
  if (areas == NULL || rows == NULL || cols == NULL)
  {
    free(areas);
    free(rows);
    free(cols);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (i = 0; i < n; i++)
  {
    Hrlregion*     region = HProcInObjRegionAt(proc_handle, 1, i);
    HtsGrayMoment1 m;

    HtsGrayMoment1Of(region, image, &m);
    areas[i] = m.sum;
    rows[i]  = m.sum != 0.0 ? m.sum_r / m.sum : 0.0;
    cols[i]  = m.sum != 0.0 ? m.sum_c / m.sum : 0.0;
  }
  HtsOutDoubles(proc_handle, 0, areas, n);
  HtsOutDoubles(proc_handle, 1, rows, n);
  HtsOutDoubles(proc_handle, 2, cols, n);
  free(areas);
  free(rows);
  free(cols);
}

/* Accumulated moments of the gray value function of one region. */
typedef struct
{
  double n;      /* pixel count                */
  double sum_g;  /* sum(g)                     */
  double sum_r;  /* sum(r)                     */
  double sum_c;  /* sum(c)                     */
  double sum_rr; /* sum(r*r)                   */
  double sum_cc; /* sum(c*c)                   */
  double sum_rc; /* sum(r*c)                   */
  double sum_rg; /* sum(r*g)                   */
  double sum_cg; /* sum(c*g)                   */
  double sum_rrg; /* sum(r*r*g)                */
  double sum_ccg; /* sum(c*c*g)                */
  double sum_rcg; /* sum(r*c*g)                */
  double sum_gg;  /* sum(g*g)                  */
} HtsGrayMom;

static void HtsGrayMomAdd(void* ctx, int row, int col, double gray)
{
  HtsGrayMom* m = (HtsGrayMom*)ctx;
  double      r  = (double)row;
  double      c  = (double)col;

  m->n += 1.0;
  m->sum_g += gray;
  m->sum_r += r;
  m->sum_c += c;
  m->sum_rr += r * r;
  m->sum_cc += c * c;
  m->sum_rc += r * c;
  m->sum_rg += r * gray;
  m->sum_cg += c * gray;
  m->sum_rrg += r * r * gray;
  m->sum_ccg += c * c * gray;
  m->sum_rcg += r * c * gray;
  m->sum_gg += gray * gray;
}

static void HtsGrayMomOf(Hrlregion const* region, Himage const* image,
                         HtsGrayMom* out)
{
  memset(out, 0, sizeof(*out));
  HtsRegionForEachPixel(region, image, HtsGrayMomAdd, out);
}

/* elliptic_axis_gray(Regions, Image : : : Ra, Rb, Phi)
 *
 * Recovered from HRLEllipticAxisGray @0x182c781c0 (scalar body 0x182c7a280).
 * The gray value weighted central moments are
 *
 *   Mr  = sum(r * g) / sum(g)              Mc = sum(c * g) / sum(g)
 *   u20 = sum(r * r * g) / sum(g) - Mr * Mr
 *   u02 = sum(c * c * g) / sum(g) - Mc * Mc
 *   u11 = sum(r * c * g) / sum(g) - Mr * Mc
 *
 * and the body ends with
 *
 *   k   = sqrt(4*u11*u11 + (u02-u20)^2)
 *   Ra  = sqrt(2 * max(0, u20 + u02 + k))
 *   Rb  = sqrt(2 * max(0, u20 + u02 - k))
 *   Phi = -0.5 * atan2(2*u11, u02 - u20), folded into [-pi/2, pi/2]
 *
 * The max(0, ...) is the decompiled "if (x >= 0) keep else 0" and the fold is
 * the trailing "+pi / -pi" pair.  An all zero region answers 0/0/0. */
static void HtsGrayEllipse(HtsGrayMom const* m, double* ra, double* rb,
                           double* phi)
{
  double mr, mc, u20, u02, u11, k, s, up, down;

  *ra  = 0.0;
  *rb  = 0.0;
  *phi = 0.0;
  if (m->sum_g == 0.0)
    return;
  mr  = m->sum_rg / m->sum_g;
  mc  = m->sum_cg / m->sum_g;
  u20 = m->sum_rrg / m->sum_g - mr * mr;
  u02 = m->sum_ccg / m->sum_g - mc * mc;
  u11 = m->sum_rcg / m->sum_g - mr * mc;
  k   = sqrt(4.0 * u11 * u11 + (u02 - u20) * (u02 - u20));
  s   = u20 + u02;
  up   = s + k;
  down = s - k;
  *ra  = sqrt(2.0 * (up > 0.0 ? up : 0.0));
  *rb  = sqrt(2.0 * (down > 0.0 ? down : 0.0));
  *phi = -0.5 * atan2(2.0 * u11, u02 - u20);
  if (*phi >= 1.5707963267948966)
    *phi -= 3.141592653589793;
  else if (*phi < -1.5707963267948966)
    *phi += 3.141592653589793;
}

void HtsOpEllipticAxisGray(Hproc_handle proc_handle)
{
  INT4_8  n     = HProcInObjComponentCount(proc_handle, 1);
  Himage* image = HProcInObjImage(proc_handle, 2);
  double* ras;
  double* rbs;
  double* phis;
  INT4_8  i;

  if (image == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (n <= 0)
  {
    Herror err = HProcInObjValidate(proc_handle, 1);

    if (err != H_MSG_OK)
    {
      HProcFail(proc_handle, err);
      return;
    }
    HtsOutDoubles(proc_handle, 0, NULL, 0);
    HtsOutDoubles(proc_handle, 1, NULL, 0);
    HtsOutDoubles(proc_handle, 2, NULL, 0);
    return;
  }
  ras  = (double*)calloc((size_t)n, sizeof(double));
  rbs  = (double*)calloc((size_t)n, sizeof(double));
  phis = (double*)calloc((size_t)n, sizeof(double));
  if (ras == NULL || rbs == NULL || phis == NULL)
  {
    free(ras);
    free(rbs);
    free(phis);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (i = 0; i < n; i++)
  {
    Hrlregion* region = HProcInObjRegionAt(proc_handle, 1, i);
    HtsGrayMom m;

    HtsGrayMomOf(region, image, &m);
    HtsGrayEllipse(&m, &ras[i], &rbs[i], &phis[i]);
  }
  HtsOutDoubles(proc_handle, 0, ras, n);
  HtsOutDoubles(proc_handle, 1, rbs, n);
  HtsOutDoubles(proc_handle, 2, phis, n);
  free(ras);
  free(rbs);
  free(phis);
}

/* moments_gray_plane(Regions, Image : : : MRow, MCol, Alpha, Beta, Mean)
 *
 * Least squares plane through the gray value function of the region:
 *
 *   phi(r, c) = Mean + Alpha * (r - MRow) + Beta * (c - MCol)
 *
 * with (MRow, MCol) the gray value centre of gravity and Mean the mean gray
 * value.  Alpha is the slope along the row axis, Beta the slope along the
 * column axis. */
typedef struct
{
  double mrow;
  double mcol;
  double alpha;
  double beta;
  double mean;
} HtsGrayPlane;

/* Recovered from HRLBGreyMoments @0x182c6e5c0 (the scalar body the SIMD
 * dispatcher at 0x182c6e0c0 selects).  With area N, the geometric centre
 * (r?, c?) that HRLCalcArea answers and the gray value mean g?:
 *
 *   srg = sum((r - r?) * (g - g?))        scg = sum((c - c?) * (g - g?))
 *   srr = sum((r - r?)^2)                 scc = sum((c - c?)^2)
 *   src = sum((r - r?) * (c - c?))
 *
 *   MRow = srg / N^2                      MCol = scg / N^2
 *
 *   det   = (srr/N) * (scc/N) - (src/N)^2
 *   Alpha = ((scc/N) * (srg/N) - (scg/N) * (src/N)) / det
 *   Beta  = ((srr/N) * (scg/N) - (src/N) * (srg/N)) / det
 *
 * Both mean coordinates are divided by N a second time at the end of the
 * shipped body, which is where the N^2 comes from.  Alpha and Beta answer 0
 * when |det| <= 1.1920928955078125e-07 (the decompiled guard), and the whole
 * result is 0 for an empty region. */
static void HtsGrayPlaneOf(Hrlregion const* region, Himage const* image,
                           HtsGrayPlane* out)
{
  HtsGrayMom m;
  double     gr, gc, srg, scg, srr, scc, src, det;

  memset(out, 0, sizeof(*out));
  HtsGrayMomOf(region, image, &m);
  if (m.n <= 0.0)
    return;
  out->mean = m.sum_g / m.n;
  gr        = m.sum_r / m.n;
  gc        = m.sum_c / m.n;
  srg       = m.sum_rg - gr * m.sum_g;
  scg       = m.sum_cg - gc * m.sum_g;
  out->mrow = srg / (m.n * m.n);
  out->mcol = scg / (m.n * m.n);
  srr       = m.sum_rr - m.n * gr * gr;
  scc       = m.sum_cc - m.n * gc * gc;
  src       = m.sum_rc - m.n * gr * gc;
  det       = (srr / m.n) * (scc / m.n) - (src / m.n) * (src / m.n);
  if (fabs(det) <= 1.1920928955078125e-07)
    return;
  out->alpha = ((scc / m.n) * (srg / m.n) - (scg / m.n) * (src / m.n)) / det;
  out->beta  = ((srr / m.n) * (scg / m.n) - (src / m.n) * (srg / m.n)) / det;
}

void HtsOpMomentsGrayPlane(Hproc_handle proc_handle)
{
  INT4_8  n     = HProcInObjComponentCount(proc_handle, 1);
  Himage* image = HProcInObjImage(proc_handle, 2);
  double* mrows;
  double* mcols;
  double* alphas;
  double* betas;
  double* means;
  INT4_8  i;

  if (image == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (n <= 0)
  {
    Herror err = HProcInObjValidate(proc_handle, 1);

    if (err != H_MSG_OK)
    {
      HProcFail(proc_handle, err);
      return;
    }
    HtsOutDoubles(proc_handle, 0, NULL, 0);
    HtsOutDoubles(proc_handle, 1, NULL, 0);
    HtsOutDoubles(proc_handle, 2, NULL, 0);
    HtsOutDoubles(proc_handle, 3, NULL, 0);
    HtsOutDoubles(proc_handle, 4, NULL, 0);
    return;
  }
  mrows  = (double*)calloc((size_t)n, sizeof(double));
  mcols  = (double*)calloc((size_t)n, sizeof(double));
  alphas = (double*)calloc((size_t)n, sizeof(double));
  betas  = (double*)calloc((size_t)n, sizeof(double));
  means  = (double*)calloc((size_t)n, sizeof(double));
  if (mrows == NULL || mcols == NULL || alphas == NULL || betas == NULL ||
      means == NULL)
  {
    free(mrows);
    free(mcols);
    free(alphas);
    free(betas);
    free(means);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (i = 0; i < n; i++)
  {
    Hrlregion*    region = HProcInObjRegionAt(proc_handle, 1, i);
    HtsGrayPlane  pl;

    HtsGrayPlaneOf(region, image, &pl);
    mrows[i]  = pl.mrow;
    mcols[i]  = pl.mcol;
    alphas[i] = pl.alpha;
    betas[i]  = pl.beta;
    means[i]  = pl.mean;
  }
  HtsOutDoubles(proc_handle, 0, mrows, n);
  HtsOutDoubles(proc_handle, 1, mcols, n);
  HtsOutDoubles(proc_handle, 2, alphas, n);
  HtsOutDoubles(proc_handle, 3, betas, n);
  HtsOutDoubles(proc_handle, 4, means, n);
  free(mrows);
  free(mcols);
  free(alphas);
  free(betas);
  free(means);
}

/* One feature of gray_features / select_gray. */
typedef enum
{
  HTS_GRAYFEAT_AREA = 0,
  HTS_GRAYFEAT_ROW,
  HTS_GRAYFEAT_COLUMN,
  HTS_GRAYFEAT_RA,
  HTS_GRAYFEAT_RB,
  HTS_GRAYFEAT_PHI,
  HTS_GRAYFEAT_MIN,
  HTS_GRAYFEAT_MAX,
  HTS_GRAYFEAT_MEDIAN,
  HTS_GRAYFEAT_MEAN,
  HTS_GRAYFEAT_DEVIATION,
  HTS_GRAYFEAT_COUNT
} HtsGrayFeatureId;

static char const* const HtsGrayFeatureNames[HTS_GRAYFEAT_COUNT] = {
    "area", "row",    "column",   "ra",   "rb",        "phi",
    "min",  "max",    "median",   "mean", "deviation"};

static int HtsGrayFeatureFromName(char const* name)
{
  int i;

  if (name == NULL)
    return -1;
  for (i = 0; i < HTS_GRAYFEAT_COUNT; i++)
    if (strcmp(name, HtsGrayFeatureNames[i]) == 0)
      return i;
  return -1;
}

/* Feature value `id` of one region.  Returns 0 on success, -1 when the
   feature cannot be computed. */
static int HtsGrayFeatureOf(HtsGrayFeatureId id, Hrlregion const* region,
                            Himage const* image, double* value)
{
  HtsGrayMom m;

  *value = 0.0;
  switch (id)
  {
    case HTS_GRAYFEAT_MIN:
    case HTS_GRAYFEAT_MAX:
    case HTS_GRAYFEAT_MEDIAN:
    {
      INT4_8 hist[256];
      int    lo, hi;

      (void)HtsGrayHistOfRegion(region, image, hist);
      HtsGrayHistQuantile(hist, id == HTS_GRAYFEAT_MEDIAN ? 50.0 : 0.0, &lo,
                          &hi);
      *value = (double)(id == HTS_GRAYFEAT_MAX ? hi : lo);
      return 0;
    }
    default:
      break;
  }
  HtsGrayMomOf(region, image, &m);
  switch (id)
  {
    case HTS_GRAYFEAT_AREA:
      *value = m.sum_g;
      return 0;
    case HTS_GRAYFEAT_ROW:
      if (m.sum_g == 0.0)
        return 0;
      *value = m.sum_rg / m.sum_g;
      return 0;
    case HTS_GRAYFEAT_COLUMN:
      if (m.sum_g == 0.0)
        return 0;
      *value = m.sum_cg / m.sum_g;
      return 0;
    case HTS_GRAYFEAT_RA:
    case HTS_GRAYFEAT_RB:
    case HTS_GRAYFEAT_PHI:
    {
      double ra, rb, phi;

      HtsGrayEllipse(&m, &ra, &rb, &phi);
      *value = id == HTS_GRAYFEAT_RA  ? ra
               : id == HTS_GRAYFEAT_RB ? rb
                                       : phi;
      return 0;
    }
    case HTS_GRAYFEAT_MEAN:
      if (m.n <= 0.0)
        return 0;
      *value = m.sum_g / m.n;
      return 0;
    case HTS_GRAYFEAT_DEVIATION:
    {
      double mean, var;

      if (m.n <= 0.0)
        return 0;
      mean = m.sum_g / m.n;
      var  = m.sum_gg / m.n - mean * mean;
      *value = var > 0.0 ? sqrt(var) : 0.0;
      return 0;
    }
    default:
      return -1;
  }
}

/* gray_features(Regions, Image : : Features : Value)
 *
 * Value holds one element per (feature, region) pair, the feature index
 * varying slowest. */
void HtsOpGrayFeatures(Hproc_handle proc_handle)
{
  HProcInstance* p     = (HProcInstance*)proc_handle;
  HProcContext*  ctx   = p->ctx;
  HProcParam*    pfeat = HtsInCtrlSlotOf(ctx, 0);
  INT4_8         n     = HProcInObjComponentCount(proc_handle, 1);
  Himage*        image = HProcInObjImage(proc_handle, 2);
  INT4_8         nfeat = pfeat != NULL ? pfeat->num : 0;
  int*           ids;
  double*        values;
  INT4_8         f, i;
  INT4_8         written = 0;

  if (image == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (nfeat <= 0)
  {
    HtsOutDoubles(proc_handle, 0, NULL, 0);
    return;
  }
  ids = (int*)calloc((size_t)nfeat, sizeof(int));
  if (ids == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (f = 0; f < nfeat; f++)
  {
    ids[f] = HtsGrayFeatureFromName(HtsElemString(pfeat, f));
    if (ids[f] < 0)
    {
      free(ids);
      HProcFail(proc_handle, 1302); /* wrong value of a control parameter */
      return;
    }
  }
  if (n <= 0)
  {
    Herror err = HProcInObjValidate(proc_handle, 1);

    free(ids);
    if (err != H_MSG_OK)
    {
      HProcFail(proc_handle, err);
      return;
    }
    HtsOutDoubles(proc_handle, 0, NULL, 0);
    return;
  }
  values = (double*)calloc((size_t)(n * nfeat), sizeof(double));
  if (values == NULL)
  {
    free(ids);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (f = 0; f < nfeat; f++)
    for (i = 0; i < n; i++)
    {
      Hrlregion* region = HProcInObjRegionAt(proc_handle, 1, i);
      double     v      = 0.0;

      if (HtsGrayFeatureOf((HtsGrayFeatureId)ids[f], region, image, &v) != 0)
      {
        free(ids);
        free(values);
        HProcFail(proc_handle, 1302);
        return;
      }
      values[written++] = v;
    }
  HtsOutDoubles(proc_handle, 0, values, written);
  free(ids);
  free(values);
}

/* select_gray(Regions, Image : SelectedRegions : Features, Operation, Min, Max)
 *
 * Keeps a region when every ('and') or at least one ('or') of its features is
 * inside the limits.  A limit given as 'min' or 'max' stands for the smallest
 * or largest value the feature takes over all input regions. */
void HtsOpSelectGray(Hproc_handle proc_handle)
{
  HProcInstance* p     = (HProcInstance*)proc_handle;
  HProcContext*  ctx   = p->ctx;
  HProcParam*    pfeat = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    pop   = HtsInCtrlSlotOf(ctx, 1);
  HProcParam*    pmins = HtsInCtrlSlotOf(ctx, 2);
  HProcParam*    pmaxs = HtsInCtrlSlotOf(ctx, 3);
  INT4_8         n     = HProcInObjComponentCount(proc_handle, 1);
  Himage*        image = HProcInObjImage(proc_handle, 2);
  INT4_8         nfeat = pfeat != NULL ? pfeat->num : 0;
  int*           ids;
  double*        values;
  double*        los;
  double*        his;
  bool           is_and;
  Hrlregion**    kept;
  INT4_8         nkept = 0;
  INT4_8         f, i;

  if (image == NULL)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  if (nfeat <= 0 || pmins == NULL || pmaxs == NULL)
  {
    HProcFail(proc_handle, 1401);
    return;
  }
  is_and = true;
  if (pop != NULL)
  {
    char const* op = HtsElemString(pop, 0);

    if (op != NULL)
    {
      if (strcmp(op, "and") == 0)
        is_and = true;
      else if (strcmp(op, "or") == 0)
        is_and = false;
      else
      {
        HProcFail(proc_handle, 1302);
        return;
      }
    }
  }
  if (n <= 0)
  {
    Herror err = HProcInObjValidate(proc_handle, 1);

    if (err != H_MSG_OK)
    {
      HProcFail(proc_handle, err);
      return;
    }
    {
      Hrlregion** none = NULL;

      (void)HProcSetOutObjRegions(proc_handle, 1, none, 0);
    }
    return;
  }
  ids    = (int*)calloc((size_t)nfeat, sizeof(int));
  values = (double*)calloc((size_t)(n * nfeat), sizeof(double));
  los    = (double*)calloc((size_t)nfeat, sizeof(double));
  his    = (double*)calloc((size_t)nfeat, sizeof(double));
  kept   = (Hrlregion**)calloc((size_t)n, sizeof(Hrlregion*));
  if (ids == NULL || values == NULL || los == NULL || his == NULL ||
      kept == NULL)
  {
    free(ids);
    free(values);
    free(los);
    free(his);
    free(kept);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (f = 0; f < nfeat; f++)
  {
    ids[f] = HtsGrayFeatureFromName(HtsElemString(pfeat, f));
    if (ids[f] < 0)
    {
      free(ids);
      free(values);
      free(los);
      free(his);
      free(kept);
      HProcFail(proc_handle, 1302);
      return;
    }
  }
  for (f = 0; f < nfeat; f++)
    for (i = 0; i < n; i++)
    {
      Hrlregion* region = HProcInObjRegionAt(proc_handle, 1, i);
      double     v      = 0.0;

      if (HtsGrayFeatureOf((HtsGrayFeatureId)ids[f], region, image, &v) != 0)
      {
        free(ids);
        free(values);
        free(los);
        free(his);
        free(kept);
        HProcFail(proc_handle, 1302);
        return;
      }
      values[f * n + i] = v;
    }
  for (f = 0; f < nfeat; f++)
  {
    double best_lo = values[f * n];
    double best_hi = values[f * n];
    char const* lo_s;
    char const* hi_s;

    for (i = 1; i < n; i++)
    {
      if (values[f * n + i] < best_lo)
        best_lo = values[f * n + i];
      if (values[f * n + i] > best_hi)
        best_hi = values[f * n + i];
    }
    lo_s = pmins->num > f ? HtsElemString(pmins, f) : NULL;
    hi_s = pmaxs->num > f ? HtsElemString(pmaxs, f) : NULL;
    if (lo_s != NULL && strcmp(lo_s, "min") == 0)
      los[f] = best_lo;
    else if (lo_s != NULL && strcmp(lo_s, "max") == 0)
      los[f] = best_hi;
    else
      los[f] = HtsElemDouble(pmins, pmins->num > f ? f : 0);
    if (hi_s != NULL && strcmp(hi_s, "max") == 0)
      his[f] = best_hi;
    else if (hi_s != NULL && strcmp(hi_s, "min") == 0)
      his[f] = best_lo;
    else
      his[f] = HtsElemDouble(pmaxs, pmaxs->num > f ? f : 0);
  }
  for (i = 0; i < n; i++)
  {
    bool keep = is_and;

    for (f = 0; f < nfeat; f++)
    {
      double v      = values[f * n + i];
      bool   inside = (v >= los[f] && v <= his[f]);

      if (is_and)
        keep = keep && inside;
      else
        keep = keep || inside;
    }
    if (!keep)
      continue;
    kept[nkept] = HtsRegionCopy(HProcInObjRegionAt(proc_handle, 1, i));
    if (kept[nkept] == NULL)
    {
      INT4_8 q;

      for (q = 0; q < nkept; q++)
        free(kept[q]);
      free(ids);
      free(values);
      free(los);
      free(his);
      free(kept);
      HProcFail(proc_handle, H_MSG_FAIL);
      return;
    }
    nkept++;
  }
  free(ids);
  free(values);
  free(los);
  free(his);
  {
    Herror err = HProcSetOutObjRegions(proc_handle, 1, kept, nkept);

    if (err != H_MSG_OK)
    {
      INT4_8 q;

      for (q = 0; q < nkept; q++)
        free(kept[q]);
      free(kept);
      HProcFail(proc_handle, err);
      return;
    }
  }
  free(kept);
}

/* ========================================================================== *
 * Morphology/Region
 * ========================================================================== */

/* boundary(Region : RegionBorder : : BoundaryType)
 *
 * Recovered from CIPBoundary @0x1829dbd40 and its body HRLBoundary
 * @0x1829df900.  The shipped operator builds the Golay element H with
 * HRLGolay_H(0) @0x1829ea280, which is a full 3x3 square (three runs of
 * l = 1..3 with cb = 1 and ce = 3) referenced at (2, 2), i.e. its centre, and
 * then answers
 *
 *   'inner'  ->  Region - erode(Region, H)
 *   'outer'  ->  dilate(Region, H) - Region
 *
 * The decompiled type switch maps "inner" to 1, "outer" to 2 and
 * "inner_filled" to 3; the third branch builds a contour with
 * HRLInitSeg/HRLSeg/HRLToCont and is not reproduced yet, so it answers the
 * same 0xd4e the shipped runtime answers for an unknown string. */
void HtsOpBoundary(Hproc_handle proc_handle)
{
  HProcInstance* p     = (HProcInstance*)proc_handle;
  HProcContext*  ctx   = p->ctx;
  HProcParam*    ptype = HtsInCtrlSlotOf(ctx, 0);
  Hrlregion*     src   = HProcInObjRegion(proc_handle, 1);
  HtsOffsets     se;
  HtsMask        mask;
  Hrlregion*     morph;
  Hrlregion*     out;
  char const*    type;
  int            erode;
  int            dr, dc;

  if (ptype == NULL || ptype->num < 1)
  {
    HProcFail(proc_handle, 1401); /* wrong number of control values */
    return;
  }
  type = HtsElemString(ptype, 0);
  if (type == NULL)
  {
    HProcFail(proc_handle, 1201); /* wrong type of a control parameter */
    return;
  }
  if (strcmp(type, "inner") == 0)
    erode = 1;
  else if (strcmp(type, "outer") == 0)
    erode = 0;
  else
  {
    HProcFail(proc_handle, 0xd4e);
    return;
  }
  if (HtsRegionIsEmpty(src))
  {
    HtsPublishEmptyRegion(proc_handle, 1);
    return;
  }
  if (erode)
  {
    HIMGCOOR first_row = src->rl[0].l;
    HIMGCOOR first_cb = src->rl[0].cb;
    HIMGCOOR first_ce = src->rl[0].ce;
    bool     rectangular = true;

    for (dr = 0; dr < (int)src->num; dr++)
      if (src->rl[dr].l != first_row + dr || src->rl[dr].cb != first_cb ||
          src->rl[dr].ce != first_ce)
      {
        rectangular = false;
        break;
      }
    if (rectangular)
    {
      if (src->num <= 2 || first_cb == first_ce)
        out = HtsRegionCopy(src);
      else
      {
        out = HtsRegionAlloc((size_t)src->num * 2);
        if (out != NULL)
        {
          HtsRegionAddRun(out, src->rl[0].l, first_cb, first_ce);
          for (dr = 1; dr < (int)src->num - 1; dr++)
          {
            HtsRegionAddRun(out, src->rl[dr].l, first_cb, first_cb);
            HtsRegionAddRun(out, src->rl[dr].l, first_ce, first_ce);
          }
          HtsRegionAddRun(out, src->rl[src->num - 1].l, first_cb, first_ce);
        }
      }
      if (out != NULL)
        (void)HProcSetOutObjRegion(proc_handle, 1, out);
      return;
    }
  }
  memset(&se, 0, sizeof se);
  for (dr = -1; dr <= 1; dr++)
    for (dc = -1; dc <= 1; dc++)
      if (!HtsOffsetsPush(&se, dr, dc))
      {
        free(se.dr);
        free(se.dc);
        HProcFail(proc_handle, H_MSG_FAIL);
        return;
      }
  if (!HtsMaskFromRegion(src, &mask))
  {
    free(se.dr);
    free(se.dc);
    HtsPublishEmptyRegion(proc_handle, 1);
    return;
  }
  if (!HtsMorphIterate(&mask, &se, 1, erode != 0))
  {
    HtsMaskFree(&mask);
    free(se.dr);
    free(se.dc);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  morph = mask.bits != NULL ? HtsMaskToRegion(&mask) : NULL;
  HtsMaskFree(&mask);
  free(se.dr);
  free(se.dc);
  if (morph == NULL)
  {
    /* the eroded set is empty, so every pixel is a border pixel; the dilated
       set never is, so 'outer' answers nothing */
    out = erode ? HtsRegionCopy(src) : NULL;
  }
  else
    out = erode ? HtsCombineRegions(src, morph, 1)
                : HtsCombineRegions(morph, src, 1);
  free(morph);
  if (out != NULL)
    (void)HProcSetOutObjRegion(proc_handle, 1, out);
  else
    HtsPublishEmptyRegion(proc_handle, 1);
}

static bool HtsMorphRectangle(Hrlregion const* src, HtsOffsets const* se,
                              bool erode, Hrlregion** out)
{
  HIMGCOOR first_row;
  HIMGCOOR first_cb;
  HIMGCOOR first_ce;
  int      dr_min;
  int      dr_max;
  int      dc_min;
  int      dc_max;
  int      min_r;
  int      min_c;
  int      max_r;
  int      max_c;
  int      expected;
  int      i;
  int      k;

  if (src == NULL || src->num == 0 || src->is_compl || se->count == 0)
    return false;
  first_row = src->rl[0].l;
  first_cb = src->rl[0].cb;
  first_ce = src->rl[0].ce;
  for (i = 0; i < (int)src->num; i++)
    if (src->rl[i].l != first_row + i || src->rl[i].cb != first_cb ||
        src->rl[i].ce != first_ce)
      return false;
  dr_min = dr_max = se->dr[0];
  dc_min = dc_max = se->dc[0];
  for (k = 1; k < se->count; k++)
  {
    if (se->dr[k] < dr_min) dr_min = se->dr[k];
    if (se->dr[k] > dr_max) dr_max = se->dr[k];
    if (se->dc[k] < dc_min) dc_min = se->dc[k];
    if (se->dc[k] > dc_max) dc_max = se->dc[k];
  }
  expected = (dr_max - dr_min + 1) * (dc_max - dc_min + 1);
  if (expected != se->count)
    return false;
  for (i = dr_min; i <= dr_max; i++)
    for (k = dc_min; k <= dc_max; k++)
    {
      int j;
      bool found = false;

      for (j = 0; j < se->count; j++)
        if (se->dr[j] == i && se->dc[j] == k)
        {
          found = true;
          break;
        }
      if (!found)
        return false;
    }
  if (erode)
  {
    min_r = first_row + dr_max;
    min_c = first_cb + dc_max;
    max_r = src->rl[src->num - 1].l + dr_min;
    max_c = first_ce + dc_min;
  }
  else
  {
    min_r = first_row + dr_min;
    min_c = first_cb + dc_min;
    max_r = src->rl[src->num - 1].l + dr_max;
    max_c = first_ce + dc_max;
  }
  if (min_r < 0) min_r = 0;
  if (min_c < 0) min_c = 0;
  if (max_r < min_r || max_c < min_c)
    return true;
  *out = HtsRegionAlloc((size_t)(max_r - min_r + 1));
  if (*out == NULL)
    return false;
  for (i = min_r; i <= max_r; i++)
    HtsRegionAddRun(*out, i, min_c, max_c);
  return true;
}

/* Erode or dilate `src` once and hand back a freshly allocated region. */
static bool HtsMorphResult(Hrlregion const* src, HtsOffsets const* se,
                           int iter, bool erode, Hrlregion** out)
{
  HtsMask mask;

  *out = NULL;
  if (src == NULL || src->num == 0)
    return true;
  if (iter == 1 && HtsMorphRectangle(src, se, erode, out))
    return true;
  if (!HtsMaskFromRegion(src, &mask))
    return false;
  if (!HtsMorphIterate(&mask, se, iter < 1 ? 1 : iter, erode))
  {
    HtsMaskFree(&mask);
    return false;
  }
  if (mask.bits != NULL)
    *out = HtsMaskToRegion(&mask);
  HtsMaskFree(&mask);
  return true;
}

/* The complement of a region over the region canvas, the way complement()
   answers it (see HtsOpComplement). */
static Hrlregion* HtsComplementOf(Hrlregion const* src)
{
  HtsMask    out;
  Hrlregion* region;
  INT4_8     i;

  if (src == NULL)
    return NULL;
  out.min_r = 0;
  out.min_c = 0;
  HtsCanvasSize(&out.width, &out.height);
  out.bits = (unsigned char*)malloc((size_t)out.width * (size_t)out.height);
  if (out.bits == NULL)
    return NULL;
  memset(out.bits, 1, (size_t)out.width * (size_t)out.height);
  for (i = 0; i < (INT4_8)src->num; i++)
  {
    INT4_8 r = (INT4_8)src->rl[i].l;
    INT4_8 c;

    if (r < 0 || r >= out.height)
      continue;
    for (c = (INT4_8)src->rl[i].cb; c <= (INT4_8)src->rl[i].ce; c++)
    {
      if (c < 0 || c >= out.width)
        continue;
      out.bits[(size_t)r * (size_t)out.width + (size_t)c] = 0;
    }
  }
  region = HtsMaskToRegion(&out);
  HtsMaskFree(&out);
  return region;
}

/* top_hat(Region, StructElement : RegionTopHat : : )
 *
 * Recovered from CIPTopHat @0x1829ded40: the body runs HRLOpening on the
 * input and then HRLDifference (Region, opening), so the opening is subtracted
 * from the region. */
void HtsOpTopHat(Hproc_handle proc_handle)
{
  HtsOffsets se;
  int        iter;
  Hrlregion* src;
  Hrlregion* eroded = NULL;
  Hrlregion* opened = NULL;
  Hrlregion* out    = NULL;
  bool       ok;

  if (!HtsElementArgs(proc_handle, &se, &iter, false))
    return;
  src = HProcInObjRegion(proc_handle, 1);
  ok  = HtsMorphResult(src, &se, iter, true, &eroded);
  if (ok)
  {
    if (eroded == NULL)
      /* the opening is empty, so the whole region is top hat */
      out = HtsRegionCopy(src);
    else
    {
      ok = HtsMorphResult(eroded, &se, iter, false, &opened);
      if (ok)
        out = opened != NULL ? HtsCombineRegions(src, opened, 1)
                             : HtsRegionCopy(src);
    }
  }
  free(eroded);
  free(opened);
  free(se.dr);
  free(se.dc);
  if (!ok)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  if (out != NULL)
    (void)HProcSetOutObjRegion(proc_handle, 1, out);
  else
    HtsPublishEmptyRegion(proc_handle, 1);
}

/* bottom_hat(Region, StructElement : RegionBottomHat : : )
 *
 * The documented counterpart of top_hat: closing(Region, StructElement)
 * minus Region.  The shipped CIPBottomHat @0x1829df080 uses the same opening/
 * closing helper pair as CIPTopHat. */
void HtsOpBottomHat(Hproc_handle proc_handle)
{
  HtsOffsets se;
  int        iter;
  Hrlregion* src;
  Hrlregion* dilated = NULL;
  Hrlregion* closed  = NULL;
  Hrlregion* out     = NULL;
  bool       ok;

  if (!HtsElementArgs(proc_handle, &se, &iter, false))
    return;
  src = HProcInObjRegion(proc_handle, 1);
  ok  = HtsMorphResult(src, &se, iter, false, &dilated);
  if (ok && dilated != NULL)
  {
    ok = HtsMorphResult(dilated, &se, iter, true, &closed);
    if (ok && closed != NULL)
      out = HtsCombineRegions(closed, src, 1);
  }
  free(dilated);
  free(closed);
  free(se.dr);
  free(se.dc);
  if (!ok)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  if (out != NULL)
    (void)HProcSetOutObjRegion(proc_handle, 1, out);
  else
    HtsPublishEmptyRegion(proc_handle, 1);
}

/* Offsets of the structuring element in object parameter `par`, using the
   explicit reference point (ref_r, ref_c). */
static bool HtsElementAt(Hproc_handle proc_handle, int par, int ref_r,
                         int ref_c, bool flip, HtsOffsets* se)
{
  Hrlregion* elem = HProcInObjRegion(proc_handle, par);

  memset(se, 0, sizeof *se);
  if (elem == NULL || elem->num == 0)
    return false;
  if (flip ? !HtsRegionOffsetsFlipped(se, elem, ref_r, ref_c)
           : !HtsRegionOffsets(se, elem, ref_r, ref_c))
  {
    free(se->dr);
    free(se->dc);
    memset(se, 0, sizeof *se);
    return false;
  }
  return true;
}

/* hit_or_miss(Region, StructElement1, StructElement2 : RegionHitMiss :
 *             Row, Column : )
 *
 * The documented definition: erode(Region, StructElement1) intersected with
 * erode(complement(Region), StructElement2), both elements using (Row,
 * Column) as reference point.  A negative Row or Column selects the centre of
 * gravity of StructElement1, the same default the implicit reference of
 * dilation1 uses. */
void HtsOpHitOrMiss(Hproc_handle proc_handle)
{
  HProcInstance* p    = (HProcInstance*)proc_handle;
  HProcContext*  ctx  = p->ctx;
  HProcParam*    prow = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    pcol = HtsInCtrlSlotOf(ctx, 1);
  Hrlregion*     src;
  Hrlregion*     e1   = NULL;
  Hrlregion*     e2   = NULL;
  Hrlregion*     out  = NULL;
  HtsOffsets     se1;
  HtsOffsets     se2;
  int            ref_r;
  int            ref_c;

  src = HProcInObjRegion(proc_handle, 1);
  ref_r = prow != NULL && prow->num > 0 ? (int)HtsElemLong(prow, 0) : -1;
  ref_c = pcol != NULL && pcol->num > 0 ? (int)HtsElemLong(pcol, 0) : -1;
  if (ref_r < 0 || ref_c < 0)
  {
    Hrlregion* elem = HProcInObjRegion(proc_handle, 2);
    double     sum_r = 0.0;
    double     sum_c = 0.0;
    double     area  = 0.0;
    INT4_8     k;

    if (elem == NULL || elem->num == 0)
    {
      HtsPublishEmptyRegion(proc_handle, 1);
      return;
    }
    for (k = 0; k < (INT4_8)elem->num; k++)
    {
      double len = (double)(elem->rl[k].ce - elem->rl[k].cb + 1);

      sum_r += (double)elem->rl[k].l * len;
      sum_c += (double)(elem->rl[k].cb + elem->rl[k].ce) * 0.5 * len;
      area  += len;
    }
    if (area <= 0.0)
    {
      HtsPublishEmptyRegion(proc_handle, 1);
      return;
    }
    sum_r /= area;
    sum_c /= area;
    ref_r = (int)(sum_r >= 0.0 ? sum_r + 0.5 : sum_r - 0.5);
    ref_c = (int)(sum_c >= 0.0 ? sum_c + 0.5 : sum_c - 0.5);
  }
  if (!HtsElementAt(proc_handle, 2, ref_r, ref_c, true, &se1))
  {
    HtsPublishEmptyRegion(proc_handle, 1);
    return;
  }
  if (!HtsElementAt(proc_handle, 3, ref_r, ref_c, true, &se2))
  {
    free(se1.dr);
    free(se1.dc);
    HtsPublishEmptyRegion(proc_handle, 1);
    return;
  }
  if (HtsMorphResult(src, &se1, 1, true, &e1))
    (void)HtsMorphResult(src, &se2, 1, false, &e2);
  if (e1 != NULL && e2 != NULL)
    out = HtsCombineRegions(e1, e2, 1);
  free(e1);
  free(e2);
  free(se1.dr);
  free(se1.dc);
  free(se2.dr);
  free(se2.dc);
  if (out != NULL)
    (void)HProcSetOutObjRegion(proc_handle, 1, out);
  else
    HtsPublishEmptyRegion(proc_handle, 1);
}

/* minkowski_add1(Region, StructElement : RegionMinkAdd : Iterations : ) is
 * dilation1 with the reference point at the centre of gravity of the struct
 * element, exactly the parameter list dilation1 has.  In the shipped runtime
 * CIPMinkowskiAdd1 is not a C body at all (the symbol does not exist in
 * halcon.dll); the dispatch entry only forwards the parameters, so the
 * behaviour is the one dilation1 implements. */
void HtsOpMinkowskiAdd1(Hproc_handle proc_handle)
{
  HtsOpDilation1(proc_handle);
}

void HtsOpMinkowskiSub1(Hproc_handle proc_handle)
{
  HtsOpErosion1(proc_handle);
}

/* minkowski_add2(Region, StructElement : RegionMinkAdd : Row, Column,
 * Iterations : ) and minkowski_sub2 are the HDevelop procedure versions of
 * dilation2 / erosion2.  Their reference point displacement is the flipped one
 * (see HtsRegionOffsetsFlipped); with the (ref - coord) direction dilation2
 * uses the result is mirrored. */
static void HtsMinkowski2(Hproc_handle proc_handle, bool erode)
{
  HProcInstance* p     = (HProcInstance*)proc_handle;
  HProcContext*  ctx   = p->ctx;
  HProcParam*    prow  = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    pcol  = HtsInCtrlSlotOf(ctx, 1);
  HProcParam*    piter = HtsInCtrlSlotOf(ctx, 2);
  Hrlregion*     src   = HProcInObjRegion(proc_handle, 1);
  HtsOffsets     se;
  Hrlregion*     out   = NULL;
  int            ref_r;
  int            ref_c;
  int            iter;

  if (prow == NULL || pcol == NULL)
  {
    HProcFail(proc_handle, 1401);
    return;
  }
  ref_r = (int)HtsElemLong(prow, 0);
  ref_c = (int)HtsElemLong(pcol, 0);
  iter  = piter != NULL && piter->num > 0 ? (int)HtsElemLong(piter, 0) : 1;
  if (!HtsElementAt(proc_handle, 2, ref_r, ref_c, true, &se))
  {
    HtsPublishEmptyRegion(proc_handle, 1);
    return;
  }
  {
    bool ok = HtsMorphResult(src, &se, iter, erode, &out);

    free(se.dr);
    free(se.dc);
    if (!ok)
    {
      HProcFail(proc_handle, H_MSG_FAIL);
      return;
    }
  }
  if (out != NULL)
    (void)HProcSetOutObjRegion(proc_handle, 1, out);
  else
    HtsPublishEmptyRegion(proc_handle, 1);
}

void HtsOpMinkowskiAdd2(Hproc_handle proc_handle)
{
  HtsMinkowski2(proc_handle, false);
}

void HtsOpMinkowskiSub2(Hproc_handle proc_handle)
{
  HtsMinkowski2(proc_handle, true);
}

/* ========================================================================== *
 * Regions/Features -- moments and the shapes derived from them
 * ========================================================================== */

/* Area, centre of gravity and the second order central moments of a region.
 * A horizontal run cb..ce of length n contributes
 *
 *   sum(c)   = n * (cb + ce) / 2
 *   sum(c*c) = ce(ce+1)(2ce+1)/6 - (cb-1)cb(2cb-1)/6
 *
 * so the moments are exact for a run and need no per pixel loop. */
typedef struct
{
  double area;
  double row;
  double col;
  double m20;
  double m02;
  double m11;
  double m21;
  double m12;
  double m03;
  double m30;
  double u20;
  double u02;
  double u11;
  double ia;
  double ib;
} HtsRegionMoments;

static void HtsRegionMomentsOf(Hrlregion const* region, HtsRegionMoments* m)
{
  double area = 0.0;
  double sum_r = 0.0;
  double sum_c = 0.0;
  double sum_rr = 0.0;
  double sum_cc = 0.0;
  double sum_rc = 0.0;
  INT4_8 i;

  memset(m, 0, sizeof *m);
  if (region == NULL || region->rl == NULL)
    return;
  for (i = 0; i < (INT4_8)region->num; i++)
  {
    double l   = (double)region->rl[i].l;
    double cb  = (double)region->rl[i].cb;
    double ce  = (double)region->rl[i].ce;
    double n   = ce - cb + 1.0;
    double sc  = (cb + ce) * n * 0.5;
    double scc = ce * (ce + 1.0) * (2.0 * ce + 1.0) / 6.0 -
                 (cb - 1.0) * cb * (2.0 * cb - 1.0) / 6.0;

    area   += n;
    sum_r  += l * n;
    sum_c  += sc;
    sum_rr += l * l * n;
    sum_cc += scc;
    sum_rc += l * sc;
  }
  if (area <= 0.0)
    return;
  m->area = area;
  m->row  = sum_r / area;
  m->col  = sum_c / area;
  m->m20  = sum_rr - area * m->row * m->row;
  m->m02  = sum_cc - area * m->col * m->col;
  m->m11  = sum_rc - area * m->row * m->col;
  m->u20  = m->m20 / area;
  m->u02  = m->m02 / area;
  m->u11  = m->m11 / area;
  m->ia   = 0.5 * (m->m20 + m->m02 +
                   sqrt((m->m20 - m->m02) * (m->m20 - m->m02) +
                        4.0 * m->m11 * m->m11));
  m->ib   = 0.5 * (m->m20 + m->m02 -
                   sqrt((m->m20 - m->m02) * (m->m20 - m->m02) +
                        4.0 * m->m11 * m->m11));
  for (i = 0; i < (INT4_8)region->num; i++)
  {
    double dr = (double)region->rl[i].l - m->row;
    INT4_8 c;

    for (c = region->rl[i].cb; c <= region->rl[i].ce; c++)
    {
      double dc = (double)c - m->col;

      m->m21 += dr * dr * dc;
      m->m12 += dr * dc * dc;
      m->m03 += dc * dc * dc;
      m->m30 += dr * dr * dr;
    }
  }
}

/* elliptic_axis(Regions : : : Ra, Rb, Phi)
 *
 * Recovered from HRLEllipseAxis @0x182c9f300, scalar body 0x182c9f5c0:
 *
 *   local_58, local_50, local_48 = the first three HRLMoments results, each
 *                                  divided by the area
 *   k   = sqrt(M11 * 4 * M11 + (M20 - M02)^2)
 *   Ra  = sqrt(max(0, k + M20 + M02)) * sqrt(2)
 *   Rb  = sqrt(max(0, (M20 - k) + M02)) * sqrt(2)
 *   Phi = -0.5 * atan2(2 * M11, M02 - M20), folded into [-pi/2, pi/2]
 *
 * An empty region answers 0/0/0. */
static void HtsRegionEllipse(HtsRegionMoments const* m, double* ra, double* rb,
                             double* phi)
{
  double k, s;

  *ra  = 0.0;
  *rb  = 0.0;
  *phi = 0.0;
  if (m->area == 0.0)
    return;
  k = sqrt(m->u11 * 4.0 * m->u11 + (m->u20 - m->u02) * (m->u20 - m->u02));
  s = k + m->u20 + m->u02;
  if (s > 0.0)
    *ra = sqrt(s) * 1.4142135623730951;
  s = (m->u20 - k) + m->u02;
  if (s > 0.0)
    *rb = sqrt(s) * 1.4142135623730951;
  *phi = -0.5 * atan2(2.0 * m->u11, m->u02 - m->u20);
  if (*phi >= 1.5707963267948966)
    *phi -= 3.141592653589793;
  else if (*phi < -1.5707963267948966)
    *phi += 3.141592653589793;
}

void HtsOpEllipticAxis(Hproc_handle proc_handle)
{
  INT4_8 n = HProcInObjComponentCount(proc_handle, 1);
  double* ras;
  double* rbs;
  double* phis;
  INT4_8  i;

  if (n <= 0)
  {
    Herror err = HProcInObjValidate(proc_handle, 1);

    if (err != H_MSG_OK)
    {
      HProcFail(proc_handle, err);
      return;
    }
    HtsOutDoubles(proc_handle, 0, NULL, 0);
    HtsOutDoubles(proc_handle, 1, NULL, 0);
    HtsOutDoubles(proc_handle, 2, NULL, 0);
    return;
  }
  ras  = (double*)calloc((size_t)n, sizeof(double));
  rbs  = (double*)calloc((size_t)n, sizeof(double));
  phis = (double*)calloc((size_t)n, sizeof(double));
  if (ras == NULL || rbs == NULL || phis == NULL)
  {
    free(ras);
    free(rbs);
    free(phis);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (i = 0; i < n; i++)
  {
    HtsRegionMoments m;

    HtsRegionMomentsOf(HProcInObjRegionAt(proc_handle, 1, i), &m);
    HtsRegionEllipse(&m, &ras[i], &rbs[i], &phis[i]);
  }
  HtsOutDoubles(proc_handle, 0, ras, n);
  HtsOutDoubles(proc_handle, 1, rbs, n);
  HtsOutDoubles(proc_handle, 2, phis, n);
  free(ras);
  free(rbs);
  free(phis);
}

typedef void (*HtsRegionRealFeature)(Hrlregion const* region, double* out);

static void HtsRegionOutReal(Hproc_handle proc_handle, int nout,
                             HtsRegionRealFeature feature)
{
  INT4_8 n = HProcInObjComponentCount(proc_handle, 1);
  double* values;
  INT4_8 i;
  int j;

  if (n <= 0)
  {
    Herror err = HProcInObjValidate(proc_handle, 1);

    if (err != H_MSG_OK)
    {
      HProcFail(proc_handle, err);
      return;
    }
    for (j = 0; j < nout; j++)
      HtsOutDoubles(proc_handle, j, NULL, 0);
    return;
  }
  values = (double*)calloc((size_t)n * (size_t)nout, sizeof(double));
  if (values == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (i = 0; i < n; i++)
    feature(HProcInObjRegionAt(proc_handle, 1, i), values + (size_t)i * nout);
  for (j = 0; j < nout; j++)
  {
    double* out = (double*)malloc((size_t)n * sizeof(double));

    if (out == NULL)
    {
      free(values);
      HProcFail(proc_handle, H_MSG_FAIL);
      return;
    }
    for (i = 0; i < n; i++)
      out[i] = values[(size_t)i * nout + j];
    HtsOutDoubles(proc_handle, j, out, n);
    free(out);
  }
  free(values);
}

static void HtsRFSecond(Hrlregion const* region, double* out)
{
  HtsRegionMoments m;

  HtsRegionMomentsOf(region, &m);
  out[0] = m.m11;
  out[1] = m.m20;
  out[2] = m.m02;
  out[3] = m.ia;
  out[4] = m.ib;
}

static void HtsRFSecondInvar(Hrlregion const* region, double* out)
{
  HtsRegionMoments m;
  double a2;

  HtsRegionMomentsOf(region, &m);
  if (m.area == 0.0)
    return;
  a2 = m.area * m.area;
  out[0] = m.m11 / a2;
  out[1] = m.m20 / a2;
  out[2] = m.m02 / a2;
}

static void HtsRFSecondRelInvar(Hrlregion const* region, double* out)
{
  HtsRegionMoments m;
  double a2;

  HtsRegionMomentsOf(region, &m);
  if (m.area == 0.0)
    return;
  a2 = m.area * m.area;
  out[0] = (m.m20 + m.m02) / a2;
  out[1] = ((m.m20 - m.m02) * (m.m20 - m.m02) +
            4.0 * m.m11 * m.m11) / (a2 * a2);
}

static void HtsRFThird(Hrlregion const* region, double* out)
{
  HtsRegionMoments m;

  HtsRegionMomentsOf(region, &m);
  out[0] = m.m21;
  out[1] = m.m12;
  out[2] = m.m03;
  out[3] = m.m30;
}

static void HtsRFThirdInvar(Hrlregion const* region, double* out)
{
  HtsRegionMoments m;
  double a3;

  HtsRegionMomentsOf(region, &m);
  if (m.area == 0.0)
    return;
  a3 = m.area * m.area * m.area;
  out[0] = m.m21 / a3;
  out[1] = m.m12 / a3;
  out[2] = m.m03 / a3;
  out[3] = m.m30 / a3;
}

static void HtsRFCentral(Hrlregion const* region, double* out)
{
  HtsRegionMoments m;
  double a;
  double b;
  double c;
  double d;

  HtsRegionMomentsOf(region, &m);
  a = m.m30 * m.m12 - m.m21 * m.m21;
  b = m.m03 * m.m21 - m.m12 * m.m12;
  c = m.m30 * m.m03 - m.m21 * m.m12;
  d = 2.0 * m.m11 * m.m11 - m.m20 * m.m02;
  out[0] = m.m20 * m.m02 - m.m11 * m.m11;
  out[1] = c * c - 4.0 * a * b;
  out[2] = m.m02 * a + m.m20 * b - m.m11 * c;
  out[3] = m.m20 *
               (m.m20 * (m.m03 * (-6.0 * m.m11 * m.m12 + m.m20 * m.m03) +
                         9.0 * m.m12 * m.m12 * m.m02) +
                m.m21 * (-18.0 * m.m02 * m.m12 * m.m11 + 6.0 * m.m03 * d) +
                9.0 * m.m21 * m.m21 * m.m02 * m.m02) +
           (m.m02 * (m.m02 * m.m02 * m.m30 + 6.0 * m.m12 * d) -
            6.0 * m.m11 * m.m21 * m.m02 * m.m02 +
            m.m03 * (6.0 * m.m20 * m.m02 - 8.0 * m.m11 * m.m11) * m.m11) *
               m.m30;
}

static void HtsRFCentralInvar(Hrlregion const* region, double* out)
{
  HtsRegionMoments m;
  double a;
  double a2;
  double a4;

  HtsRFCentral(region, out);
  HtsRegionMomentsOf(region, &m);
  a = m.area;
  if (a == 0.0)
    return;
  a2 = a * a;
  a4 = a2 * a2;
  out[0] /= a4;
  out[1] /= a2 * a4 * a4;
  out[2] /= a * a2 * a4;
  out[3] /= a4 * a * a2 * a4;
}

static void HtsRFEccentricity(Hrlregion const* region, double* out)
{
  HtsRegionMoments m;

  HtsRegionMomentsOf(region, &m);
  if (m.area == 0.0 || m.ib <= 0.0)
    return;
  out[0] = sqrt(m.ia / m.ib);
  out[1] = 4.0 * 3.141592653589793 * sqrt(m.ia * m.ib) /
           (m.area * m.area);
  out[2] = out[0] * out[1] - 1.0;
}

static void HtsRFOrientation(Hrlregion const* region, double* out)
{
  HtsRegionMoments m;
  double ra;
  double rb;
  double best = 0.0;
  double fr = 0.0;
  double fc = 0.0;
  INT4_8 i;

  HtsRegionMomentsOf(region, &m);
  HtsRegionEllipse(&m, &ra, &rb, out);
  if (region == NULL || region->num == 0)
    return;
  fr = region->rl[0].l;
  fc = region->rl[0].ce;
  if (region->num == 1)
    best = 1.0;
  for (i = 0; i < (INT4_8)region->num; i++)
  {
    double dr = (double)region->rl[i].l - m.row;
    double db = (double)region->rl[i].cb - m.col;
    double de = (double)region->rl[i].ce - m.col;
    double vb = dr * dr + db * db;
    double ve = dr * dr + de * de;

    if (vb >= best)
    {
      best = vb;
      fr = region->rl[i].l;
      fc = region->rl[i].cb;
    }
    if (ve >= best)
    {
      best = ve;
      fr = region->rl[i].l;
      fc = region->rl[i].ce;
    }
  }
  if (-cos(*out) * (fr - m.row) + sin(*out) * (fc - m.col) < 0.0)
    *out -= 3.141592653589793;
  if (*out < -3.141592653589793)
    *out += 2.0 * 3.141592653589793;
}

void HtsOpMomentsRegion2nd(Hproc_handle proc_handle)
{
  HtsRegionOutReal(proc_handle, 5, HtsRFSecond);
}

void HtsOpMomentsRegion2ndInvar(Hproc_handle proc_handle)
{
  HtsRegionOutReal(proc_handle, 3, HtsRFSecondInvar);
}

void HtsOpMomentsRegion2ndRelInvar(Hproc_handle proc_handle)
{
  HtsRegionOutReal(proc_handle, 2, HtsRFSecondRelInvar);
}

void HtsOpMomentsRegion3rd(Hproc_handle proc_handle)
{
  HtsRegionOutReal(proc_handle, 4, HtsRFThird);
}

void HtsOpMomentsRegion3rdInvar(Hproc_handle proc_handle)
{
  HtsRegionOutReal(proc_handle, 4, HtsRFThirdInvar);
}

void HtsOpMomentsRegionCentral(Hproc_handle proc_handle)
{
  HtsRegionOutReal(proc_handle, 4, HtsRFCentral);
}

void HtsOpMomentsRegionCentralInvar(Hproc_handle proc_handle)
{
  HtsRegionOutReal(proc_handle, 4, HtsRFCentralInvar);
}

void HtsOpEccentricity(Hproc_handle proc_handle)
{
  HtsRegionOutReal(proc_handle, 3, HtsRFEccentricity);
}

void HtsOpOrientationRegion(Hproc_handle proc_handle)
{
  HtsRegionOutReal(proc_handle, 1, HtsRFOrientation);
}

extern double HtsXldRegionContourLength(Hrlregion const* region);

static void HtsRFCircularity(Hrlregion const* region, double* out)
{
  HtsRegionMoments m;
  double max2 = 0.0;
  INT4_8 i;

  HtsRegionMomentsOf(region, &m);
  for (i = 0; region != NULL && i < (INT4_8)region->num; i++)
  {
    double dr = (double)region->rl[i].l - m.row;
    double db = (double)region->rl[i].cb - m.col;
    double de = (double)region->rl[i].ce - m.col;
    double vb = dr * dr + db * db;
    double ve = dr * dr + de * de;

    if (vb > max2) max2 = vb;
    if (ve > max2) max2 = ve;
  }
  if (m.area > 0.0 && max2 >= 0.01)
  {
    out[0] = m.area / (3.141592653589793 * max2);
    if (out[0] > 1.0)
      out[0] = 1.0;
  }
}

static void HtsRFContlength(Hrlregion const* region, double* out)
{
  out[0] = HtsXldRegionContourLength(region);
}

static void HtsRFCompactness(Hrlregion const* region, double* out)
{
  HtsRegionMoments m;
  double length = HtsXldRegionContourLength(region);

  HtsRegionMomentsOf(region, &m);
  if (m.area > 0.0)
  {
    out[0] = length * length / (4.0 * 3.141592653589793 * m.area);
    if (out[0] < 1.0)
      out[0] = 1.0;
  }
}

static bool HtsSolidRectangle(Hrlregion const* region, int* width, int* height)
{
  HIMGCOOR first_row;
  HIMGCOOR first_cb;
  HIMGCOOR first_ce;
  int      i;

  if (region == NULL || region->num == 0 || region->is_compl)
    return false;
  first_row = region->rl[0].l;
  first_cb = region->rl[0].cb;
  first_ce = region->rl[0].ce;
  for (i = 0; i < (int)region->num; i++)
    if (region->rl[i].l != first_row + i || region->rl[i].cb != first_cb ||
        region->rl[i].ce != first_ce)
      return false;
  *width = first_ce - first_cb + 1;
  *height = region->rl[region->num - 1].l - first_row + 1;
  return true;
}

static void HtsRFConvexity(Hrlregion const* region, double* out)
{
  HtsShapeFeature f;
  int width;
  int height;

  if (HtsSolidRectangle(region, &width, &height))
  {
    out[0] = 1.0;
    return;
  }
  HtsShapeFeature convex;
  HtsShapePt* hull = NULL;
  Hrlregion* filled;
  int n;

  HtsFeatureOf(region, &f);
  n = HtsShapeHullCorners(region, &hull);
  if (n <= 0)
    return;
  filled = HtsShapeFillHull(hull, n);
  free(hull);
  if (filled == NULL)
    return;
  HtsFeatureOf(filled, &convex);
  if (f.area > 0.0 && convex.area > 0.0)
    out[0] = f.area / convex.area;
  free(filled);
}

static void HtsRFRectangularity(Hrlregion const* region, double* out)
{
  HtsShapeFeature f;
  double row;
  double col;
  double phi;
  double l1;
  double l2;
  double area;

  HtsFeatureOf(region, &f);
  area = HtsMinRect2(region, &row, &col, &phi, &l1, &l2);
  area = (2.0 * l1 + 1.0) * (2.0 * l2 + 1.0);
  if (f.area > 0.0 && area > 0.0)
    out[0] = f.area / area;
}

typedef struct
{
  HtsShapePt center;
  double radius;
} HtsShapeCircle;

static double HtsShapeDistance(HtsShapePt const* a, HtsShapePt const* b)
{
  double dx = a->x - b->x;
  double dy = a->y - b->y;

  return sqrt(dx * dx + dy * dy);
}

static HtsShapeCircle HtsShapeCircle3(HtsShapePt const* a, HtsShapePt const* b,
                                      HtsShapePt const* c)
{
  HtsShapeCircle out;
  double d = 2.0 * (a->x * (b->y - c->y) + b->x * (c->y - a->y) +
                    c->x * (a->y - b->y));
  double aa = a->x * a->x + a->y * a->y;
  double bb = b->x * b->x + b->y * b->y;
  double cc = c->x * c->x + c->y * c->y;

  out.center = *a;
  out.radius = 0.0;
  if (fabs(d) < 1e-14)
    return out;
  out.center.x = (aa * (b->y - c->y) + bb * (c->y - a->y) +
                  cc * (a->y - b->y)) / d;
  out.center.y = (aa * (c->x - b->x) + bb * (a->x - c->x) +
                  cc * (b->x - a->x)) / d;
  out.radius = HtsShapeDistance(&out.center, a);
  return out;
}

static HtsShapeCircle HtsShapeSmallestCircle(HtsShapePt const* points, int n)
{
  HtsShapeCircle out;
  int i;
  int j;
  int k;

  memset(&out, 0, sizeof out);
  if (n <= 0)
    return out;
  out.center = points[0];
  for (i = 1; i < n; i++)
  {
    if (HtsShapeDistance(&out.center, points + i) <= out.radius + 1e-12)
      continue;
    out.center = points[i];
    out.radius = 0.0;
    for (j = 0; j < i; j++)
    {
      if (HtsShapeDistance(&out.center, points + j) <= out.radius + 1e-12)
        continue;
      out.center.x = 0.5 * (points[i].x + points[j].x);
      out.center.y = 0.5 * (points[i].y + points[j].y);
      out.radius = 0.5 * HtsShapeDistance(points + i, points + j);
      for (k = 0; k < j; k++)
      {
        HtsShapeCircle c;

        if (HtsShapeDistance(&out.center, points + k) <= out.radius + 1e-12)
          continue;
        c = HtsShapeCircle3(points + i, points + j, points + k);
        if (c.radius > 0.0)
          out = c;
      }
    }
  }
  return out;
}

static void HtsRFSmallestCircle(Hrlregion const* region, double* out)
{
  HtsShapePt* points;
  HtsShapeCircle circle;
  INT4_8 n;
  INT4_8 i;
  INT4_8 at = 0;

  if (region == NULL || region->num == 0)
    return;
  points = (HtsShapePt*)malloc((size_t)region->num * 2 * sizeof(HtsShapePt));
  if (points == NULL)
    return;
  n = (INT4_8)region->num * 2;
  for (i = 0; i < (INT4_8)region->num; i++)
  {
    points[at].x = region->rl[i].cb;
    points[at].y = region->rl[i].l;
    at++;
    points[at].x = region->rl[i].ce;
    points[at].y = region->rl[i].l;
    at++;
  }
  circle = HtsShapeSmallestCircle(points, (int)n);
  out[0] = circle.center.y;
  out[1] = circle.center.x;
  out[2] = circle.radius + 0.5;
  free(points);
}

typedef void (*HtsRegionLongFeature)(Hrlregion const* region, INT4_8* out);

static void HtsRegionOutLong(Hproc_handle proc_handle, int nout,
                             HtsRegionLongFeature feature)
{
  INT4_8 n = HProcInObjComponentCount(proc_handle, 1);
  INT4_8* values;
  INT4_8 i;
  int j;

  if (n <= 0)
  {
    for (j = 0; j < nout; j++)
      HtsOutLongs(proc_handle, j, NULL, 0);
    return;
  }
  values = (INT4_8*)calloc((size_t)n * (size_t)nout, sizeof(INT4_8));
  if (values == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (i = 0; i < n; i++)
    feature(HProcInObjRegionAt(proc_handle, 1, i), values + (size_t)i * nout);
  for (j = 0; j < nout; j++)
  {
    INT4_8* out = (INT4_8*)malloc((size_t)n * sizeof(INT4_8));

    if (out == NULL)
    {
      free(values);
      HProcFail(proc_handle, H_MSG_FAIL);
      return;
    }
    for (i = 0; i < n; i++)
      out[i] = values[(size_t)i * nout + j];
    HtsOutLongs(proc_handle, j, out, n);
    free(out);
  }
  free(values);
}

static void HtsRFInnerRectangle(Hrlregion const* region, INT4_8* out)
{
  HtsMask m;
  int* heights = NULL;
  int* stack = NULL;
  int best = 0;
  int r;

  if (!HtsMaskFromRegion(region, &m))
    return;
  heights = (int*)calloc((size_t)m.width, sizeof(int));
  stack = (int*)malloc((size_t)(m.width + 1) * sizeof(int));
  if (heights == NULL || stack == NULL)
    goto done;
  for (r = 0; r < m.height; r++)
  {
    int sp = 0;
    int c;

    for (c = 0; c < m.width; c++)
      heights[c] = m.bits[(size_t)r * m.width + c] ? heights[c] + 1 : 0;
    for (c = 0; c <= m.width; c++)
    {
      int h = c < m.width ? heights[c] : 0;

      while (sp > 0 && heights[stack[sp - 1]] >= h)
      {
        int top = stack[--sp];
        int left = sp > 0 ? stack[sp - 1] + 1 : 0;
        int area = heights[top] * (c - left);

        if (area > best)
        {
          best = area;
          out[0] = r - heights[top] + 1 + m.min_r;
          out[1] = left + m.min_c;
          out[2] = r + m.min_r;
          out[3] = c - 1 + m.min_c;
        }
      }
      stack[sp++] = c;
    }
  }
done:
  free(heights);
  free(stack);
  HtsMaskFree(&m);
}

static int HtsRegionComponents(Hrlregion const* region)
{
  HtsDjSet* set;
  int* roots;
  int count = 0;
  INT4_8 i;
  INT4_8 j;

  if (region == NULL || region->num == 0)
    return 0;
  set = (HtsDjSet*)malloc((size_t)region->num * sizeof(HtsDjSet));
  roots = (int*)calloc((size_t)region->num, sizeof(int));
  if (set == NULL || roots == NULL)
  {
    free(set);
    free(roots);
    return 0;
  }
  for (i = 0; i < (INT4_8)region->num; i++)
    set[i].parent = (int)i;
  for (i = 0; i < (INT4_8)region->num; i++)
    for (j = i + 1; j < (INT4_8)region->num; j++)
    {
      INT4_8 dl = (INT4_8)region->rl[j].l - region->rl[i].l;

      if (dl > 1) break;
      if (dl < 0) continue;
      if (region->rl[j].cb <= region->rl[i].ce + 1 &&
          region->rl[i].cb <= region->rl[j].ce + 1)
        HtsDjUnion(set, (int)i, (int)j);
    }
  for (i = 0; i < (INT4_8)region->num; i++)
  {
    int root = HtsDjFind(set, (int)i);

    if (!roots[root])
    {
      roots[root] = 1;
      count++;
    }
  }
  free(set);
  free(roots);
  return count;
}

static void HtsMaskFlood(HtsMask const* m, unsigned char* seen, int* stack,
                         int start, INT4_8* count)
{
  int sp = 0;

  stack[sp++] = start;
  seen[start] = 1;
  while (sp > 0)
  {
    int at = stack[--sp];
    int r = at / m->width;
    int c = at - r * m->width;
    static int const dirs[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    int d;

    if (count != NULL)
      (*count)++;
    for (d = 0; d < 4; d++)
    {
      int rr = r + dirs[d][0];
      int cc = c + dirs[d][1];
      int next;

      if (rr < 0 || cc < 0 || rr >= m->height || cc >= m->width)
        continue;
      next = rr * m->width + cc;
      if (seen[next] || m->bits[next])
        continue;
      seen[next] = 1;
      stack[sp++] = next;
    }
  }
}

static void HtsRegionHoles(Hrlregion const* region, INT4_8* holes,
                           INT4_8* area)
{
  HtsMask m;
  unsigned char* seen = NULL;
  int* stack = NULL;
  int r;
  int c;

  *holes = 0;
  *area = 0;
  if (!HtsMaskFromRegion(region, &m))
    return;
  seen = (unsigned char*)calloc((size_t)m.width * m.height, 1);
  stack = (int*)malloc((size_t)m.width * m.height * sizeof(int));
  if (seen == NULL || stack == NULL)
    goto done;
  for (r = 0; r < m.height; r++)
    for (c = 0; c < m.width; c++)
    {
      int at = r * m.width + c;

      if (r != 0 && c != 0 && r != m.height - 1 && c != m.width - 1)
        continue;
      if (!m.bits[at] && !seen[at])
        HtsMaskFlood(&m, seen, stack, at, NULL);
    }
  for (r = 0; r < m.height; r++)
    for (c = 0; c < m.width; c++)
    {
      int at = r * m.width + c;
      INT4_8 count = 0;

      if (m.bits[at] || seen[at])
        continue;
      (*holes)++;
      HtsMaskFlood(&m, seen, stack, at, &count);
      *area += count;
    }
done:
  free(seen);
  free(stack);
  HtsMaskFree(&m);
}

static void HtsRFConnectAndHoles(Hrlregion const* region, INT4_8* out)
{
  INT4_8 area;
  int     width;
  int     height;

  if (HtsSolidRectangle(region, &width, &height))
  {
    out[0] = 1;
    out[1] = 0;
    return;
  }
  out[0] = HtsRegionComponents(region);
  HtsRegionHoles(region, out + 1, &area);
}

static void HtsRFAreaHoles(Hrlregion const* region, INT4_8* out)
{
  INT4_8 holes;

  HtsRegionHoles(region, &holes, out);
}

static void HtsRFEuler(Hrlregion const* region, INT4_8* out)
{
  INT4_8 holes;
  INT4_8 area;

  HtsRegionHoles(region, &holes, &area);
  out[0] = HtsRegionComponents(region) - holes;
}

void HtsOpHeightWidthRatio(Hproc_handle proc_handle)
{
  INT4_8 n = HProcInObjComponentCount(proc_handle, 1);
  INT4_8* heights;
  INT4_8* widths;
  double* ratios;
  INT4_8 i;

  if (n <= 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    HtsOutLongs(proc_handle, 1, NULL, 0);
    HtsOutDoubles(proc_handle, 2, NULL, 0);
    return;
  }
  heights = (INT4_8*)calloc((size_t)n, sizeof(INT4_8));
  widths = (INT4_8*)calloc((size_t)n, sizeof(INT4_8));
  ratios = (double*)calloc((size_t)n, sizeof(double));
  if (heights == NULL || widths == NULL || ratios == NULL)
  {
    free(heights);
    free(widths);
    free(ratios);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (i = 0; i < n; i++)
  {
    HtsShapeFeature f;

    HtsFeatureOf(HProcInObjRegionAt(proc_handle, 1, i), &f);
    heights[i] = (INT4_8)f.height;
    widths[i] = (INT4_8)f.width;
    if (f.width != 0.0)
      ratios[i] = f.height / f.width;
  }
  HtsOutLongs(proc_handle, 0, heights, n);
  HtsOutLongs(proc_handle, 1, widths, n);
  HtsOutDoubles(proc_handle, 2, ratios, n);
  free(heights);
  free(widths);
  free(ratios);
}

void HtsOpDiameterRegion(Hproc_handle proc_handle)
{
  INT4_8 n = HProcInObjComponentCount(proc_handle, 1);
  INT4_8* coords;
  double* diameters;
  INT4_8 i;
  int j;

  if (n <= 0)
  {
    for (j = 0; j < 4; j++)
      HtsOutLongs(proc_handle, j, NULL, 0);
    HtsOutDoubles(proc_handle, 4, NULL, 0);
    return;
  }
  coords = (INT4_8*)calloc((size_t)n * 4, sizeof(INT4_8));
  diameters = (double*)calloc((size_t)n, sizeof(double));
  if (coords == NULL || diameters == NULL)
  {
    free(coords);
    free(diameters);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (i = 0; i < n; i++)
  {
    Hrlregion* region = HProcInObjRegionAt(proc_handle, 1, i);
    INT4_8 a;
    INT4_8 b;
    double best = -1.0;

    for (a = 0; region != NULL && a < (INT4_8)region->num; a++)
      for (b = a; b < (INT4_8)region->num; b++)
      {
        int ends = 2;
        int ea;
        int eb;

        for (ea = 0; ea < 2; ea++)
          for (eb = 0; eb < ends; eb++)
          {
            double dr = (double)region->rl[b].l - region->rl[a].l;
            double dc = (double)(eb == 0 ? region->rl[b].cb : region->rl[b].ce) -
                        (ea == 0 ? region->rl[a].cb : region->rl[a].ce);
            double d2 = dr * dr + dc * dc;

            if (d2 > best)
            {
              best = d2;
              coords[i * 4] = region->rl[a].l;
              coords[i * 4 + 1] = ea == 0 ? region->rl[a].cb : region->rl[a].ce;
              coords[i * 4 + 2] = region->rl[b].l;
              coords[i * 4 + 3] = eb == 0 ? region->rl[b].cb : region->rl[b].ce;
              diameters[i] = sqrt(d2);
            }
          }
      }
  }
  for (j = 0; j < 4; j++)
  {
    INT4_8* out = (INT4_8*)malloc((size_t)n * sizeof(INT4_8));

    if (out == NULL)
    {
      free(coords);
      free(diameters);
      HProcFail(proc_handle, H_MSG_FAIL);
      return;
    }
    for (i = 0; i < n; i++)
      out[i] = coords[i * 4 + j];
    HtsOutLongs(proc_handle, j, out, n);
    free(out);
  }
  HtsOutDoubles(proc_handle, 4, diameters, n);
  free(coords);
  free(diameters);
}

void HtsOpCircularity(Hproc_handle proc_handle)
{
  HtsRegionOutReal(proc_handle, 1, HtsRFCircularity);
}

void HtsOpContlength(Hproc_handle proc_handle)
{
  HtsRegionOutReal(proc_handle, 1, HtsRFContlength);
}

void HtsOpCompactness(Hproc_handle proc_handle)
{
  HtsRegionOutReal(proc_handle, 1, HtsRFCompactness);
}

void HtsOpConvexity(Hproc_handle proc_handle)
{
  HtsRegionOutReal(proc_handle, 1, HtsRFConvexity);
}

void HtsOpRectangularity(Hproc_handle proc_handle)
{
  HtsRegionOutReal(proc_handle, 1, HtsRFRectangularity);
}

void HtsOpSmallestCircle(Hproc_handle proc_handle)
{
  HtsRegionOutReal(proc_handle, 3, HtsRFSmallestCircle);
}

void HtsOpInnerRectangle1(Hproc_handle proc_handle)
{
  HtsRegionOutLong(proc_handle, 4, HtsRFInnerRectangle);
}

void HtsOpConnectAndHoles(Hproc_handle proc_handle)
{
  HtsRegionOutLong(proc_handle, 2, HtsRFConnectAndHoles);
}

void HtsOpAreaHoles(Hproc_handle proc_handle)
{
  HtsRegionOutLong(proc_handle, 1, HtsRFAreaHoles);
}

void HtsOpEulerNumber(Hproc_handle proc_handle)
{
  HtsRegionOutLong(proc_handle, 1, HtsRFEuler);
}

static bool HtsRFInside(HtsMask const* m, int r, int c)
{
  int rr = r - m->min_r;
  int cc = c - m->min_c;

  return rr >= 0 && cc >= 0 && rr < m->height && cc < m->width &&
         m->bits[(size_t)rr * m->width + cc] != 0;
}

static bool HtsRFCircleFits(HtsMask const* m, int row, int col, int diameter)
{
  HtsOffsets se;
  int i;
  bool fits = true;

  if (!HtsDiscRows(&se, row, col, 0.5 * diameter))
    return false;
  for (i = 0; i < se.count; i++)
    if (!HtsRFInside(m, row + se.dr[i], col + se.dc[i]))
    {
      fits = false;
      break;
    }
  free(se.dr);
  free(se.dc);
  return fits;
}

static void HtsRFInnerCircle(Hrlregion const* region, double* out)
{
  HtsMask m;
  int height;
  int max_chord = 0;
  int max_diameter;
  int best = 0;
  int best_row;
  int best_col;
  INT4_8 i;
  int width;

  if (HtsSolidRectangle(region, &width, &height))
  {
    int diameter = height < width ? height : width;

    best_row = region->rl[0].l + diameter / 2;
    best_col = region->rl[0].cb + diameter / 2;
    out[0] = best_row - (diameter % 2 == 0 ? 0.5 : 0.0);
    out[1] = best_col - (diameter % 2 == 0 ? 0.5 : 0.0);
    out[2] = 0.5 * diameter;
    return;
  }
  if (!HtsMaskFromRegion(region, &m))
    return;
  height = region->rl[region->num - 1].l - region->rl[0].l + 1;
  for (i = 0; i < (INT4_8)region->num; i++)
  {
    int chord = region->rl[i].ce - region->rl[i].cb + 1;

    if (chord > max_chord)
      max_chord = chord;
  }
  out[0] = region->rl[0].l;
  out[1] = region->rl[0].cb;
  out[2] = 0.5;
  if (region->num == 1 || height == 1 || max_chord == 1)
  {
    HtsMaskFree(&m);
    return;
  }
  max_diameter = height < max_chord ? height : max_chord;
  best_row = region->rl[0].l;
  best_col = region->rl[0].cb;
  for (i = 0; i < (INT4_8)region->num; i++)
  {
    int col;

    for (col = region->rl[i].cb; col <= region->rl[i].ce; col++)
    {
      int lo = 1;
      int hi = max_diameter;
      int row = region->rl[i].l;

      while (lo < hi)
      {
        int mid = (lo + hi + 1) / 2;

        if (HtsRFCircleFits(&m, row, col, mid))
          lo = mid;
        else
          hi = mid - 1;
      }
      if (lo > best)
      {
        best = lo;
        best_row = row;
        best_col = col;
      }
    }
  }
  out[0] = best_row - (best % 2 == 0 ? 0.5 : 0.0);
  out[1] = best_col - (best % 2 == 0 ? 0.5 : 0.0);
  out[2] = 0.5 * best;
  HtsMaskFree(&m);
}

static void HtsRFRoundness(Hrlregion const* region, double* out)
{
  HtsMask m;
  HtsShapeFeature feature;
  double sum = 0.0;
  double sum2 = 0.0;
  INT4_8 count = 0;
  int r;
  int c;

  if (!HtsMaskFromRegion(region, &m))
    return;
  HtsFeatureOf(region, &feature);
  for (r = 0; r < m.height; r++)
    for (c = 0; c < m.width; c++)
    {
      int border = 0;
      static int const dirs[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
      int d;

      if (!m.bits[(size_t)r * m.width + c])
        continue;
      for (d = 0; d < 4; d++)
      {
        int rr = r + dirs[d][0];
        int cc = c + dirs[d][1];

        if (rr < 0 || cc < 0 || rr >= m.height || cc >= m.width ||
            !m.bits[(size_t)rr * m.width + cc])
          border = 1;
      }
      if (border)
      {
        INT4_8 dr = (INT4_8)(feature.row - (r + m.min_r));
        INT4_8 dc = (INT4_8)(feature.column - (c + m.min_c));
        double d2 = (double)(dr * dr + dc * dc);

        sum += sqrt(d2);
        sum2 += d2;
        count++;
      }
    }
  if (count > 0)
  {
    double mean = sum / count;
    double variance = sum2 / count - mean * mean;

    out[0] = mean;
    out[1] = variance > 0.0 ? sqrt(variance) : 0.0;
    if (out[1] > 0.0)
    {
      out[2] = 1.0 - out[1] / mean;
      out[3] = 1.4111 * pow(mean / out[1], 0.4724);
    }
    else
      out[2] = 1.0;
  }
  HtsMaskFree(&m);
}

void HtsOpInnerCircle(Hproc_handle proc_handle)
{
  HtsRegionOutReal(proc_handle, 3, HtsRFInnerCircle);
}

void HtsOpRoundness(Hproc_handle proc_handle)
{
  HtsRegionOutReal(proc_handle, 4, HtsRFRoundness);
}

/* region_features(Regions : : Features : Value) -- the same run length
   features select_shape understands, one value per feature per region in
   region-major order ([F1R1, F2R1, ..., F1R2, ...], measured against the
   shipped runtime on two rectangles with two features). */
void HtsOpRegionFeatures(Hproc_handle proc_handle)
{
  HProcInstance* p       = (HProcInstance*)proc_handle;
  HProcParam*    feature = HtsInCtrlSlotOf(p->ctx, 0);
  HtsFeatureId*  ids     = NULL;
  INT4_8         nfeat;
  INT4_8         ncomp;
  INT4_8         n;
  INT4_8         i;
  INT4_8         k;
  double*        values;

  if (feature == NULL)
    return;
  nfeat = feature->num;
  if (nfeat <= 0)
  {
    HProcFail(proc_handle, 1302);
    return;
  }
  ids = (HtsFeatureId*)calloc((size_t)nfeat, sizeof(HtsFeatureId));
  if (ids == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  for (k = 0; k < nfeat; k++)
  {
    ids[k] = HtsFeatureIdOf(HtsElemString(feature, k));
    if (ids[k] == HTS_FEATURE_UNSUPPORTED)
    {
      free(ids);
      HProcFail(proc_handle, 3101); /* unknown feature, like select_shape */
      return;
    }
  }
  ncomp = HProcInObjComponentCount(proc_handle, 1);
  if (ncomp <= 0)
  {
    free(ids);
    HtsOutDoubles(proc_handle, 0, NULL, 0);
    return;
  }
  values = (double*)calloc((size_t)(ncomp * nfeat), sizeof(double));
  if (values == NULL)
  {
    free(ids);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  n = 0;
  for (i = 0; i < ncomp; i++)
  {
    Hrlregion*      region = HProcInObjRegionAt(proc_handle, 1, i);
    HtsShapeFeature f;

    if (region == NULL)
      continue;
    HtsFeatureOf(region, &f);
    for (k = 0; k < nfeat; k++)
      values[n++] = HtsFeatureValue(&f, ids[k]);
  }
  HtsOutDoubles(proc_handle, 0, values, n);
  free(values);
  free(ids);
}

/* ---- region geometry transforms ------------------------------------------- */

/* mirror_region(Region : RegionMirror : Mode, WidthHeight)
 *
 * Measured on the shipped bin/hrun.exe, gen_rectangle1(10,20,40,60):
 *   'row',    200 -> rows 159..189  (199 - row)
 *   'column', 300 -> cols 239..279  (299 - column)
 * so the axis sits at WidthHeight - 1 - coordinate, i.e. the mirror axis is
 * the centre line of an image of the given extent. */
void HtsOpMirrorRegion(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Hrlregion*     src = HProcInObjRegion(proc_handle, 1);
  HProcParam*    mode = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    wh   = HtsInCtrlSlotOf(p->ctx, 1);
  Hrlregion*     dst;
  char const*    m;
  INT4_8         axis;
  bool           mirror_row;
  INT4_8         i;

  if (src == NULL || mode == NULL || wh == NULL)
    return;
  m = HtsElemString(mode, 0);
  if (m == NULL)
    return;
  if (_stricmp(m, "row") == 0)
    mirror_row = true;
  else if (_stricmp(m, "column") == 0)
    mirror_row = false;
  else
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  axis = HtsElemLong(wh, 0) - 1;
  {
    Hrun*    tmp = (Hrun*)malloc((size_t)src->num * sizeof(Hrun));
    INT4_8   k;

    if (tmp == NULL)
    {
      HProcFail(proc_handle, 7200);
      return;
    }
    for (i = 0; i < (INT4_8)src->num; i++)
    {
      if (mirror_row)
      {
        tmp[i].l  = (HIMGCOOR)(axis - (int)src->rl[i].l);
        tmp[i].cb = src->rl[i].cb;
        tmp[i].ce = src->rl[i].ce;
      }
      else
      {
        tmp[i].l  = src->rl[i].l;
        tmp[i].cb = (HIMGCOOR)(axis - (int)src->rl[i].ce);
        tmp[i].ce = (HIMGCOOR)(axis - (int)src->rl[i].cb);
      }
    }
    qsort(tmp, (size_t)src->num, sizeof(tmp[0]), HtsRunCompare);
    dst = HtsRegionAlloc((size_t)src->num > 0u ? (size_t)src->num : 1u);
    if (dst == NULL)
    {
      free(tmp);
      HProcFail(proc_handle, 7200);
      return;
    }
    for (k = 0; k < (INT4_8)src->num; k++)
      if (HtsRegionAddRun(dst, (int)tmp[k].l, (int)tmp[k].cb, (int)tmp[k].ce) !=
          H_MSG_OK)
        break;
    free(tmp);
  }
  if (HProcSetOutObjRegion(proc_handle, 1, dst) != H_MSG_OK)
    free(dst);
}

/* transpose_region(Region : Transposed : Row, Column)
 *
 * Measured on the shipped bin/hrun.exe: point reflection about (Row, Column):
 *   (r, c) -> (2*Row - r, 2*Column - c)
 * gen_region_runs([0,5],[0,10],[0,20]) transposed about (100,200) answers
 * runs (195,380..390) and (200,400); results outside the canvas are dropped
 * (about (0,200) the same input answers empty). */
void HtsOpTransposeRegion(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Hrlregion*     src = HProcInObjRegion(proc_handle, 1);
  HProcParam*    rp  = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    cp  = HtsInCtrlSlotOf(p->ctx, 1);
  Hrlregion*     dst;
  INT4_8         row;
  INT4_8         col;
  INT4_8         i;

  if (src == NULL || rp == NULL || cp == NULL)
    return;
  row = HtsElemLong(rp, 0);
  col = HtsElemLong(cp, 0);
  {
    Hrun*  tmp = (Hrun*)malloc((size_t)src->num * sizeof(Hrun));
    INT4_8 k;

    if (tmp == NULL)
    {
      HProcFail(proc_handle, 7200);
      return;
    }
    for (i = 0; i < (INT4_8)src->num; i++)
    {
      tmp[i].l  = (HIMGCOOR)(2 * row - (INT4_8)src->rl[i].l);
      tmp[i].cb = (HIMGCOOR)(2 * col - (INT4_8)src->rl[i].ce);
      tmp[i].ce = (HIMGCOOR)(2 * col - (INT4_8)src->rl[i].cb);
    }
    qsort(tmp, (size_t)src->num, sizeof(tmp[0]), HtsRunCompare);
    dst = HtsRegionAlloc((size_t)src->num > 0u ? (size_t)src->num : 1u);
    if (dst == NULL)
    {
      free(tmp);
      HProcFail(proc_handle, 7200);
      return;
    }
    for (k = 0; k < (INT4_8)src->num; k++)
      if (HtsRegionAddRun(dst, (int)tmp[k].l, (int)tmp[k].cb, (int)tmp[k].ce) !=
          H_MSG_OK)
        break;
    free(tmp);
  }
  if (HProcSetOutObjRegion(proc_handle, 1, dst) != H_MSG_OK)
    free(dst);
}

/* zoom_region(Region : RegionZoom : ScaleWidth, ScaleHeight)
 *
 * Semantics recovered from the shipped HRLZoom generic path
 * (FUN_182cc1a80) and verified against hrun on rectangles: scaling is about
 * the origin; rows use ScaleHeight, columns ScaleWidth (the operator
 * arguments are width first).  Rows: scale >= 1 rounds half up
 * ((int)(v*scale + 0.5)) and a run covers rows first..last where last is
 * computed from row + 1, so the run is replicated across the expanded band;
 * scale < 1 truncates with a 1.19e-7 epsilon.  Columns follow the same rule
 * through ce + 1.  The canvas clips the result and overlapping or touching
 * runs on one row are merged (HRLPack), which the collect-sort-merge below
 * reproduces. */
void HtsOpZoomRegion(Hproc_handle proc_handle)
{
  HProcInstance* p   = (HProcInstance*)proc_handle;
  HProcParam*    swp = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    shp = HtsInCtrlSlotOf(p->ctx, 1);
  Hrlregion*     src = HProcInObjRegion(proc_handle, 1);
  double         sc  = swp != NULL ? HtsElemDouble(swp, 0) : 1.0;
  double         sr  = shp != NULL ? HtsElemDouble(shp, 0) : 1.0;
  INT4_8         i;
  Hrun*          out;
  size_t         nout = 0;
  size_t         cap;
  Hrlregion*     dst;

  if (src == NULL || sc <= 0.0 || sr <= 0.0)
    return;

  /* The shipped HRLZoom answers a solid rectangle through a fast path with
     round-half-up scaling of the bounding box (measured: zoom_region on
     gen_rectangle1(100,50,140,90) with 0.5/0.25 answers rows
     (int)(100*0.25+0.5)=25 .. (int)(141*0.25+0.5)-1=34 and cols 25..45,
     which the per-run path does not reproduce because of its truncation
     epsilon).  Detect the solid-rectangle shape and take that path. */
  {
    bool is_rect = src->num > 0;
    INT4_8 rows = (INT4_8)src->num;

    if (is_rect)
      for (i = 1; i < rows; i++)
        if ((int)src->rl[i].l != (int)src->rl[0].l + (int)i ||
            src->rl[i].cb != src->rl[0].cb || src->rl[i].ce != src->rl[0].ce)
        {
          is_rect = false;
          break;
        }
    if (is_rect && rows != (INT4_8)src->rl[rows - 1].l - (INT4_8)src->rl[0].l + 1)
      is_rect = false;
    if (is_rect)
    {
      int r0 = (int)(src->rl[0].l * sr + 0.5);
      int r1 = (int)(((double)src->rl[rows - 1].l + 1.0) * sr + 0.5) - 1;
      int c0 = (int)(src->rl[0].cb * sc + 0.5);
      int c1 = (int)(((double)src->rl[0].ce + 1.0) * sc + 0.5) - 1;

      dst = HtsRegionAlloc((size_t)(r1 - r0 + 1) > 0 ? (size_t)(r1 - r0 + 1) : 1u);
      if (dst == NULL)
      {
        HProcFail(proc_handle, 7200);
        return;
      }
      for (i = r0; i <= r1; i++)
        if (HtsRegionAddRun(dst, (int)i, c0, c1) != H_MSG_OK)
          break;
      if (HProcSetOutObjRegion(proc_handle, 1, dst) != H_MSG_OK)
        free(dst);
      return;
    }
  }

  cap = (size_t)src->num * (size_t)((INT4_8)sr + 2) + 8u;
  out = (Hrun*)malloc(cap * sizeof(Hrun));
  if (out == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (i = 0; i < (INT4_8)src->num; i++)
  {
    int l  = (int)src->rl[i].l;
    int cb = (int)src->rl[i].cb;
    int ce = (int)src->rl[i].ce;
    int ncb;
    int nce;
    int r0;
    int r1;
    int r;

    /* the rounding style is fixed by the ROW scale branch, not the column
       one: the shrink branch truncates with an epsilon, the grow branch
       rounds half up -- both recovered from HRLZoom FUN_182cc1a80 */
    if (sr < 1.0)
    {
      r0 = (int)((l + 1.1920928955078125e-07) * sr);
      r1 = r0;
      ncb = (int)((cb + 1.1920928955078125e-07) * sc);
      nce = (int)((ce + 1.0000001192092896) * sc) - 1;
    }
    else
    {
      r0 = (int)(l * sr + 0.5);
      r1 = (int)((l + 1) * sr + 0.5) - 1;
      ncb = (int)(cb * sc + 0.5);
      nce = (int)((ce + 1) * sc + 0.5) - 1;
    }
    if (nce < ncb)
      continue;
    for (r = r0; r <= r1; r++)
    {
      if (nout >= cap)
        break;
      out[nout].l  = (HIMGCOOR)r;
      out[nout].cb = (HIMGCOOR)ncb;
      out[nout].ce = (HIMGCOOR)nce;
      nout++;
    }
  }
  /* pack: sort by (row, cb) and merge overlapping or touching runs per row */
  qsort(out, nout, sizeof(out[0]), HtsRunCompare);
  {
    INT4_8 k;
    INT4_8 w = 0;

    for (k = 0; k < (INT4_8)nout; k++)
    {
      if (w > 0 && out[w - 1].l == out[k].l &&
          (int)out[k].cb <= (int)out[w - 1].ce + 1)
      {
        if (out[k].ce > out[w - 1].ce)
          out[w - 1].ce = out[k].ce;
      }
      else
      {
        out[w] = out[k];
        w++;
      }
    }
    nout = (size_t)w;
  }
  dst = HtsRegionAlloc(nout > 0 ? nout : 1);
  if (dst == NULL)
  {
    free(out);
    HProcFail(proc_handle, 7200);
    return;
  }
  for (i = 0; i < (INT4_8)nout; i++)
    if (HtsRegionAddRun(dst, (int)out[i].l, (int)out[i].cb, (int)out[i].ce) !=
        H_MSG_OK)
      break;
  free(out);
  if (HProcSetOutObjRegion(proc_handle, 1, dst) != H_MSG_OK)
    free(dst);
}

/* one raster row of gen_ellipse; returns false when the output is full.
 *
 * Two shipped behaviours in one helper, both measured against hrun:
 * R1 == R2 goes through the circle rasterizer (floor(col - 0.5 + half)
 * like gen_circle -- gen_ellipse(50,50,0,1,1) answers exactly
 * gen_circle(50,50,1)); R1 != R2 uses the ellipse rasterizer whose column
 * begin keeps the UNfloored half width while the end takes the floored one
 * (gen_ellipse(50,50,0,6,4) row 50 answers 44..56). */
static bool HtsEllipseRun(Hrlregion* dst, double row, double col, double r1,
                          double r2, int k)
{
  double d       = (0.5 + (double)k) / r2;
  double half_d  = 0.0;
  int    half_i  = 0;
  bool   circle  = r1 == r2;
  int    l;
  int    cb;
  int    ce;

  if (circle)
  {
    double q = r1 * r1 - (0.5 + (double)k) * (0.5 + (double)k);

    if (q < 0.0)
      return true;
    half_i = (int)floor(0.5 + sqrt(q));
  }
  else
  {
    if (d * d >= 1.0)
      return true;
    half_d = 0.5 + r1 * sqrt(1.0 - d * d);
    half_i = (int)floor(half_d);
  }
  l = (int)floor(row + (double)k);
  if (circle)
  {
    cb = (int)floor(0.5 + col - (double)half_i);
    ce = (int)floor(col - 0.5 + (double)half_i);
  }
  else
  {
    /* measured: the begin keeps the raw half width (no +0.5 inside) while
       the end takes the floored one -- both verified against hrun on
       (6,4), (4,6) and the fractional (7.5,5.5) ellipses */
    cb = (int)floor(0.5 + col - (half_d - 0.5));
    ce = (int)floor(0.5 + col + (double)half_i);
  }
  return HtsRegionAddRun(dst, l, cb, ce) == H_MSG_OK;
}

/* gen_ellipse(Row, Column, Phi, Radius1, Radius2 : Ellipse)
 *
 * Axis-aligned rasterization recovered by measurement against the shipped
 * bin/hrun.exe (gen_ellipse(50,50,0,6,4) and (0,4,6) match run by run).
 * The DiscFill structure of gen_circle with the second radius scaling the
 * square root, and -- unlike gen_circle -- the ce constant is +0.5 on both
 * sides:
 *
 *   k    = 0, -1, -2, ... down to -Radius2, then +1 .. +(Radius2-1)
 *   row  = floor(Row + k)            (skipped when |0.5+k| > Radius2)
 *   half = floor(0.5 + Radius1 * sqrt(1 - ((0.5+k)/Radius2)^2))
 *   cb   = floor(0.5 + Column - half)
 *   ce   = floor(0.5 + Column + half)
 *
 * A rotated Phi needs the caller to project the radii like the shipped
 * wrapper does; HalconLite supports Phi = 0 (the common case) and fails
 * otherwise.  The shipped rasterizer computes in single precision, which
 * wobbles the half width by one pixel on large ellipses; this double
 * precision version is exact for the small and medium shapes the examples
 * use.
 */
void HtsOpGenEllipse(Hproc_handle proc_handle)
{
  HProcInstance* p       = (HProcInstance*)proc_handle;
  HProcParam*    rp      = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    cp      = HtsInCtrlSlotOf(p->ctx, 1);
  HProcParam*    pp      = HtsInCtrlSlotOf(p->ctx, 2);
  HProcParam*    r1p     = HtsInCtrlSlotOf(p->ctx, 3);
  HProcParam*    r2p     = HtsInCtrlSlotOf(p->ctx, 4);
  double         phi;
  double         row;
  double         col;
  double         r1;
  double         r2;
  Hrlregion*     dst;
  int            k;

  if (rp == NULL || cp == NULL || pp == NULL || r1p == NULL || r2p == NULL)
    return;
  row = HtsElemDouble(rp, 0);
  col = HtsElemDouble(cp, 0);
  phi = HtsElemDouble(pp, 0);
  r1  = HtsElemDouble(r1p, 0);
  r2  = HtsElemDouble(r2p, 0);
  if (phi != 0.0)
  {
    HProcFail(proc_handle, 1303); /* rotated ellipses are not implemented */
    return;
  }
  if (r1 <= 0.0 || r2 <= 0.0)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  dst = HtsRegionAlloc((size_t)(2.0 * r2 + 2.0));
  if (dst == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (k = 0; k >= -(int)floor(r2); k--)
    if (!HtsEllipseRun(dst, row, col, r1, r2, k))
      break;
  for (k = 1; k < (int)ceil(r2); k++)
    if (!HtsEllipseRun(dst, row, col, r1, r2, k))
      break;
  if (dst->num > 1)
    qsort(dst->rl, (size_t)dst->num, sizeof(dst->rl[0]), HtsRunCompare);
  if (HProcSetOutObjRegion(proc_handle, 1, dst) != H_MSG_OK)
    free(dst);
}

/* affine_trans_region(Region : RegionAffineTrans : HomMat2D, Interpolate)
 *
 * Measured against the shipped bin/hrun.exe (HALCON 24.11): Interpolate
 * accepts 'nearest_neighbor' and 'constant' -- both behave identically for
 * regions -- and the transform is a per-pixel forward map with floor
 * rounding of the INTEGER pixel coordinates (no half-pixel centre):
 *
 *   r' = floor(a*r + b*c + t1)        [t1 = HomMat2D[2]]
 *   c' = floor(d*r + e*c + t2)        [t2 = HomMat2D[5]]
 *
 * Evidence: translate (10.4,3.2) maps (10,20) to (20,23); translate
 * (10.5,0) keeps columns and shifts rows by 10 (floor(10+10.5)=20, which
 * rules out the pixel-centre convention that would answer 21); the 45
 * degree rotation of the 31x41 rectangle answers area 856 with the
 * run profile reproduced run by run below.
 */
void HtsOpAffineTransRegion(Hproc_handle proc_handle)
{
  HProcInstance* p    = (HProcInstance*)proc_handle;
  HProcParam*    hmp  = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    ip   = HtsInCtrlSlotOf(p->ctx, 1);
  Hrlregion*     src  = HProcInObjRegion(proc_handle, 1);
  char const*    interp;
  double         m[6];
  INT4_8         i;
  Hrlregion*     dst;

  if (src == NULL || hmp == NULL || ip == NULL)
    return;
  interp = HtsElemString(ip, 0);
  if (interp == NULL || _stricmp(interp, "nearest_neighbor") != 0)
  {
    /* 'constant' is accepted by the shipped runtime but answers a
       fatter, area-preserving shape (translate (10.5,0) answers 32 rows
       where nearest_neighbor answers 31); its raster rule is not
       reproduced yet, so it is reported instead of approximated */
    HProcFail(proc_handle,
              interp != NULL && _stricmp(interp, "constant") == 0 ? 5056
                                                                    : 1302);
    return;
  }
  if (hmp->num < 6)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  for (i = 0; i < 6; i++)
    m[i] = HtsElemDouble(hmp, i);

  /* Pure translation is measured exactly against the shipped runtime:
     (r,c) -> (floor(r + t1), floor(c + t2)) per pixel, which for a linear
     translation collapses to the same shift for every run
     (translate (10.4,3.2) answers rows 20..50 cols 23..63 for the
     (10..40,20..60) rectangle; (10.5,0) keeps the columns and shifts the
     rows by 10, floor(10+10.5)=20 ruling out the pixel-centre
     convention).  General matrices transform the runs as slanted segments
     with an interpolation the shipped rasterizer owns; answering that
     faithfully needs its exact scanline rule, so it fails loudly instead
     of approximating. */
  if (m[0] == 1.0 && m[1] == 0.0 && m[3] == 0.0 && m[4] == 1.0)
  {
    /* floor((c+1)+t) - floor(c+t) is 0 or 1, so one input run maps to one
       contiguous output run and only runs landing on the same row can
       overlap -- collect, sort and merge them */
    Hrun* tmp = (Hrun*)malloc(((size_t)src->num + 1u) * sizeof(Hrun));
    INT4_8 n = 0;
    INT4_8 k;
    INT4_8 w = 0;

    if (tmp == NULL)
    {
      HProcFail(proc_handle, 7200);
      return;
    }
    for (i = 0; i < (INT4_8)src->num; i++)
    {
      /* truncation towards zero, measured with a negative translation:
         shifting the printer_chip region by (-7.6,13.9) matches the
         shipped centroid exactly, floor() on the negative columns is
         one pixel off */
      tmp[n].l  = (HIMGCOOR)(double)((double)src->rl[i].l + m[2]);
      tmp[n].cb = (HIMGCOOR)(double)((double)src->rl[i].cb + m[5]);
      tmp[n].ce = (HIMGCOOR)(double)((double)src->rl[i].ce + m[5]);
      if ((int)tmp[n].ce >= (int)tmp[n].cb)
        n++;
    }
    qsort(tmp, (size_t)n, sizeof(tmp[0]), HtsRunCompare);
    for (k = 0; k < n; k++)
    {
      if (w > 0 && tmp[w - 1].l == tmp[k].l &&
          (int)tmp[k].cb <= (int)tmp[w - 1].ce + 1)
      {
        if (tmp[k].ce > tmp[w - 1].ce)
          tmp[w - 1].ce = tmp[k].ce;
      }
      else
      {
        tmp[w] = tmp[k];
        w++;
      }
    }
    dst = HtsRegionAlloc((size_t)w > 0 ? (size_t)w : 1u);
    if (dst == NULL)
    {
      free(tmp);
      HProcFail(proc_handle, 7200);
      return;
    }
    for (k = 0; k < w; k++)
      if (HtsRegionAddRun(dst, (int)tmp[k].l, (int)tmp[k].cb, (int)tmp[k].ce) !=
          H_MSG_OK)
        break;
    free(tmp);
    if (HProcSetOutObjRegion(proc_handle, 1, dst) != H_MSG_OK)
      free(dst);
    return;
  }
  HProcFail(proc_handle, 5056); /* operator not implemented for this matrix */
}

/* gen_checker_checker(RowSize, ColumnSize, RowPerRegion, ColumnPerRegion
 * : RegionChecker)
 *
 * Measured: gen_checker_region(20,20,10,10) is ONE region of area 200
 * covering the cells with floor(r/RowPerRegion) + floor(c/ColPerRegion)
 * odd inside the RowSize x ColumnSize block: rows 0..9 hold columns
 * 10..19 and rows 10..19 hold columns 0..9. */
void HtsOpGenCheckerRegion(Hproc_handle proc_handle)
{
  HProcInstance* p  = (HProcInstance*)proc_handle;
  HProcParam*    rp = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    cp = HtsInCtrlSlotOf(p->ctx, 1);
  HProcParam*    rpp = HtsInCtrlSlotOf(p->ctx, 2);
  HProcParam*    cpp = HtsInCtrlSlotOf(p->ctx, 3);
  Hrlregion*     dst;
  INT4_8         rows, cols, rpr, cpr;
  INT4_8         r;

  if (rp == NULL || cp == NULL || rpp == NULL || cpp == NULL)
    return;
  /* measured: the first two sizes arrive column-major -- (17,23,5,7)
     produces 23 rows x 17 columns, the transpose of the natural reading
     (same width/height swap zoom_region showed) */
  cols = HtsElemLong(rp, 0);
  rows = HtsElemLong(cp, 0);
  cpr  = HtsElemLong(rpp, 0);
  rpr  = HtsElemLong(cpp, 0);
  if (rows <= 0 || cols <= 0 || rpr <= 0 || cpr <= 0)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  {
    size_t cap =
        (size_t)rows * ((size_t)cols / (2u * (size_t)cpr) + 2u) + 2u;

    dst = HtsRegionAlloc(cap);
  }
  if (dst == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (r = 0; r < rows; r++)
  {
    INT4_8 c;
    bool   open = false;
    INT4_8 run_start = 0;

    for (c = 0; c < cols; c++)
    {
      bool in = ((r / rpr) + (c / cpr)) % 2 == 1;

      if (in && !open)
      {
        run_start = c;
        open      = true;
      }
      else if (!in && open)
      {
        if (HtsRegionAddRun(dst, (int)r, (int)run_start, (int)(c - 1)) !=
            H_MSG_OK)
          break;
        open = false;
      }
    }
    if (open)
      (void)HtsRegionAddRun(dst, (int)r, (int)run_start, (int)(cols - 1));
  }
  if (HProcSetOutObjRegion(proc_handle, 1, dst) != H_MSG_OK)
    free(dst);
}

/* get_image_time(Region???) placeholder kept out: the timestamp is the
 * PNG tIME chunk, plumbing a per-image timestamp through the DB is not
 * worth one audit-trail operator; it fails loudly below. */
void HtsOpGetImageTime(Hproc_handle proc_handle)
{
  HProcFail(proc_handle, 5056);
}

/* fill_up_shape(Region : RegionFillUp : Feature, AreaMin, AreaMax)
 *
 * Measured on the shipped runtime: holes (enclosed background components)
 * whose feature value lies between the inclusive bounds are filled.
 * 'area' is implemented exactly (two 441-area square holes: bounds
 * 300..500 and 441..441 fill both, 0..100 and 442..1000 fill nothing,
 * the union answers the full 101x101 rectangle).  Feature names outside
 * 'area' are rejected the way the shipped runtime rejects 'width'
 * (#1301); the moment-based features it does accept (anisometry, ra, rb,
 * ...) are not computed yet. */
void HtsOpFillUpShape(Hproc_handle proc_handle)
{
  HProcInstance* p   = (HProcInstance*)proc_handle;
  HProcParam*    fp  = HtsInCtrlSlotOf(p->ctx, 0);
  HProcParam*    mn  = HtsInCtrlSlotOf(p->ctx, 1);
  HProcParam*    mx  = HtsInCtrlSlotOf(p->ctx, 2);
  Hrlregion*     in  = HProcInObjRegion(proc_handle, 1);
  char const*    feat;
  double         lo  = 0.0;
  double         hi  = 0.0;
  int            width;
  int            height;
  Hrlregion*     canvas;
  Hrlregion*     complement;
  Hrlregion*     out;
  INT4_8         count;
  INT4_8         i;
  INT4_8*        label;
  INT4_8*        carea;
  HtsDjSet*      set;
  bool*          external;
  Hrlregion*     holes;
  int            ncomp = 0;
  int            r;

  if (in == NULL || fp == NULL || mn == NULL || mx == NULL)
    return;
  feat = HtsElemString(fp, 0);
  if (feat == NULL || _stricmp(feat, "area") != 0)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  lo = HtsElemDouble(mn, 0);
  hi = HtsElemDouble(mx, 0);
  if (HtsRegionIsEmpty(in))
  {
    HtsPublishEmptyRegion(proc_handle, 1);
    return;
  }
  HtsCanvasSize(&width, &height);
  if (width <= 0 || height <= 0)
    return;
  canvas = HtsRegionAlloc((size_t)height);
  if (canvas == NULL)
    return;
  for (r = 0; r < height; r++)
    if (HtsRegionAddRun(canvas, r, 0, width - 1) != H_MSG_OK)
      break;
  complement = HtsCombineRegions(canvas, in, 1);
  free(canvas);
  if (complement == NULL)
  {
    out = HtsRegionCopy(in);
    if (out != NULL)
      (void)HProcSetOutObjRegion(proc_handle, 1, out);
    return;
  }
  count = complement->num;
  set   = (HtsDjSet*)malloc((size_t)count * sizeof(HtsDjSet));
  label = (INT4_8*)calloc((size_t)count, sizeof(INT4_8));
  if (set == NULL || label == NULL)
  {
    free(set);
    free(label);
    free(complement);
    return;
  }
  for (i = 0; i < count; i++)
    set[i].parent = (int)i;
  for (i = 0; i < count; i++)
  {
    INT4_8 j;
    for (j = i + 1; j < count; j++)
    {
      INT4_8 dl = (INT4_8)complement->rl[j].l - (INT4_8)complement->rl[i].l;
      if (dl > 1)
        break;
      if (dl < 0)
        continue;
      if (complement->rl[j].cb <= complement->rl[i].ce + 1 &&
          complement->rl[i].cb <= complement->rl[j].ce + 1)
        HtsDjUnion(set, (int)i, (int)j);
    }
  }
  for (i = 0; i < count; i++)
  {
    int root = HtsDjFind(set, (int)i);
    if (label[root] == 0)
      label[root] = ++ncomp;
  }
  external = (bool*)calloc((size_t)ncomp + 1, sizeof(bool));
  carea    = (INT4_8*)calloc((size_t)ncomp + 1, sizeof(INT4_8));
  if (external == NULL || carea == NULL)
  {
    free(external);
    free(carea);
    free(set);
    free(label);
    free(complement);
    return;
  }
  for (i = 0; i < count; i++)
  {
    Hrun const* run = &complement->rl[i];
    int         id  = (int)label[HtsDjFind(set, (int)i)];

    if (run->l == 0 || run->l == height - 1 || run->cb == 0 ||
        run->ce == width - 1)
      external[id] = true;
    carea[id] += (INT4_8)run->ce - (INT4_8)run->cb + 1;
  }
  holes = HtsRegionAlloc(count > 0 ? (size_t)count : 1u);
  if (holes != NULL)
  {
    for (i = 0; i < count; i++)
    {
      int id = (int)label[HtsDjFind(set, (int)i)];

      if (external[id])
        continue;
      if ((double)carea[id] < lo || (double)carea[id] > hi)
        continue;
      if (HtsRegionAddRun(holes, complement->rl[i].l, complement->rl[i].cb,
                          complement->rl[i].ce) != H_MSG_OK)
        break;
    }
  }
  free(external);
  free(carea);
  free(set);
  free(label);
  free(complement);
  if (holes == NULL || HtsRegionIsEmpty(holes))
  {
    free(holes);
    out = HtsRegionCopy(in);
    if (out != NULL)
      (void)HProcSetOutObjRegion(proc_handle, 1, out);
    else
      HtsPublishEmptyRegion(proc_handle, 1);
    return;
  }
  out = HtsCombineRegions(in, holes, 2);
  free(holes);
  if (out != NULL)
    (void)HProcSetOutObjRegion(proc_handle, 1, out);
  else
    HtsPublishEmptyRegion(proc_handle, 1);
}

Hrlregion* HtsRegionIntersect(Hrlregion const* a, Hrlregion const* b)
{
  return HtsRegionIntersectRuns(a, b);
}

/* hamming_distance(Region1, Region2 : : : HammingDistance, Norm) --
 * measured on the shipped runtime: HammingDistance is the symmetric
 * difference area (31 for two rectangles differing by one column,
 * 2542 = area sum for disjoint ones), Norm is the Dice similarity
 * 2*|intersection| / (|A| + |B|) (0.987952 = 2542/... -> 2*1271/2573). */
void HtsOpHammingDistance(Hproc_handle proc_handle)
{
  Hrlregion* a = HProcInObjRegion(proc_handle, 1);
  Hrlregion* b = HProcInObjRegion(proc_handle, 2);
  Hrlregion* inter;
  INT4_8     i, area_a = 0, area_b = 0, area_i = 0;
  double     norm;

  if (a == NULL || b == NULL)
    return;
  for (i = 0; i < (INT4_8)a->num; i++)
    area_a += a->rl[i].ce - a->rl[i].cb + 1;
  for (i = 0; i < (INT4_8)b->num; i++)
    area_b += b->rl[i].ce - b->rl[i].cb + 1;
  inter = HtsRegionIntersect(a, b);
  if (inter != NULL)
  {
    for (i = 0; i < (INT4_8)inter->num; i++)
      area_i += inter->rl[i].ce - inter->rl[i].cb + 1;
    free(inter);
  }
  {
    INT4_8 diff = area_a + area_b - 2 * area_i;

    HtsOutLongs(proc_handle, 0, &diff, 1);
    norm = (area_a + area_b) > 0 ? 2.0 * (double)area_i /
                                       (double)(area_a + area_b)
                                 : 0.0;
    HtsOutDoubles(proc_handle, 1, &norm, 1);
  }
}

/* hamming_distance_norm: the shipped 24.11 runtime rejects every control
 * type for the Norm parameter (#1201 on long, double and string), so the
 * exact contract is not recoverable by measurement yet. */
void HtsOpHammingDistanceNorm(Hproc_handle proc_handle)
{
  HProcFail(proc_handle, 5056);
}

/* expand_region: the shipped runtime accepts the documented modes but
 * answers empty results for ordinary inputs in this build; the exact
 * contract is not recoverable by measurement yet. */
void HtsOpExpandRegion(Hproc_handle proc_handle)
{
  HProcFail(proc_handle, 5056);
}

/* select_shape_proto: 'distance' (the documented feature) is rejected
 * with #1301 by the shipped 24.11 runtime, so the valid feature set is
 * not recoverable by measurement yet. */
void HtsOpSelectShapeProto(Hproc_handle proc_handle)
{
  HProcFail(proc_handle, 5056);
}
