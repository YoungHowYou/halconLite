/*****************************************************************************
 * xld.c -- the first XLD operators (contours as sub-pixel point sequences)
 *****************************************************************************
 *
 * Reference answers, all measured with bin/hrun.exe:
 *
 *   gen_cross_contour_xld(C, 100, 200, 20, 0)
 *     get_contour_xld -> Row [100,100,100,110,90]  Col [210,190,200,200,200]
 *     length_xld      -> 60                        (= 3 * Size)
 *   gen_cross_contour_xld(C, 100, 200, 20, 0.785398)
 *     Row [92.9289,107.071,100,107.071,92.9289]
 *     Col [207.071,192.929,200,207.071,192.929]    (7.071 = 10 * sin 45)
 *   gen_contour_polygon_xld(C, [1,2,3,4], [5,6,7,8]) -> length 4.24264 (= 3 sqrt 2)
 *   gen_contour_polygon_xld(C, [1,2], [5,6])         -> length 1.41421
 *   gen_region_contour_xld of (0,0)-(0,10)-(10,10)-(10,0)-(0,0), 'filled'
 *     -> area 121, centre (5,5)   i.e. the boundary pixels are inside
 *
 * An XLD lives in the region slot of its object node, so count_obj,
 * select_obj and concat_obj keep working on it without changes (see
 * HdbRetainIconic in db.c).
 *
 *****************************************************************************/

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"
#include "hlib/DBNew.h"

#include "objparam.h"
#include "imgbase.h"
#include "tuple_op.h"
#include "../identification/ecc200.h"
#include "threshold_subpix_cases.h"

extern HProcParam* HtsInCtrlSlotOf(HProcContext* ctx, int par);
Herror HtsXldStoreContourKey(Hproc_handle proc_handle, double const* rows,
                             double const* cols, INT4_8 n, Hkey* key);

static Herror HtsXldFreeContour(Hproc_handle proc_handle, void* mem)
{
  Hcont* c = (Hcont*)mem;

  (void)proc_handle;
  if (c == NULL)
    return H_MSG_OK;
  free(c->row);
  free(c->col);
  free(c);
  return H_MSG_OK;
}

static Hcont* HtsXldNewContour(INT4_8 n)
{
  Hcont* c = (Hcont*)calloc(1, sizeof(Hcont));

  if (c == NULL)
    return NULL;
  if (n > 0)
  {
    c->row = (HSUBCOOR*)malloc((size_t)n * sizeof(HSUBCOOR));
    c->col = (HSUBCOOR*)malloc((size_t)n * sizeof(HSUBCOOR));
    if (c->row == NULL || c->col == NULL)
    {
      free(c->row);
      free(c->col);
      free(c);
      return NULL;
    }
  }
  c->num        = (HITEMCNT)n;
  c->cont_class = cont_no_junc;
  c->num_attrib = 0;
  c->attribs    = NULL;
  c->num_global = 0;
  c->global     = NULL;
  c->h          = 0;
  return c;
}

/* Store one payload and hand back the object key, but publish nothing yet, so
   a generator that produced several contours can hand them out as one object
   tuple (what the shipped runtime answers for tuple inputs). */
static Herror HtsXldStoreKey(Hproc_handle proc_handle, void* xld, int type,
                             DBFreeProc free_proc, Hkey* out)
{
  Hkey   xld_key = NULL;
  Herror err;

  if (DBStoreXLD(proc_handle, xld, type, NULL, 0, free_proc, &xld_key) !=
      H_MSG_OK)
    return H_MSG_FAIL;
  err = DBStoreObject(proc_handle, xld_key, NULL, 0, true, out);
  DBDelXLD(proc_handle, xld_key);
  return err;
}

typedef struct
{
  int a;
  int b;
  unsigned char used;
} HtsXldThresholdLink;

typedef struct
{
  int link;
  int endpoint;
  int cell;
} HtsXldThresholdCandidate;

static void HtsXldThresholdAddLink(HtsXldThresholdLink* links, size_t* link_count,
                                   size_t max_links, int const* cell_offsets,
                                   int width, int cell, int a, int b)
{
  int row = cell / (width - 1);
  int col = cell % (width - 1);
  int neighbor_row;
  if (a == b || *link_count >= max_links)
    return;
  for (neighbor_row = row - 1; neighbor_row <= row; neighbor_row++)
  {
    int neighbor_col;
    if (neighbor_row < 0)
      continue;
    for (neighbor_col = col - 1; neighbor_col <= col + 1; neighbor_col++)
    {
      int neighbor;
      int index;
      int end;
      if (neighbor_col < 0 || neighbor_col >= width - 1 ||
          (neighbor_row == row && neighbor_col > col))
        continue;
      neighbor = neighbor_row * (width - 1) + neighbor_col;
      end = neighbor == cell ? (int)*link_count : cell_offsets[neighbor + 1];
      for (index = cell_offsets[neighbor]; index < end; index++)
        if ((links[index].a == a && links[index].b == b) ||
            (links[index].a == b && links[index].b == a))
          return;
    }
  }
  links[*link_count].a = a;
  links[*link_count].b = b;
  links[*link_count].used = 0;
  (*link_count)++;
}

static int HtsXldThresholdSamePoint(float const* rows, float const* cols, int node,
                                    float row, float col)
{
  return rows[node] == row && cols[node] == col;
}

static int HtsXldThresholdSameChord(HtsXldThresholdLink const* links, int first,
                                    int second, float const* rows, float const* cols)
{
  HtsXldThresholdLink const* a = &links[first];
  HtsXldThresholdLink const* b = &links[second];

  return (HtsXldThresholdSamePoint(rows, cols, a->a, rows[b->a], cols[b->a]) &&
          HtsXldThresholdSamePoint(rows, cols, a->b, rows[b->b], cols[b->b])) ||
         (HtsXldThresholdSamePoint(rows, cols, a->a, rows[b->b], cols[b->b]) &&
          HtsXldThresholdSamePoint(rows, cols, a->b, rows[b->a], cols[b->a]));
}

static int HtsXldThresholdOtherNode(HtsXldThresholdLink const* link, int endpoint)
{
  return endpoint == 0 ? link->b : link->a;
}

static void HtsXldThresholdJunction(int* contour_class, int direction)
{
  if (direction == 1)
    *contour_class = cont_start_junc;
  else if (*contour_class == cont_start_junc)
    *contour_class = cont_both_junc;
  else
    *contour_class = cont_end_junc;
}

static void HtsXldThresholdMarkDegenerate(HtsXldThresholdLink* links,
                                          int const* cell_offsets, int cell,
                                          float const* point_rows,
                                          float const* point_cols)
{
  int index;
  for (index = cell_offsets[cell]; index < cell_offsets[cell + 1]; index++)
    if (HtsXldThresholdSamePoint(point_rows, point_cols, links[index].a,
                                 point_rows[links[index].b], point_cols[links[index].b]))
      links[index].used = 1;
}

static int HtsXldThresholdPixel(uint8_t const* allowed, Himage const* image,
                                int row, int col, double threshold, float* value)
{
  *value = 0.0f;
  if (allowed != NULL && !allowed[(size_t)row * (size_t)image->width + (size_t)col])
    return 0;
  *value = (float)(HtsImageGetPixel(image, row, col) - threshold);
  return 1;
}

static int HtsXldThresholdStore(Hproc_handle proc_handle, float const* rows,
                                float const* cols, int count, int contour_class,
                                Hkey** keys, INT4_8* kept, INT4_8* capacity)
{
  Hcont* contour;
  int i;

  if (count < 2)
    return 1;
  contour = HtsXldNewContour(count);
  if (contour == NULL)
    return 0;
  contour->cont_class = (Hcont_class)contour_class;
  for (i = 0; i < count; i++)
  {
    contour->row[i] = rows[i];
    contour->col[i] = cols[i];
  }
  if (*kept >= *capacity)
  {
    INT4_8 new_capacity = *capacity == 0 ? 8 : *capacity * 2;
    Hkey* grown = (Hkey*)realloc(*keys, (size_t)new_capacity * sizeof(Hkey));

    if (grown == NULL)
    {
      HtsXldFreeContour(proc_handle, contour);
      return 0;
    }
    *keys = grown;
    *capacity = new_capacity;
  }
  if (HtsXldStoreKey(proc_handle, contour, XLD_CONTOUR_ID, HtsXldFreeContour,
                     &(*keys)[*kept]) != H_MSG_OK)
  {
    HtsXldFreeContour(proc_handle, contour);
    return 0;
  }
  (*kept)++;
  return 1;
}

static int HtsXldThresholdTrace(Hproc_handle proc_handle,
                                HtsXldThresholdLink* links, size_t link_count,
                                int const* cell_offsets, int width, int height,
                                float const* point_rows, float const* point_cols,
                                float* rows, float* cols, Hkey** keys,
                                INT4_8* kept, INT4_8* capacity)
{
  int cells = (width - 1) * (height - 1);
  int cell;

  (void)link_count;
  for (cell = 0; cell < cells; cell++)
  {
    int index;
    for (index = cell_offsets[cell]; index < cell_offsets[cell + 1]; index++)
    {
      HtsXldThresholdLink* initial = &links[index];
      int initial_cell = cell;
      int count = 2;
      int contour_class = cont_no_junc;
      int direction;
      int finish_all = 0;

      if (initial->used)
        continue;
      initial->used = 1;
      if (HtsXldThresholdSamePoint(point_rows, point_cols, initial->a,
                                   point_rows[initial->b], point_cols[initial->b]))
        continue;
      rows[0] = point_rows[initial->a];
      cols[0] = point_cols[initial->a];
      rows[1] = point_rows[initial->b];
      cols[1] = point_cols[initial->b];
      for (direction = 1; direction <= 2 && !finish_all; direction++)
      {
        int current_cell = initial_cell;
        float current_row;
        float current_col;
        float previous_row;
        float previous_col;
        int stop = 0;

        if (direction == 1)
        {
          previous_row = point_rows[initial->a];
          previous_col = point_cols[initial->a];
          current_row = point_rows[initial->b];
          current_col = point_cols[initial->b];
        }
        else
        {
          int k;
          for (k = 0; k < count / 2; k++)
          {
            float value = rows[k];
            rows[k] = rows[count - 1 - k];
            rows[count - 1 - k] = value;
            value = cols[k];
            cols[k] = cols[count - 1 - k];
            cols[count - 1 - k] = value;
          }
          previous_row = point_rows[initial->b];
          previous_col = point_cols[initial->b];
          current_row = point_rows[initial->a];
          current_col = point_cols[initial->a];
        }
        while (!stop)
        {
          int index;
          int cell_row = current_cell / (width - 1);
          int cell_col = current_cell % (width - 1);
          int on_top = current_row == (float)cell_row;
          int on_bottom = current_row == (float)(cell_row + 1);
          int on_left = current_col == (float)cell_col;
          int on_right = current_col == (float)(cell_col + 1);
          int row_interior = !on_top && !on_bottom && current_row > (float)cell_row &&
                             current_row < (float)(cell_row + 1);
          int col_interior = !on_left && !on_right && current_col > (float)cell_col &&
                             current_col < (float)(cell_col + 1);

          if ((row_interior && (on_left || on_right)) ||
              (col_interior && (on_top || on_bottom)))
          {
            int found = 0;
            if (row_interior)
              cell_col += on_left ? -1 : 1;
            else
              cell_row += on_top ? -1 : 1;
            if (cell_row < 0 || cell_row >= height - 1 ||
                cell_col < 0 || cell_col >= width - 1)
              break;
            current_cell = cell_row * (width - 1) + cell_col;
            for (index = cell_offsets[current_cell];
                 index < cell_offsets[current_cell + 1] && !found; index++)
            {
              HtsXldThresholdLink* link = &links[index];
              int endpoint;
              for (endpoint = 0; endpoint < 2; endpoint++)
              {
                int node = endpoint == 0 ? link->a : link->b;
                int other;
                if (!HtsXldThresholdSamePoint(point_rows, point_cols, node,
                                              current_row, current_col))
                  continue;
                other = HtsXldThresholdOtherNode(link, endpoint);
                previous_row = current_row;
                previous_col = current_col;
                current_row = point_rows[other];
                current_col = point_cols[other];
                if (link->used)
                {
                  contour_class = cont_closed;
                  stop = 1;
                  finish_all = 1;
                }
                else
                {
                  link->used = 1;
                  rows[count] = current_row;
                  cols[count] = current_col;
                  count++;
                  if (cell_offsets[current_cell + 1] -
                          cell_offsets[current_cell] == 4)
                  {
                    HtsXldThresholdJunction(&contour_class, direction);
                    stop = 1;
                  }
                }
                found = 1;
                break;
              }
            }
            if (!found)
              stop = 1;
            continue;
          }
          if ((on_top || on_bottom) && (on_left || on_right))
          {
            int first_row = on_top ? cell_row - 1 : cell_row;
            int last_row = on_top ? cell_row : cell_row + 1;
            int first_col = on_left ? cell_col - 1 : cell_col;
            int last_col = on_left ? cell_col : cell_col + 1;
            HtsXldThresholdCandidate candidates[2];
            int candidate_count = 0;
            int r;

            if (previous_row == current_row && previous_col != current_col)
            {
              int adjacent_row = cell_row + (on_top ? -1 : 1);
              if (adjacent_row >= 0 && adjacent_row < height - 1)
                HtsXldThresholdMarkDegenerate(
                    links, cell_offsets, adjacent_row * (width - 1) + cell_col,
                    point_rows, point_cols);
            }
            else if (previous_col == current_col && previous_row != current_row)
            {
              int adjacent_col = cell_col + (on_left ? -1 : 1);
              if (adjacent_col >= 0 && adjacent_col < width - 1)
                HtsXldThresholdMarkDegenerate(
                    links, cell_offsets, cell_row * (width - 1) + adjacent_col,
                    point_rows, point_cols);
            }
            for (r = first_row; r <= last_row; r++)
            {
              int c;
              if (r < 0 || r >= height - 1)
                continue;
              for (c = first_col; c <= last_col; c++)
              {
                int candidate_cell;
                if (c < 0 || c >= width - 1)
                  continue;
                candidate_cell = r * (width - 1) + c;
                for (index = cell_offsets[candidate_cell];
                     index < cell_offsets[candidate_cell + 1]; index++)
                {
                  HtsXldThresholdLink* link = &links[index];
                  int endpoint;
                  for (endpoint = 0; endpoint < 2; endpoint++)
                  {
                    int node = endpoint == 0 ? link->a : link->b;
                    int other;
                    if (!HtsXldThresholdSamePoint(point_rows, point_cols, node,
                                                  current_row, current_col))
                      continue;
                    other = HtsXldThresholdOtherNode(link, endpoint);
                    if (HtsXldThresholdSamePoint(point_rows, point_cols, other,
                                                 previous_row, previous_col))
                      continue;
                    if (HtsXldThresholdSamePoint(point_rows, point_cols, other,
                                                 current_row, current_col))
                    {
                      link->used = 1;
                      continue;
                    }
                    if (candidate_count < 2)
                    {
                      candidates[candidate_count].link = index;
                      candidates[candidate_count].endpoint = endpoint;
                      candidates[candidate_count].cell = candidate_cell;
                    }
                    candidate_count++;
                  }
                }
              }
            }
            if (candidate_count == 2 &&
                HtsXldThresholdSameChord(links, candidates[0].link, candidates[1].link,
                                         point_rows, point_cols))
              candidate_count = 1;
            if (candidate_count == 1)
            {
              HtsXldThresholdCandidate* candidate = &candidates[0];
              HtsXldThresholdLink* link = &links[candidate->link];
              int other = HtsXldThresholdOtherNode(link, candidate->endpoint);
              current_cell = candidate->cell;
              previous_row = current_row;
              previous_col = current_col;
              current_row = point_rows[other];
              current_col = point_cols[other];
              if (link->used)
              {
                contour_class = cont_closed;
                stop = 1;
              }
              else
              {
                link->used = 1;
                rows[count] = current_row;
                cols[count] = current_col;
                count++;
              }
            }
            else
            {
              if (candidate_count > 1)
                HtsXldThresholdJunction(&contour_class, direction);
              stop = 1;
            }
          }
          else
            stop = 1;
        }
      }
      if (!HtsXldThresholdStore(proc_handle, rows, cols, count, contour_class,
                                keys, kept, capacity))
        return 0;
    }
  }
  return 1;
}

static Herror HtsThresholdSubPix(Hproc_handle proc_handle)
{
  static int const pairs[16][4] = {
      { -1, -1, -1, -1 }, { 3, 0, -1, -1 }, { 0, 1, -1, -1 }, { 3, 1, -1, -1 },
      { 1, 2, -1, -1 }, { 3, 0, 1, 2 }, { 0, 2, -1, -1 }, { 3, 2, -1, -1 },
      { 2, 3, -1, -1 }, { 2, 0, -1, -1 }, { 0, 1, 2, 3 }, { 1, 2, -1, -1 },
      { 1, 3, -1, -1 }, { 0, 1, -1, -1 }, { 0, 3, -1, -1 }, { -1, -1, -1, -1 }
  };
  static int const npairs[16] = { 0, 1, 1, 1, 1, 2, 1, 1, 1, 1, 2, 1, 1, 1, 1, 0 };
  HProcInstance* instance = (HProcInstance*)proc_handle;
  Hkey input = HProcInObjHandle(instance->ctx, 1);
  Hrlregion* domain = NULL;
  Himage* image = NULL;
  Hcpar parameter;
  HtsXldThresholdLink* links = NULL;
  float* point_rows = NULL;
  float* point_cols = NULL;
  float* rows = NULL;
  float* cols = NULL;
  int* cell_offsets = NULL;
  int cells;
  uint8_t* allowed = NULL;
  Hkey* keys = NULL;
  INT4_8 kept = 0;
  INT4_8 capacity = 0;
  size_t link_count = 0;
  size_t max_links;
  size_t horizontal_count;
  size_t node_count;
  int width;
  int height;
  int r;
  Herror err;

  if (input == NULL)
  {
    (void)HProcSetOutObjKeys(proc_handle, 1, NULL, 0);
    return H_MSG_OK;
  }
  err = HtsObjFirstImage(proc_handle, 1, 0, &image);
  if (err != H_MSG_OK)
    return err;
  err = HPGetCPar(proc_handle, 1, DOUBLE_PAR, &parameter, 1, 1, NULL);
  if (err != H_MSG_OK)
    return err;
  domain = HProcInObjRegionAt(proc_handle, 1, 0);
  if (domain == NULL)
    return H_MSG_FAIL;
  if (HtsImagePixelSize(image->kind) == 0)
    return 2329;
  width = (int)image->width;
  height = (int)image->height;
  if (width < 2 || height < 2 || (domain != NULL && domain->num == 0))
  {
    (void)HProcSetOutObjKeys(proc_handle, 1, NULL, 0);
    return H_MSG_OK;
  }
  if (domain != NULL && domain->num > 0)
  {
    int full = domain->num == height;
    INT4_8 k;

    if (full)
      for (k = 0; k < height; k++)
        if (domain->rl[k].l != k || domain->rl[k].cb != 0 ||
            domain->rl[k].ce != width - 1)
        {
          full = 0;
          break;
        }
    if (!full)
    {
      allowed = (uint8_t*)calloc((size_t)width * (size_t)height, sizeof(uint8_t));
      if (allowed == NULL)
        return 7200;
      for (k = 0; k < domain->num; k++)
      {
        int row = domain->rl[k].l;
        int first = domain->rl[k].cb;
        int last = domain->rl[k].ce;
        int col;

        if (row < 0 || row >= height)
          continue;
        if (first < 0) first = 0;
        if (last >= width) last = width - 1;
        for (col = first; col <= last; col++)
          allowed[(size_t)row * (size_t)width + (size_t)col] = 1;
      }
    }
  }
  max_links = (size_t)(width - 1) * (size_t)(height - 1) * 2;
  cells = (width - 1) * (height - 1);
  horizontal_count = (size_t)(width - 1) * (size_t)height;
  node_count = horizontal_count + (size_t)width * (size_t)(height - 1) +
               (size_t)width * (size_t)height;
  links = (HtsXldThresholdLink*)calloc(max_links, sizeof(HtsXldThresholdLink));
  point_rows = (float*)malloc(node_count * sizeof(float));
  point_cols = (float*)malloc(node_count * sizeof(float));
  rows = (float*)malloc((max_links + 2) * sizeof(float));
  cols = (float*)malloc((max_links + 2) * sizeof(float));
  cell_offsets = (int*)malloc(((size_t)cells + 1) * sizeof(int));
  if (links == NULL || point_rows == NULL || point_cols == NULL || rows == NULL ||
      cols == NULL || cell_offsets == NULL)
  {
    err = 7200;
    goto cleanup;
  }
  for (r = 0; r + 1 < height; r++)
  {
    int c;
    for (c = 0; c + 1 < width; c++)
    {
      float tl;
      float tr;
      float br;
      float bl;
      int present_tl = HtsXldThresholdPixel(allowed, image, r, c, parameter.par.d, &tl);
      int present_tr = HtsXldThresholdPixel(allowed, image, r, c + 1, parameter.par.d, &tr);
      int present_br = HtsXldThresholdPixel(allowed, image, r + 1, c + 1, parameter.par.d, &br);
      int present_bl = HtsXldThresholdPixel(allowed, image, r + 1, c, parameter.par.d, &bl);
      int code = (present_tl && tl > 0.0f) | ((present_tr && tr > 0.0f) << 1) |
                 ((present_br && br > 0.0f) << 2) | ((present_bl && bl > 0.0f) << 3);
      int ids[4];
      int k;
      int cell = r * (width - 1) + c;

      cell_offsets[cell] = (int)link_count;
      if (!present_tl || !present_tr || !present_br || !present_bl)
        continue;
      ids[0] = r * (width - 1) + c;
      ids[1] = (int)horizontal_count + r * width + c + 1;
      ids[2] = (r + 1) * (width - 1) + c;
      ids[3] = (int)horizontal_count + r * width + c;
      point_rows[ids[0]] = (float)r;
      if (present_tl && present_tr && tr != tl)
        point_cols[ids[0]] = (float)c - tl / (tr - tl);
      else if (!present_tl || !present_tr)
        point_cols[ids[0]] = (float)c;
      if (present_tr && present_br && br != tr)
        point_rows[ids[1]] = (float)r - tr / (br - tr);
      else if (!present_tr || !present_br)
        point_rows[ids[1]] = (float)r;
      point_cols[ids[1]] = (float)(c + 1);
      point_rows[ids[2]] = (float)(r + 1);
      if (present_bl && present_br && br != bl)
        point_cols[ids[2]] = (float)c - bl / (br - bl);
      else if (!present_bl || !present_br)
        point_cols[ids[2]] = (float)c;
      if (present_tl && present_bl && bl != tl)
        point_rows[ids[3]] = (float)r - tl / (bl - tl);
      else if (!present_tl || !present_bl)
        point_rows[ids[3]] = (float)r;
      point_cols[ids[3]] = (float)c;
      if (present_tl && present_tr && present_br && present_bl &&
          (tl == 0.0f || tr == 0.0f || br == 0.0f || bl == 0.0f))
      {
        int stl = tl > 0.0f ? 0 : tl < 0.0f ? 1 : 2;
        int str = tr > 0.0f ? 0 : tr < 0.0f ? 1 : 2;
        int sbl = bl > 0.0f ? 0 : bl < 0.0f ? 1 : 2;
        int sbr = br > 0.0f ? 0 : br < 0.0f ? 1 : 2;
        int case_index = stl + 3 * str + 9 * sbl + 27 * sbr;
        unsigned char const* segments = HtsXldThresholdCaseSegments[case_index];
        int corner_base = (int)(horizontal_count + (size_t)width * (height - 1));

        for (k = 0; k < segments[0]; k++)
        {
          int endpoints[2];
          int ea = segments[1 + 2 * k];
          int eb = segments[2 + 2 * k];
          int j;

          if ((ea == 0 && eb == 2) || (ea == 2 && eb == 0))
          {
            if (stl == 2 && str == 2 && sbl != sbr)
              point_cols[ids[0]] = point_cols[ids[2]];
            else if (sbl == 2 && sbr == 2 && stl != str)
              point_cols[ids[2]] = point_cols[ids[0]];
          }
          else if ((ea == 1 && eb == 3) || (ea == 3 && eb == 1))
          {
            if (stl == 2 && sbl == 2 && str != sbr)
              point_rows[ids[3]] = point_rows[ids[1]];
            else if (str == 2 && sbr == 2 && stl != sbl)
              point_rows[ids[1]] = point_rows[ids[3]];
          }
          for (j = 0; j < 2; j++)
          {
            int endpoint = segments[1 + 2 * k + j];
            if (endpoint < 4)
            {
              endpoints[j] = ids[endpoint];
            }
            else
            {
              int corner = endpoint - 4;
              int dr = corner >= 2 ? 1 : 0;
              int dc = corner == 1 || corner == 3 ? 1 : 0;
              int id = corner_base + (r + dr) * width + c + dc;
              endpoints[j] = id;
              point_rows[id] = (float)(r + dr);
              point_cols[id] = (float)(c + dc);
            }
          }
          HtsXldThresholdAddLink(links, &link_count, max_links, cell_offsets,
                                 width, cell, endpoints[0], endpoints[1]);
        }
        continue;
      }
      if (npairs[code] == 0)
        continue;
      for (k = 0; k < npairs[code]; k++)
      {
        int ea = pairs[code][k * 2];
        int eb = pairs[code][k * 2 + 1];
        int a = ids[ea];
        int b = ids[eb];

        HtsXldThresholdAddLink(links, &link_count, max_links, cell_offsets,
                               width, cell, a, b);
      }
    }
  }
  cell_offsets[cells] = (int)link_count;
  if (!HtsXldThresholdTrace(proc_handle, links, link_count, cell_offsets,
                            width, height, point_rows, point_cols, rows, cols,
                            &keys, &kept, &capacity))
  {
    err = 7200;
    goto cleanup;
  }
  err = HProcSetOutObjKeys(proc_handle, 1, keys, kept);
  if (err == H_MSG_OK)
    kept = 0;

cleanup:
  for (r = 0; r < kept; r++)
    DBDelObject(proc_handle, keys[r]);
  free(keys);
  free(links);
  free(point_rows);
  free(point_cols);
  free(rows);
  free(cols);
  free(cell_offsets);
  free(allowed);
  return err;
}

void HtsOpThresholdSubPix(Hproc_handle proc_handle)
{
  Herror err = HtsThresholdSubPix(proc_handle);
  if (err != H_MSG_OK)
    HProcFail(proc_handle, err);
}

/* gen_contour_polygon_xld(Contour : : Row, Col) -- the points are stored as
   given, no closing point is appended, and length_xld measures the open
   polyline (3 sqrt 2 for four diagonal steps, not 4 sqrt 2). */
/* Publish n points as one XLD contour into object parameter `out_par`.
   get_shape_model_contours (hlib/matching/shapemodel.c) needs this: the model
   stores its points as plain coordinates, and the display procedure
   dev_display_shape_matching_results feeds the result to
   affine_trans_contour_xld, which requires a real XLD object. */
Herror HtsXldStoreContourKey(Hproc_handle proc_handle, double const* rows,
                             double const* cols, INT4_8 n, Hkey* key)
{
  Hcont* cont = HtsXldNewContour(n);
  INT4_8 i;

  if (cont == NULL)
    return 7200;
  for (i = 0; i < n; i++)
  {
    cont->row[i] = (HSUBCOOR)rows[i];
    cont->col[i] = (HSUBCOOR)cols[i];
  }
  if (HtsXldStoreKey(proc_handle, cont, XLD_CONTOUR_ID, HtsXldFreeContour,
                     key) != H_MSG_OK)
  {
    HtsXldFreeContour(proc_handle, cont);
    return 7200;
  }
  return H_MSG_OK;
}

Herror HtsXldPostContour(Hproc_handle proc_handle, int out_par,
                         double const* rows, double const* cols, INT4_8 n)
{
  Hkey key = NULL;
  Herror err = HtsXldStoreContourKey(proc_handle, rows, cols, n, &key);

  return err == H_MSG_OK ? HProcSetOutObjKeys(proc_handle, out_par, &key, 1) : err;
}

static Herror HtsGenContourPolygonXld(Hproc_handle ph)
{
  Hcpar* rows = NULL;
  Hcpar* cols = NULL;
  Hcont* cont;
  Hkey key = NULL;
  INT4_8 n = 0;
  INT4_8 nc = 0;
  INT4_8 i;
  Herror err;

  HCkP(HPGetCParNum(ph, 1, &n));
  HCkP(HPGetCParNum(ph, 2, &nc));
  if (n != nc)
    return 1402;
  if (n > 0)
  {
    err = HAlloc(ph, (size_t)n * sizeof(Hcpar), &rows);
    if (err == H_MSG_OK)
      err = HAlloc(ph, (size_t)n * sizeof(Hcpar), &cols);
    if (err != H_MSG_OK)
    {
      HFree(ph, rows);
      HFree(ph, cols);
      return err;
    }
    err = HPGetCPar(ph, 1, DOUBLE_PAR, rows, n, n, NULL);
    if (err == H_MSG_OK)
      err = HPGetCPar(ph, 2, DOUBLE_PAR, cols, n, n, NULL);
    if (err != H_MSG_OK)
    {
      HFree(ph, rows);
      HFree(ph, cols);
      return err;
    }
  }
  cont = HtsXldNewContour(n);
  if (cont == NULL)
  {
    HFree(ph, rows);
    HFree(ph, cols);
    return 7200;
  }
  for (i = 0; i < n; i++)
  {
    cont->row[i] = (HSUBCOOR)rows[i].par.d;
    cont->col[i] = (HSUBCOOR)cols[i].par.d;
  }
  HFree(ph, rows);
  HFree(ph, cols);
  err = HtsXldStoreKey(ph, cont, XLD_CONTOUR_ID, HtsXldFreeContour, &key);
  if (err != H_MSG_OK)
  {
    HtsXldFreeContour(ph, cont);
    return 7200;
  }
  err = HProcSetOutObjKeys(ph, 1, &key, 1);
  return err == H_MSG_OK ? H_MSG_OK : 7200;
}

void HtsOpGenContourPolygonXld(Hproc_handle ph)
{
  HProcFail(ph, HtsGenContourPolygonXld(ph));
}

/* gen_circle_contour_xld(Contour : : Row, Column, Radius, StartPhi, EndPhi,
 *                         Direction, Resolution)
 *
 * Tuple semantics measured with bin/hrun.exe (probe_gcc2/3/4/5):
 *   - one output contour per Row entry; Column must have the same length
 *     (#1402 "control parameter 2" otherwise), Radius / StartPhi / EndPhi /
 *     Resolution may be scalars or length N
 *   - the point at parameter phi sits at (Row - r*sin(phi), Col + r*cos(phi))
 *   - 'positive' walks phi from StartPhi up to EndPhi (EndPhi < StartPhi wraps
 *     by +2*pi), 'negative' walks it down (EndPhi > StartPhi wraps by -2*pi),
 *     so 0 -> pi/2 'negative' answers the 3/4 arc (49 points at r=10, res=1)
 *   - StartPhi == EndPhi answers a single point
 *   - points are spaced by CHORD length Resolution: the angular step is
 *     2*asin(Resolution/(2*r)) (full-precision dump: r=10, res=1 gives
 *     phi_k = k*0.1000417164 = k*2*asin(0.05)), the point count is
 *     ceil(span / step) + 1 and the last point is pinned to EndPhi exactly
 * The previous body answered only the first element of a tuple input and
 * walked 'positive' with +sin (mirrored traversal) -- both fixed here. */
void HtsOpGenCircleContourXld(Hproc_handle proc_handle)
{
  HProcParam* row_par   = HtsInCtrl(proc_handle, 0);
  HProcParam* col_par   = HtsInCtrl(proc_handle, 1);
  HProcParam* rad_par   = HtsInCtrl(proc_handle, 2);
  HProcParam* start_par = HtsInCtrl(proc_handle, 3);
  HProcParam* end_par   = HtsInCtrl(proc_handle, 4);
  HProcParam* order_par = HtsInCtrl(proc_handle, 5);
  HProcParam* res_par   = HtsInCtrl(proc_handle, 6);
  Hkey*       keys;
  INT4_8      n;
  INT4_8      i;
  Herror      err = H_MSG_OK;

  if (row_par == NULL || col_par == NULL || rad_par == NULL ||
      start_par == NULL || end_par == NULL || order_par == NULL ||
      res_par == NULL)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  n = row_par->num;
  if (col_par->num != n)
  {
    HProcFail(proc_handle, 1402);
    return;
  }
  if ((rad_par->num != n && rad_par->num != 1) ||
      (start_par->num != n && start_par->num != 1) ||
      (end_par->num != n && end_par->num != 1) ||
      (res_par->num != n && res_par->num != 1) ||
      (order_par->num != n && order_par->num != 1))
  {
    HProcFail(proc_handle, 1402);
    return;
  }
  keys = (Hkey*)calloc((size_t)(n > 0 ? n : 1), sizeof(Hkey));
  if (keys == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (i = 0; i < n && err == H_MSG_OK; i++)
  {
    double      row   = HtsElemDouble(row_par, i);
    double      col   = HtsElemDouble(col_par, i);
    double      rad   = HtsElemDouble(rad_par, rad_par->num == 1 ? 0 : i);
    double      start = HtsElemDouble(start_par, start_par->num == 1 ? 0 : i);
    double      end   = HtsElemDouble(end_par, end_par->num == 1 ? 0 : i);
    double      res   = HtsElemDouble(res_par, res_par->num == 1 ? 0 : i);
    char const* order = HtsElemString(order_par, order_par->num == 1 ? 0 : i);
    double*     rows;
    double*     cols;
    INT4_8      count;
    INT4_8      k;

    if (rad <= 0.0 || res <= 0.0 || order == NULL)
    {
      err = 1301;
      break;
    }
    if (strcmp(order, "negative") == 0)
    {
      if (end > start)
        end -= 2.0 * 3.14159265358979323846;
    }
    else if (strcmp(order, "positive") == 0)
    {
      if (end < start)
        end += 2.0 * 3.14159265358979323846;
    }
    else
    {
      err = 1301;
      break;
    }
    {
      double ratio = res / (2.0 * rad);
      double step  = ratio >= 1.0 ? 3.14159265358979323846
                                  : 2.0 * asin(ratio);
      double span  = fabs(end - start);
      double dir   = end >= start ? 1.0 : -1.0;

      count = (INT4_8)ceil(span / step) + 1;
      if (count < 1)
        count = 1;
      rows = (double*)malloc((size_t)count * sizeof(double));
      cols = (double*)malloc((size_t)count * sizeof(double));
      if (rows == NULL || cols == NULL)
      {
        free(rows);
        free(cols);
        err = 7200;
        break;
      }
      for (k = 0; k < count; k++)
      {
        double phi = k < count - 1 ? start + dir * (double)k * step : end;

        rows[k] = row - rad * sin(phi);
        cols[k] = col + rad * cos(phi);
      }
    }
    err = HtsXldStoreContourKey(proc_handle, rows, cols, count, keys + i);
    free(rows);
    free(cols);
  }
  if (err == H_MSG_OK)
    err = HProcSetOutObjKeys(proc_handle, 1, keys, n);
  else
  {
    INT4_8 j;

    for (j = 0; j < i; j++)
      if (keys[j] != NULL)
        DBDelObject(proc_handle, keys[j]);
  }
  free(keys);
  if (err != H_MSG_OK)
    HProcFail(proc_handle, err);
}

/* gen_cross_contour_xld(Contour : : Row, Col, Size, Angle) -- five points,
   walked as: (S/2) along -sin/+cos, then +sin/-cos, then the centre, then
   +cos/+sin and -cos/-sin.  The row component pairs with the first value of
   each bracket, the column with the second. */
void HtsOpGenCrossContourXld(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    row_par = HtsInCtrlSlotOf(ctx, 0);
  HProcParam*    col_par = HtsInCtrlSlotOf(ctx, 1);
  HProcParam*    size_par = HtsInCtrlSlotOf(ctx, 2);
  HProcParam*    angle_par = HtsInCtrlSlotOf(ctx, 3);
  Hkey*          keys;
  INT4_8         n;
  INT4_8         i;

  if (row_par == NULL || col_par == NULL || size_par == NULL ||
      angle_par == NULL)
    return;
  n = row_par->num;
  /* Row and Col give the contours; Size and Angle may be scalars (the shipped
     runtime answers length 30 for gen_cross_contour_xld(C, [10,20], [30,40],
     10, 0), i.e. one contour per centre with the single size reused). */
  if (col_par->num != n || (size_par->num != n && size_par->num != 1) ||
      (angle_par->num != n && angle_par->num != 1))
  {
    HProcFail(proc_handle, 1402);
    return;
  }
  keys = (Hkey*)calloc((size_t)(n > 0 ? n : 1), sizeof(Hkey));
  if (keys == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (i = 0; i < n; i++)
  {
    double  r = HtsElemDouble(row_par, i);
    double  c = HtsElemDouble(col_par, i);
    double  h = HtsElemDouble(size_par, size_par->num == 1 ? 0 : i) / 2.0;
    double  a = HtsElemDouble(angle_par, angle_par->num == 1 ? 0 : i);
    double  sn = sin(a);
    double  cs = cos(a);
    Hcont*  cont = HtsXldNewContour(5);

    if (cont == NULL)
    {
      INT4_8 j;
      for (j = 0; j < i; j++)
        DBDelObject(proc_handle, keys[j]);
      free(keys);
      HProcFail(proc_handle, 7200);
      return;
    }
    cont->row[0] = (HSUBCOOR)(r - h * sn);
    cont->col[0] = (HSUBCOOR)(c + h * cs);
    cont->row[1] = (HSUBCOOR)(r + h * sn);
    cont->col[1] = (HSUBCOOR)(c - h * cs);
    cont->row[2] = (HSUBCOOR)r;
    cont->col[2] = (HSUBCOOR)c;
    cont->row[3] = (HSUBCOOR)(r + h * cs);
    cont->col[3] = (HSUBCOOR)(c + h * sn);
    cont->row[4] = (HSUBCOOR)(r - h * cs);
    cont->col[4] = (HSUBCOOR)(c - h * sn);
    if (HtsXldStoreKey(proc_handle, cont, XLD_CONTOUR_ID, HtsXldFreeContour,
                       &keys[i]) != H_MSG_OK)
    {
      INT4_8 j;
      HtsXldFreeContour(proc_handle, cont);
      for (j = 0; j < i; j++)
        DBDelObject(proc_handle, keys[j]);
      free(keys);
      HProcFail(proc_handle, 7200);
      return;
    }
  }
  if (HProcSetOutObjKeys(proc_handle, 1, keys, n) != H_MSG_OK)
    HProcFail(proc_handle, 7200);
  free(keys);
}

/* get_contour_xld(Contour : : : Row, Col) */
static Herror HtsGetContourXld(Hproc_handle ph)
{
  Hkey object_key = NULL;
  Hkey contour_key = NULL;
  Hcont* cont = NULL;
  double* rows = NULL;
  double* cols = NULL;
  INT4_8 n;
  INT4_8 i;
  int type = 0;
  Herror err;

  if (HProcInObjComponentCount(ph, 1) <= 0)
  {
    err = HtsOutDoubles(ph, 0, NULL, 0);
    if (err == H_MSG_OK)
      err = HtsOutDoubles(ph, 1, NULL, 0);
    return err;
  }
  HGetObj(ph, 1, 1, &object_key);
  HCkP(HPGetComp(ph, object_key, 0, &contour_key));
  err = DBFetchXLD(ph, contour_key, &type, (void**)&cont, NULL, NULL);
  if (err != H_MSG_OK)
    return err;
  if (cont == NULL || type != XLD_CONTOUR_ID)
    return 1201;
  n = (INT4_8)cont->num;
  err = HAlloc(ph, (size_t)(n > 0 ? n : 1) * sizeof(double), &rows);
  if (err == H_MSG_OK)
    err = HAlloc(ph, (size_t)(n > 0 ? n : 1) * sizeof(double), &cols);
  if (err != H_MSG_OK)
  {
    HFree(ph, rows);
    HFree(ph, cols);
    return 7200;
  }
  for (i = 0; i < n; i++)
  {
    rows[i] = (double)cont->row[i];
    cols[i] = (double)cont->col[i];
  }
  err = HtsOutDoubles(ph, 0, rows, n);
  if (err == H_MSG_OK)
    err = HtsOutDoubles(ph, 1, cols, n);
  HFree(ph, rows);
  HFree(ph, cols);
  return err == H_MSG_OK ? H_MSG_OK : 7200;
}

void HtsOpGetContourXld(Hproc_handle ph) { HProcFail(ph, HtsGetContourXld(ph)); }

/* length_xld(Contour : : : Length) -- sum of the euclidean distances between
   consecutive points; the polyline is open, so a closed contour must repeat
   its first point (which is what gen_region_contour_xld's example does). */
void HtsOpLengthXld(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  INT4_8         comps = HProcInObjComponentCount(proc_handle, 1);
  double*        lengths;
  INT4_8         k;

  if (comps <= 0)
  {
    if (HtsOutDoubles(proc_handle, 0, NULL, 0) != H_MSG_OK)
      HProcFail(proc_handle, 7200);
    return;
  }
  lengths = (double*)calloc((size_t)comps, sizeof(double));
  if (lengths == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (k = 0; k < comps; k++)
  {
    int    type = 0;
    Hcont* cont = (Hcont*)HProcInObjXld(proc_handle, 1, k, &type, NULL, NULL);
    INT4_8 i;

    if (cont == NULL || type != XLD_CONTOUR_ID)
    {
      free(lengths);
      HProcFail(proc_handle, 1201);
      return;
    }
    for (i = 1; i < (INT4_8)cont->num; i++)
    {
      double dr = (double)cont->row[i] - (double)cont->row[i - 1];
      double dc = (double)cont->col[i] - (double)cont->col[i - 1];

      lengths[k] += sqrt(dr * dr + dc * dc);
    }
  }
  if (HtsOutDoubles(proc_handle, 0, lengths, comps) != H_MSG_OK)
    HProcFail(proc_handle, 7200);
  free(lengths);
}

/* Fill a closed polygon into runlength form.  A pixel is inside when its
   centre lies in [x_enter, x_leave] inclusive, which reproduces the measured
   gen_region_contour_xld answer for the 11x11 outline: area 121, not 100. */
static Hrlregion* HtsXldFillPolygon(Hcont const* cont)
{
  INT4_8    n = (INT4_8)cont->num;
  INT4_8    i;
  double    minr;
  double    maxr;
  INT4_8    r;
  INT4_8    max_runs;
  Hrlregion* region;
  double*   xs;

  if (n < 3)
    return NULL;
  minr = maxr = (double)cont->row[0];
  for (i = 1; i < n; i++)
  {
    double v = (double)cont->row[i];

    if (v < minr)
      minr = v;
    if (v > maxr)
      maxr = v;
  }
  max_runs = (INT4_8)(maxr - minr + 1.0) * (n + 1);
  if (max_runs < 1)
    return NULL;
  region = HtsRegionAlloc((size_t)max_runs);
  if (region == NULL)
    return NULL;
  xs = (double*)malloc((size_t)n * sizeof(double));
  if (xs == NULL)
  {
    free(region);
    return NULL;
  }
  for (r = (INT4_8)floor(minr); r <= (INT4_8)ceil(maxr); r++)
  {
    INT4_8 hits = 0;
    INT4_8 a;

    for (i = 0; i < n; i++)
    {
      INT4_8 j = (i + 1 == n) ? 0 : i + 1;
      double y0 = (double)cont->row[i];
      double y1 = (double)cont->row[j];
      double x0 = (double)cont->col[i];
      double x1 = (double)cont->col[j];

      if (y0 == y1)
        continue;
      if ((double)r < y0 && (double)r < y1)
        continue;
      if ((double)r > y0 && (double)r > y1)
        continue;
      xs[hits++] = x0 + ((double)r - y0) * (x1 - x0) / (y1 - y0);
    }
    /* insertion sort: at most n entries, and n is small for the contours the
       generators build */
    for (a = 1; a < hits; a++)
    {
      double v = xs[a];
      INT4_8 b = a - 1;

      while (b >= 0 && xs[b] > v)
      {
        xs[b + 1] = xs[b];
        b--;
      }
      xs[b + 1] = v;
    }
    for (a = 0; a + 1 < hits; a += 2)
    {
      INT4_8 cb = (INT4_8)ceil(xs[a] - 1e-9);
      INT4_8 ce = (INT4_8)floor(xs[a + 1] + 1e-9);

      if (cb <= ce && HtsRegionAddRun(region, (int)r, (int)cb, (int)ce) != H_MSG_OK)
      {
        free(xs);
        free(region);
        return NULL;
      }
    }
  }
  free(xs);
  return region;
}

/* gen_region_contour_xld(Contour : Region : Mode) -- only 'filled' is
   implemented; the shipped 'margin' mode is untested here, so it answers
   1303 rather than a region it would not have produced. */
void HtsOpGenRegionContourXld(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx = p->ctx;
  HProcParam*    mode_par = HtsInCtrlSlotOf(ctx, 0);
  Hcont*         cont;
  Hrlregion*     region;
  int            type = 0;

  if (mode_par == NULL)
    return;
  if (strcmp(HtsElemString(mode_par, 0), "filled") != 0)
  {
    HProcFail(proc_handle, 1303);
    return;
  }
  cont = (Hcont*)HProcInObjXld(proc_handle, 1, 0, &type, NULL, NULL);
  if (cont == NULL || type != XLD_CONTOUR_ID)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  region = HtsXldFillPolygon(cont);
  if (region == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  if (HProcSetOutObjRegion(proc_handle, 1, region) != H_MSG_OK)
  {
    free(region);
    HProcFail(proc_handle, 7200);
  }
}

static Herror HtsUnionCollinearContoursXld(Hproc_handle proc_handle)
{
  INT4_8 comps = HProcInObjComponentCount(proc_handle, 1);
  HtsEcc200Contour* contours = NULL;
  Hkey* keys = NULL;
  HProcParam* mode_slot;
  char const* mode;
  double values[4];
  INT4_8 out = -1;
  INT4_8 stored = 0;
  INT4_8 i;
  Herror err = H_MSG_OK;

  for (i = 0; i < 4; i++)
  {
    HProcParam* slot = HtsInCtrl(proc_handle, (int)i);
    if (slot == NULL || slot->num != 1)
      return 1401 + (Herror)i;
    values[i] = HtsElemDouble(slot, 0);
    if (values[i] < 0.0)
      return 1301 + (Herror)i;
  }
  if (values[3] > 3.14159265358979323846 / 4.0)
    return 1304;
  mode_slot = HtsInCtrl(proc_handle, 4);
  if (mode_slot == NULL || mode_slot->num != 1)
    return 1405;
  mode = HtsElemString(mode_slot, 0);
  if (mode == NULL ||
      (strcmp(mode, "attr_keep") != 0 && strcmp(mode, "attr_forget") != 0))
    return 1305;
  if (comps <= 0)
    return HProcSetOutObjKeys(proc_handle, 1, NULL, 0);
  contours = (HtsEcc200Contour*)calloc((size_t)comps, sizeof(HtsEcc200Contour));
  keys = (Hkey*)calloc((size_t)comps, sizeof(Hkey));
  if (contours == NULL || keys == NULL)
  {
    err = 7200;
    goto cleanup;
  }
  for (i = 0; i < comps; i++)
  {
    Hcont* src;
    int type = 0;
    INT4_8 j;
    INT4_8 n;

    src = (Hcont*)HProcInObjXld(proc_handle, 1, i, &type, NULL, NULL);
    if (src == NULL || type != XLD_CONTOUR_ID)
    {
      err = 1201;
      goto cleanup;
    }
    if (src->num < 1 ||
        (strcmp(mode, "attr_keep") == 0 &&
         (src->num_attrib > 0 || src->num_global > 0)))
    {
      err = 5056;
      goto cleanup;
    }
    n = (INT4_8)src->num;
    contours[i].rows = (float*)malloc((size_t)n * sizeof(float));
    contours[i].cols = (float*)malloc((size_t)n * sizeof(float));
    if (contours[i].rows == NULL || contours[i].cols == NULL)
    {
      err = 7200;
      goto cleanup;
    }
    contours[i].count = (int)n;
    for (j = 0; j < n; j++)
    {
      contours[i].rows[j] = (float)src->row[j];
      contours[i].cols[j] = (float)src->col[j];
    }
  }
  out = HtsEcc200UnionCollinear(contours, (int)comps, values[0], values[1],
                                values[2], values[3], 0.5);
  if (out < 0)
  {
    err = 7200;
    goto cleanup;
  }
  for (i = 0; i < out; i++)
  {
    Hcont* dst = HtsXldNewContour(0);
    if (dst == NULL)
    {
      err = 7200;
      goto cleanup;
    }
    dst->row = contours[i].rows;
    dst->col = contours[i].cols;
    dst->num = contours[i].count;
    contours[i].rows = NULL;
    contours[i].cols = NULL;
    if (HtsXldStoreKey(proc_handle, dst, XLD_CONTOUR_ID, HtsXldFreeContour,
                       &keys[stored]) != H_MSG_OK)
    {
      HtsXldFreeContour(proc_handle, dst);
      err = 7200;
      goto cleanup;
    }
    stored++;
  }
  if (HProcSetOutObjKeys(proc_handle, 1, keys, out) != H_MSG_OK)
    err = 7200;

cleanup:
  if (contours != NULL)
  {
    INT4_8 count = out >= 0 ? out : comps;
    for (i = 0; i < count; i++)
    {
      free(contours[i].rows);
      free(contours[i].cols);
    }
  }
  if (err != H_MSG_OK)
    for (i = 0; i < stored; i++)
      DBDelObject(proc_handle, keys[i]);
  free(contours);
  free(keys);
  return err;
}

void HtsOpUnionCollinearContoursXld(Hproc_handle proc_handle)
{
  HProcFail(proc_handle, HtsUnionCollinearContoursXld(proc_handle));
}

/* affine_trans_contour_xld(Contours : ContoursAffineTrans : HomMat2D)
 *
 * Shipped answers (tests/hdev/contour_affine.hdev):
 *   (0,0) (10,10) (20,0) with [1,0,0,0,1,0] -> unchanged
 *   with [2,0,5, 0,3,7]  -> row 5.5, 25.5, 45.5   col 8, 38, 8
 *   with [0,-1,100, 1,0,200] -> row 99, 89, 99    col 200, 210, 220
 *   with the 45 degree rotation [c,-c,0, c,c,0] -> row -0.5, -0.5, 13.6421
 *                                                  col 0.207107, 14.3492, 14.3492
 *
 * So the points are transformed around the pixel centres, i.e.
 *     row' = m0*row + m1*col + m2 + 0.5*(m0 + m1 - 1)
 *     col' = m3*row + m4*col + m5 + 0.5*(m3 + m4 - 1)
 * which is M*(row+0.5, col+0.5) - 0.5, the same convention affine_trans_pixel
 * uses.  The identity matrix therefore leaves the points untouched. */
void HtsOpAffineTransContourXld(Hproc_handle proc_handle)
{
  HProcInstance* p     = (HProcInstance*)proc_handle;
  HProcContext*  ctx   = p->ctx;
  HProcParam*    slot  = HtsInCtrlSlotOf(ctx, 0);
  INT4_8         comps = HProcInObjComponentCount(proc_handle, 1);
  double         m[6];
  double         roff;
  double         coff;
  Hkey*          keys;
  INT4_8         k;

  if (slot == NULL || slot->num < 6 || comps <= 0)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  for (k = 0; k < 6; k++)
    m[k] = HtsElemDouble(slot, k);
  roff = 0.5 * (m[0] + m[1] - 1.0);
  coff = 0.5 * (m[3] + m[4] - 1.0);

  keys = (Hkey*)malloc((size_t)comps * sizeof(Hkey));
  if (keys == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (k = 0; k < comps; k++)
  {
    Hcont* src;
    Hcont* dst;
    int    type = 0;
    INT4_8 i;
    INT4_8 n;

    src = (Hcont*)HProcInObjXld(proc_handle, 1, k, &type, NULL, NULL);
    if (src == NULL || type != XLD_CONTOUR_ID)
    {
      INT4_8 j;
      for (j = 0; j < k; j++)
        DBDelObject(proc_handle, keys[j]);
      free(keys);
      HProcFail(proc_handle, 1201);
      return;
    }
    n = (INT4_8)src->num;
    dst = HtsXldNewContour(n);
    if (dst == NULL)
    {
      INT4_8 j;
      for (j = 0; j < k; j++)
        DBDelObject(proc_handle, keys[j]);
      free(keys);
      HProcFail(proc_handle, 7200);
      return;
    }

    for (i = 0; i < n; i++)
    {
      double const r = (double)src->row[i];
      double const c = (double)src->col[i];

      dst->row[i] = (HSUBCOOR)(m[0] * r + m[1] * c + m[2] + roff);
      dst->col[i] = (HSUBCOOR)(m[3] * r + m[4] * c + m[5] + coff);
    }
    dst->num = (HITEMCNT)n;
    if (HtsXldStoreKey(proc_handle, dst, XLD_CONTOUR_ID, HtsXldFreeContour,
                       &keys[k]) != H_MSG_OK)
    {
      INT4_8 j;
      HtsXldFreeContour(proc_handle, dst);
      for (j = 0; j < k; j++)
        DBDelObject(proc_handle, keys[j]);
      free(keys);
      HProcFail(proc_handle, 7200);
      return;
    }
  }
  if (HProcSetOutObjKeys(proc_handle, 1, keys, comps) != H_MSG_OK)
    HProcFail(proc_handle, 7200);
  free(keys);
}
/* gen_rectangle2_contour_xld(Rectangle : : Row, Column, Phi, Length1, Length2 : )
 *
 * Measured on the shipped bin/hrun.exe with (100,200,0.5,40,20), which answers
 * five points -- the four corners and the first one repeated to close:
 *
 *   ( 63.2713, 225.515)  (101.625, 155.308)  (136.729, 174.485)
 *   ( 98.3746, 244.692)  ( 63.2713, 225.515)
 *
 * With u = (-sin Phi, cos Phi) and v = (cos Phi, sin Phi) (row, column) those
 * are centre + L1*u - L2*v, centre - L1*u - L2*v, centre - L1*u + L2*v and
 * centre + L1*u + L2*v.  length_xld answers 240 = 2*(40+20)*2. */
void HtsOpGenRectangle2ContourXld(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  double const   row = HtsElemDouble(HtsInCtrlSlotOf(p->ctx, 0), 0);
  double const   col = HtsElemDouble(HtsInCtrlSlotOf(p->ctx, 1), 0);
  double const   phi = HtsElemDouble(HtsInCtrlSlotOf(p->ctx, 2), 0);
  double const   l1 = HtsElemDouble(HtsInCtrlSlotOf(p->ctx, 3), 0);
  double const   l2 = HtsElemDouble(HtsInCtrlSlotOf(p->ctx, 4), 0);
  double const   sn = sin(phi);
  double const   cs = cos(phi);
  double const   ur = -sn;
  double const   uc = cs;
  double const   vr = cs;
  double const   vc = sn;
  static int const sgn[5][2] = {{1, -1}, {-1, -1}, {-1, 1}, {1, 1}, {1, -1}};
  Hcont*         cont = HtsXldNewContour(5);
  Hkey           key = NULL;
  int            i;

  if (cont == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (i = 0; i < 5; i++)
  {
    double const a = (double)sgn[i][0] * l1;
    double const b = (double)sgn[i][1] * l2;

    cont->row[i] = (HSUBCOOR)(row + a * ur + b * vr);
    cont->col[i] = (HSUBCOOR)(col + a * uc + b * vc);
  }
  cont->num = 5;
  if (HtsXldStoreKey(proc_handle, cont, XLD_CONTOUR_ID, HtsXldFreeContour, &key) !=
      H_MSG_OK)
  {
    HtsXldFreeContour(proc_handle, cont);
    HProcFail(proc_handle, 7200);
    return;
  }
  if (HProcSetOutObjKeys(proc_handle, 1, &key, 1) != H_MSG_OK)
    HProcFail(proc_handle, 7200);
}

/* close_contours_xld(Contours : ClosedContours : : )
 *
 * Measured: the open polygon (0,0) (0,10) (10,10) becomes
 * (0,0) (0,10) (10,10) (0,0) with length 34.1421 = 10 + 10 + 10*sqrt(2).
 * A contour that already ends where it starts is passed through unchanged. */
void HtsOpCloseContoursXld(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  INT4_8         total = 0;
  Hkey*          keys;
  INT4_8         i = 0;
  INT4_8         k;

  if (DBObjectCount(proc_handle, HProcInObjHandle(p->ctx, 1), &total) !=
          H_MSG_OK ||
      total < 1)
  {
    (void)HProcSetOutObjKeys(proc_handle, 1, NULL, 0);
    return;
  }
  keys = (Hkey*)calloc((size_t)total, sizeof(Hkey));
  if (keys == NULL)
  {
    HProcFail(proc_handle, 7200);
    return;
  }
  for (k = 0; k < total; k++)
  {
    int    type = 0;
    Hcont* src = (Hcont*)HProcInObjXld(proc_handle, 1, k, &type, NULL, NULL);
    Hcont* dst;
    INT4_8 n;
    bool   closed;

    if (src == NULL || type != XLD_CONTOUR_ID || src->num < 1)
      continue;
    n = (INT4_8)src->num;
    closed = (src->row[0] == src->row[n - 1] && src->col[0] == src->col[n - 1]);
    dst = HtsXldNewContour(closed ? n : n + 1);
    if (dst == NULL)
      break;
    memcpy(dst->row, src->row, (size_t)n * sizeof(HSUBCOOR));
    memcpy(dst->col, src->col, (size_t)n * sizeof(HSUBCOOR));
    if (!closed)
    {
      dst->row[n] = src->row[0];
      dst->col[n] = src->col[0];
      n++;
    }
    dst->num = (HITEMCNT)n;
    if (HtsXldStoreKey(proc_handle, dst, XLD_CONTOUR_ID, HtsXldFreeContour,
                       &keys[i]) != H_MSG_OK)
    {
      HtsXldFreeContour(proc_handle, dst);
      break;
    }
    i++;
  }
  if (HProcSetOutObjKeys(proc_handle, 1, keys, i) != H_MSG_OK)
    HProcFail(proc_handle, 7200);
  free(keys);
}

/* ------------------------------------------------------------------------- */
/* gen_contour_region_xld @70                                                */
/* ------------------------------------------------------------------------- */

/* The region as a pixel set plus a per-edge "already walked" flag. */
typedef struct
{
  int            r0;
  int            c0;
  int            w;
  int            h;
  unsigned char* mask;
  unsigned char* used;
} HtsXRWalk;

static int HtsXRAt(HtsXRWalk const* m, int r, int c)
{
  int const rr = r - m->r0;
  int const cc = c - m->c0;

  if (rr < 0 || cc < 0 || rr >= m->h || cc >= m->w)
    return 0;
  return m->mask[(size_t)rr * (size_t)m->w + (size_t)cc] != 0;
}

/* A border edge is a unit segment whose two sides differ: one side is inside
 * the region and the other is not.  The test is deliberately UNDIRECTED -- a
 * hole border walks the same way round its hole as the outer border walks
 * round the region, so an edge is a border edge regardless of which way it is
 * traversed.  (Measured: the hole of the difference below answers the same
 * -0.5 offsets and the same "negative" point order as the outer ring.) */
static int HtsXREdge(HtsXRWalk const* m, int i, int j, int di, int dj)
{
  if (dj == 1)  /* horizontal, (i,j)-(i,j+1): above (i-1,j), below (i,j) */
    return HtsXRAt(m, i, j) != HtsXRAt(m, i - 1, j);
  if (dj == -1) /* horizontal, (i,j)-(i,j-1): above (i-1,j-1), below (i,j-1) */
    return HtsXRAt(m, i, j - 1) != HtsXRAt(m, i - 1, j - 1);
  if (di == 1)  /* vertical, (i,j)-(i+1,j): left (i,j-1), right (i,j) */
    return HtsXRAt(m, i, j - 1) != HtsXRAt(m, i, j);
  if (di == -1) /* vertical, (i,j)-(i-1,j): left (i-1,j-1), right (i-1,j) */
    return HtsXRAt(m, i - 1, j - 1) != HtsXRAt(m, i - 1, j);
  return 0;
}

/* The pixel inside the region that owns this edge, plus which of its four
 * sides the edge is (0 top, 1 right, 2 bottom, 3 left).  Naming the edge after
 * the INSIDE pixel makes the identity unique and, for 'center', names exactly
 * the pixel the shipped runtime prints. */
static void HtsXREdgeOwner(HtsXRWalk const* m, int i, int j, int di, int dj,
                           int* pr, int* pc, int* dir)
{
  if (dj != 0) /* horizontal edge; jmin is its left end column */
  {
    int const jmin = (dj > 0) ? j : (j - 1);

    if (HtsXRAt(m, i, jmin))
    {
      *pr = i;
      *pc = jmin;
      *dir = 0; /* the pixel's top side */
    }
    else
    {
      *pr = i - 1;
      *pc = jmin;
      *dir = 2; /* the pixel's bottom side */
    }
  }
  else /* vertical edge; imin is its top end row */
  {
    int const imin = (di > 0) ? i : (i - 1);

    if (HtsXRAt(m, imin, j - 1))
    {
      *pr = imin;
      *pc = j - 1;
      *dir = 1; /* the pixel's right side */
    }
    else
    {
      *pr = imin;
      *pc = j;
      *dir = 3; /* the pixel's left side */
    }
  }
}

static int HtsXREdgeUsed(HtsXRWalk const* m, int i, int j, int dr, int dc)
{
  int pr;
  int pc;
  int dir;

  HtsXREdgeOwner(m, i, j, dr, dc, &pr, &pc, &dir);
  {
    int const rr = pr - m->r0;
    int const cc = pc - m->c0;

    if (rr < 0 || cc < 0 || rr >= m->h || cc >= m->w)
      return 1;
    return (m->used[(size_t)rr * (size_t)m->w + (size_t)cc] >>
            dir) & 1;
  }
}

static void HtsXREdgeMark(HtsXRWalk* m, int i, int j, int dr, int dc)
{
  int pr;
  int pc;
  int dir;

  HtsXREdgeOwner(m, i, j, dr, dc, &pr, &pc, &dir);
  {
    int const rr = pr - m->r0;
    int const cc = pc - m->c0;

    if (rr < 0 || cc < 0 || rr >= m->h || cc >= m->w)
      return;
    m->used[(size_t)rr * (size_t)m->w + (size_t)cc] |= (unsigned char)(1u << dir);
  }
}

/* Prefer going straight, then turning left (-dc,dr), then right (dc,-dr), then
 * back.
 *
 * Straight first is what makes the trace 8-connected, i.e. what the shipped
 * runtime does.  Two pixels touching only at a corner share that corner, four
 * border edges meet there and straight-on is the only choice that merges them
 * into one self-touching ring; turning right would peel each pixel off as its
 * own ring.  Measured: a region of the two pixels (533,125) and (534,124)
 * answers ONE contour, not two. */
static int HtsXRNext(HtsXRWalk const* m, int i, int j, int dr, int dc,
                     int* ndr, int* ndc)
{
  int const cand[4][2] = {
      {dr, dc}, {-dc, dr}, {dc, -dr}, {-dr, -dc}};
  int k;

  for (k = 0; k < 4; k++)
  {
    int const a = cand[k][0];
    int const b = cand[k][1];

    if (!HtsXREdge(m, i, j, a, b))
      continue;
    if (HtsXREdgeUsed(m, i, j, a, b))
      continue;
    *ndr = a;
    *ndc = b;
    return 1;
  }
  return 0;
}

/* Walk one closed border ring starting from the edge leaving (i0,j0) along
 * (dr0,dc0).  Appends the vertices to *vr/*vc (growing them as needed) and
 * returns 0 when the ring is empty or out of memory. */
static int HtsXRWalkRing(HtsXRWalk* m, int i0, int j0, int dr0, int dc0,
                         int** vr, int** vc, int* num, int* cap)
{
  int i = i0;
  int j = j0;
  int dr = dr0;
  int dc = dc0;
  int guard;
  int n = 0;

  *num = 0;
  for (guard = 0; guard < 4 * (m->w + m->h) + 16; guard++)
  {
    HtsXREdgeMark(m, i, j, dr, dc);
    if (n + 1 >= *cap)
    {
      int   ncap = (*cap == 0) ? 256 : (*cap * 2);
      int*  nr = (int*)realloc(*vr, (size_t)ncap * sizeof(int));
      int*  nc2;

      if (nr == NULL)
        return 0;
      *vr = nr;
      nc2 = (int*)realloc(*vc, (size_t)ncap * sizeof(int));
      if (nc2 == NULL)
        return 0;
      *vc = nc2;
      *cap = ncap;
    }
    (*vr)[n] = i;
    (*vc)[n] = j;
    n++;
    i += dr;
    j += dc;
    if (i == i0 && j == j0)
      break;
    if (!HtsXRNext(m, i, j, dr, dc, &dr, &dc))
      break; /* open ring: should not happen for a valid region */
  }
  *num = n;
  return 1;
}

/* Rotate the ring so it starts at its smallest row and, within that row, its
 * largest column -- exactly where the shipped runtime starts.  Measured:
 * gen_rectangle1(10,20,40,60) starts at (9.5,60.5), and the hole of a
 * difference starts at (4.5,15.5) for the hole (5,5)-(15,15). */
static void HtsXRRotate(int* vr, int* vc, int n)
{
  int best = 0;
  int k;

  for (k = 1; k < n; k++)
  {
    if (vr[k] < vr[best] || (vr[k] == vr[best] && vc[k] > vc[best]))
      best = k;
  }
  if (best == 0)
    return;
  {
    int*  tr = (int*)malloc((size_t)n * sizeof(int));
    int*  tc = (int*)malloc((size_t)n * sizeof(int));
    int   k2;

    if (tr == NULL || tc == NULL)
    {
      free(tr);
      free(tc);
      return;
    }
    for (k2 = 0; k2 < n; k2++)
    {
      int const s = (best + k2) % n;

      tr[k2] = vr[s];
      tc[k2] = vc[s];
    }
    memcpy(vr, tr, (size_t)n * sizeof(int));
    memcpy(vc, tc, (size_t)n * sizeof(int));
    free(tr);
    free(tc);
  }
}

/* True when the ring is an outer border rather than a hole border.
 *
 * Take the ring's topmost-leftmost vertex -- its first vertex on the smallest
 * row.  The pixel immediately to the left of that vertex is outside the region
 * for an outer border (the border starts where the region starts) but inside
 * it for a hole (the hole is surrounded by region).  Checking the left
 * neighbour rather than the diagonal one is what separates the 16 outer rings
 * from the 27 holes of the clip threshold correctly. */
static int HtsXRRingIsOuter(HtsXRWalk const* m, int const* vr, int const* vc,
                            int n)
{
  int best = 0;
  int k;

  for (k = 1; k < n; k++)
    if (vr[k] < vr[best] || (vr[k] == vr[best] && vc[k] < vc[best]))
      best = k;
  return !HtsXRAt(m, vr[best], vc[best] - 1);
}

static int HtsXRBuildMask(HtsXRWalk* m, Hrlregion const* region)
{
  INT4_8 i;
  int    r0;
  int    c0;
  int    r1;
  int    c1;

  memset(m, 0, sizeof *m);
  if (region == NULL || region->num == 0)
    return 0;
  r0 = r1 = region->rl[0].l;
  c0 = c1 = region->rl[0].cb;
  for (i = 0; i < (INT4_8)region->num; i++)
  {
    if (region->rl[i].l < r0)
      r0 = region->rl[i].l;
    if (region->rl[i].l > r1)
      r1 = region->rl[i].l;
    if (region->rl[i].cb < c0)
      c0 = region->rl[i].cb;
    if (region->rl[i].ce > c1)
      c1 = region->rl[i].ce;
  }
  m->r0 = r0;
  m->c0 = c0;
  m->w = c1 - c0 + 1;
  m->h = r1 - r0 + 1;
  if (m->w <= 0 || m->h <= 0)
    return 0;
  m->mask = (unsigned char*)calloc((size_t)m->w * (size_t)m->h, 1);
  m->used = (unsigned char*)calloc((size_t)m->w * (size_t)m->h, 1);
  if (m->mask == NULL || m->used == NULL)
  {
    free(m->mask);
    free(m->used);
    m->mask = NULL;
    m->used = NULL;
    return 0;
  }
  for (i = 0; i < (INT4_8)region->num; i++)
  {
    INT4_8 c;

    for (c = region->rl[i].cb; c <= region->rl[i].ce; c++)
    {
      int const rr = (int)region->rl[i].l - r0;
      int const cc = (int)c - c0;

      if (rr >= 0 && rr < m->h && cc >= 0 && cc < m->w)
        m->mask[(size_t)rr * (size_t)m->w + (size_t)cc] = 1;
    }
  }
  return 1;
}

static void HtsXRFreeMask(HtsXRWalk* m)
{
  free(m->mask);
  free(m->used);
  m->mask = NULL;
  m->used = NULL;
}

/* Append one ring to the key list as an XLD contour. */
static int HtsXRStoreRing(HtsXRWalk const* m, Hproc_handle proc_handle,
                          int const* vr, int const* vc, int n, int center,
                          Hkey** keys, INT4_8* kept, INT4_8* cap)
{
  Hcont* cont;
  int    npts;
  int    k;

  if (n < 2)
    return 0;
  /* 'center' names the pixels the ring's edges belong to, so consecutive
     duplicates (a corner pixel owns two edges) collapse and the ring closes on
     its first pixel: the 31x41 rectangle answers 141 points = 31+40+30+40. */
  if (center)
  {
    int* pr = (int*)malloc((size_t)n * sizeof(int));
    int* pc = (int*)malloc((size_t)n * sizeof(int));
    int  cnt = 0;

    if (pr == NULL || pc == NULL)
    {
      free(pr);
      free(pc);
      return 0;
    }
    for (k = 0; k < n; k++)
    {
      int const dr = vr[(k + 1) % n] - vr[k];
      int const dc = vc[(k + 1) % n] - vc[k];
      int       r;
      int       c;
      int       dir;

      HtsXREdgeOwner(m, vr[k], vc[k], dr, dc, &r, &c, &dir);
      if (cnt > 0 && pr[cnt - 1] == r && pc[cnt - 1] == c)
        continue;
      pr[cnt] = r;
      pc[cnt] = c;
      cnt++;
    }
    if (cnt > 0 && pr[0] == pr[cnt - 1] && pc[0] == pc[cnt - 1])
      cnt--;
    cont = HtsXldNewContour((INT4_8)cnt + 1);
    if (cont == NULL)
    {
      free(pr);
      free(pc);
      return 0;
    }
    for (k = 0; k < cnt; k++)
    {
      cont->row[k] = (HSUBCOOR)pr[k];
      cont->col[k] = (HSUBCOOR)pc[k];
    }
    cont->row[cnt] = (HSUBCOOR)pr[0];
    cont->col[cnt] = (HSUBCOOR)pc[0];
    npts = cnt + 1;
    free(pr);
    free(pc);
  }
  else
  {
    cont = HtsXldNewContour((INT4_8)n + 1);
    if (cont == NULL)
      return 0;
    for (k = 0; k < n; k++)
    {
      cont->row[k] = (HSUBCOOR)((double)vr[k] - 0.5);
      cont->col[k] = (HSUBCOOR)((double)vc[k] - 0.5);
    }
    cont->row[n] = cont->row[0];
    cont->col[n] = cont->col[0];
    npts = n + 1;
  }
  cont->num = (HITEMCNT)npts;
  if (*kept >= *cap)
  {
    INT4_8 ncap = (*cap == 0) ? 8 : (*cap * 2);
    Hkey*  nk = (Hkey*)realloc(*keys, (size_t)ncap * sizeof(Hkey));

    if (nk == NULL)
    {
      HtsXldFreeContour(proc_handle, cont);
      return 0;
    }
    *keys = nk;
    *cap = ncap;
  }
  if (HtsXldStoreKey(proc_handle, cont, XLD_CONTOUR_ID, HtsXldFreeContour,
                     &(*keys)[*kept]) != H_MSG_OK)
  {
    HtsXldFreeContour(proc_handle, cont);
    return 0;
  }
  (*kept)++;
  return 1;
}

/* gen_contour_region_xld(Regions : Contours : Mode : )
 *
 * Mode is 'border', 'border_holes' or 'center'; anything else is #1301
 * (measured: 'border_center' answers #1301).
 *
 *   'border'        outer border only, pixel borders at half coordinates
 *   'border_holes'  outer border plus one ring per hole
 *   'center'        outer border only, pixel centres
 *
 * Measured on gen_rectangle1(10,20,40,60): 'border' starts at (9.5,60.5) and
 * runs right side down, bottom leftwards, left side up, top rightwards, 145
 * points closed (144 unit edges).  'center' starts at (10,60) with 141 points,
 * i.e. the same walk named by pixels instead of vertices.  A difference with a
 * (5,5)-(15,15) hole answers 1 contour for 'border' and 2 for 'border_holes',
 * the second starting at (4.5,15.5), and both rings are traced in the same
 * direction. */
static Hcont* HtsXldRectangleContour(Hrlregion const* region, int center)
{
  HIMGCOOR r0;
  HIMGCOOR r1;
  HIMGCOOR c0;
  HIMGCOOR c1;
  int      height;
  int      width;
  int      i;
  INT4_8   n = 0;
  Hcont*   cont;

  if (region == NULL || region->num == 0 || region->is_compl)
    return NULL;
  r0 = region->rl[0].l;
  r1 = region->rl[region->num - 1].l;
  c0 = region->rl[0].cb;
  c1 = region->rl[0].ce;
  height = r1 - r0 + 1;
  width = c1 - c0 + 1;
  for (i = 0; i < (int)region->num; i++)
    if (region->rl[i].l != r0 + i || region->rl[i].cb != c0 ||
        region->rl[i].ce != c1)
      return NULL;
  if (center && (height < 2 || width < 2))
    return NULL;
  cont = HtsXldNewContour(center ? 2 * (height + width) - 3
                                 : 2 * (height + width) + 1);
  if (cont == NULL)
    return NULL;
  if (center)
  {
    for (i = 0; i < height; i++)
    {
      cont->row[n] = r0 + i;
      cont->col[n++] = c1;
    }
    for (i = 1; i < width; i++)
    {
      cont->row[n] = r1;
      cont->col[n++] = c1 - i;
    }
    for (i = 1; i < height; i++)
    {
      cont->row[n] = r1 - i;
      cont->col[n++] = c0;
    }
    for (i = 1; i < width; i++)
    {
      cont->row[n] = r0;
      cont->col[n++] = c0 + i;
    }
  }
  else
  {
    for (i = 0; i <= height; i++)
    {
      cont->row[n] = r0 - 0.5 + i;
      cont->col[n++] = c1 + 0.5;
    }
    for (i = 1; i <= width; i++)
    {
      cont->row[n] = r1 + 0.5;
      cont->col[n++] = c1 + 0.5 - i;
    }
    for (i = 1; i <= height; i++)
    {
      cont->row[n] = r1 + 0.5 - i;
      cont->col[n++] = c0 - 0.5;
    }
    for (i = 1; i <= width; i++)
    {
      cont->row[n] = r0 - 0.5;
      cont->col[n++] = c0 - 0.5 + i;
    }
  }
  return cont;
}

void HtsOpGenContourRegionXld(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcParam*    mode_slot = HtsInCtrlSlotOf(p->ctx, 0);
  char const*    mode;
  int            want_holes;
  int            center;
  INT4_8         total = 0;
  Hkey*          keys = NULL;
  INT4_8         kept = 0;
  INT4_8         cap = 0;
  INT4_8         k;

  if (mode_slot == NULL)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  mode = HtsElemString(mode_slot, 0);
  if (mode == NULL)
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  if (_stricmp(mode, "border") == 0)
  {
    want_holes = 0;
    center = 0;
  }
  else if (_stricmp(mode, "border_holes") == 0)
  {
    want_holes = 1;
    center = 0;
  }
  else if (_stricmp(mode, "center") == 0)
  {
    want_holes = 0;
    center = 1;
  }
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
  if (total == 1)
  {
    Hcont* cont = HtsXldRectangleContour(
        HProcInObjRegionAt(proc_handle, 1, 0), center);

    if (cont != NULL)
    {
      Hkey key = NULL;

      if (HtsXldStoreKey(proc_handle, cont, XLD_CONTOUR_ID, HtsXldFreeContour,
                         &key) != H_MSG_OK)
      {
        HtsXldFreeContour(proc_handle, cont);
        HProcFail(proc_handle, 7200);
      }
      else if (HProcSetOutObjKeys(proc_handle, 1, &key, 1) != H_MSG_OK)
        HProcFail(proc_handle, 7200);
      return;
    }
  }
  for (k = 0; k < total; k++)
  {
    Hrlregion* rl = HProcInObjRegionAt(proc_handle, 1, k);
    HtsXRWalk  walk;
    int        i;
    int        j;

    if (rl == NULL || !HtsXRBuildMask(&walk, rl))
      continue;
    for (i = walk.r0; i <= walk.r0 + walk.h; i++)
      for (j = walk.c0; j <= walk.c0 + walk.w; j++)
      {
        static int const dirs[4][2] = {{0, 1}, {1, 0}, {0, -1}, {-1, 0}};
        int              d;

        for (d = 0; d < 4; d++)
        {
          int  dr = dirs[d][0];
          int  dc = dirs[d][1];
          int* vr = NULL;
          int* vc = NULL;
          int  num = 0;
          int  vcap = 0;

          if (!HtsXREdge(&walk, i, j, dr, dc))
            continue;
          if (HtsXREdgeUsed(&walk, i, j, dr, dc))
            continue;
          if (!HtsXRWalkRing(&walk, i, j, dr, dc, &vr, &vc, &num, &vcap))
          {
            free(vr);
            free(vc);
            continue;
          }
          if (num >= 2)
          {
            int const outer = HtsXRRingIsOuter(&walk, vr, vc, num);

            if (outer || want_holes)
            {
              HtsXRRotate(vr, vc, num);
              (void)HtsXRStoreRing(&walk, proc_handle, vr, vc, num, center,
                                   &keys, &kept, &cap);
            }
          }
          free(vr);
          free(vc);
        }
      }
    HtsXRFreeMask(&walk);
  }
  if (HProcSetOutObjKeys(proc_handle, 1, keys, kept) != H_MSG_OK)
    HProcFail(proc_handle, 7200);
  free(keys);
}

/* area_center_xld(Contours : : : Area, Row, Column, PointOrder)
 *
 * Shoelace over the polygon the contour describes, closed implicitly: the last
 * point joins the first.  Measured on the shipped bin/hrun.exe:
 *
 *   (0,0) (0,10) (5,5)                 Area  25, Row 1.66667, Column 5
 *   (0,0) (0,9) (3,9) (3,0)            Area  27, Row 1.5,     Column 4.5
 *   (0,0) (0,8) (4,8) (4,4) (2,4)      Area  20, Row 1.73333, Column 5.33333
 *
 * The concave last one separates the two candidate centre formulas: the vertex
 * average is (2.0,4.8) while the shoelace centroid is (1.73333,5.33333) and
 * that is what the shipped runtime answers, so Row and Column are the AREA
 * centroid (1/(3s) * sum((r_i+r_{i+1}) * cross_i) etc.), not the mean of the
 * points.  For a triangle and a rectangle both formulas coincide, which is why
 * the simpler cases cannot tell them apart.
 *
 * PointOrder is "negative" when s > 0 and "positive" otherwise, with rows
 * running downwards: (0,0)(0,10)(10,10)(10,0) answers "negative" and the
 * reversed order "positive".  A contour with fewer than three distinct points,
 * or one that encloses no area, answers 0/0/0 and "positive".
 *
 * Several contours answer one tuple element each. */
void HtsOpAreaCenterXld(Hproc_handle proc_handle)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  static char s_neg[] = "negative";
  static char s_pos[] = "positive";
  INT4_8         total = 0;
  double*        areas;
  double*        rows;
  double*        cols;
  char const**   orders;
  INT4_8         i;

  if (DBObjectCount(proc_handle, HProcInObjHandle(p->ctx, 1), &total) !=
          H_MSG_OK ||
      total < 1)
  {
    HtsOutDoubles(proc_handle, 0, NULL, 0);
    HtsOutDoubles(proc_handle, 1, NULL, 0);
    HtsOutDoubles(proc_handle, 2, NULL, 0);
    HtsOutStrings(proc_handle, 3, NULL, 0);
    return;
  }
  areas = (double*)calloc((size_t)total, sizeof(double));
  rows = (double*)calloc((size_t)total, sizeof(double));
  cols = (double*)calloc((size_t)total, sizeof(double));
  orders = (char const**)calloc((size_t)total, sizeof(char const*));
  if (areas == NULL || rows == NULL || cols == NULL || orders == NULL)
  {
    free(areas);
    free(rows);
    free(cols);
    free((void*)orders);
    HProcFail(proc_handle, 7200);
    return;
  }
  for (i = 0; i < total; i++)
  {
    int    type = 0;
    Hcont* c = (Hcont*)HProcInObjXld(proc_handle, 1, i, &type, NULL, NULL);
    INT4_8 n;
    INT4_8 k;
    double s = 0.0;
    double sr = 0.0;
    double sc = 0.0;

    orders[i] = s_pos;
    if (c == NULL || type != XLD_CONTOUR_ID)
      continue;
    n = (INT4_8)c->num;
    if (n < 3)
      continue;
    for (k = 0; k < n; k++)
    {
      INT4_8 const j = (k + 1 == n) ? 0 : (k + 1);
      double const r0 = (double)c->row[k];
      double const c0 = (double)c->col[k];
      double const r1 = (double)c->row[j];
      double const c1 = (double)c->col[j];
      double const cross = c0 * r1 - c1 * r0;

      s += cross;
      sr += (r0 + r1) * cross;
      sc += (c0 + c1) * cross;
    }
    if (s == 0.0)
      continue;
    areas[i] = (s < 0.0) ? (-s * 0.5) : (s * 0.5);
    rows[i] = sr / (3.0 * s);
    cols[i] = sc / (3.0 * s);
    orders[i] = (s > 0.0) ? s_neg : s_pos;
  }
  HtsOutDoubles(proc_handle, 0, areas, total);
  HtsOutDoubles(proc_handle, 1, rows, total);
  HtsOutDoubles(proc_handle, 2, cols, total);
  HtsOutStrings(proc_handle, 3, orders, total);
  free(areas);
  free(rows);
  free(cols);
  free((void*)orders);
}

/* ---- smallest_rectangle1_xld(XLD : : : Row1,Column1,Row2,Column2) @1681 -- */

/* Bounding box of every control point of the input.  HalconLite implements the
   contour payload; a polygon payload is answered with the type error rather
   than a wrong box.  HDevelop uses it to decide the extent of an XLD overlay. */
void HtsOpSmallestRectangle1Xld(Hproc_handle proc_handle)
{
  Hcont*  cont;
  Hkey*   uses  = NULL;
  int32_t nuses = 0;
  int     kind  = 0;
  INT4_8  i;
  INT4_8  n;
  double  r1;
  double  c1;
  double  r2;
  double  c2;

  cont = (Hcont*)HProcInObjXld(proc_handle, 1, 0, &kind, &uses, &nuses);
  if (cont == NULL)
  {
    HProcFail(proc_handle, 0xfd3); /* object data disappeared */
    return;
  }
  if (kind != XLD_CONTOUR_ID || cont->num <= 0)
  {
    HProcFail(proc_handle, 1201);
    return;
  }
  n  = cont->num;
  r1 = cont->row[0];
  r2 = cont->row[0];
  c1 = cont->col[0];
  c2 = cont->col[0];
  for (i = 1; i < n; i++)
  {
    if (cont->row[i] < r1)
      r1 = cont->row[i];
    if (cont->row[i] > r2)
      r2 = cont->row[i];
    if (cont->col[i] < c1)
      c1 = cont->col[i];
    if (cont->col[i] > c2)
      c2 = cont->col[i];
  }
  (void)HtsOutDoubles(proc_handle, 0, &r1, 1);
  (void)HtsOutDoubles(proc_handle, 1, &c1, 1);
  (void)HtsOutDoubles(proc_handle, 2, &r2, 1);
  (void)HtsOutDoubles(proc_handle, 3, &c2, 1);
}

/* Liang-Barsky: clip the segment (r0,c0)-(r1,c1) to the axis aligned rectangle.
   Answers the parameter interval [t0,t1] of the visible part, or false. */
static bool HtsCropClip(double r0, double c0, double r1, double c1, double rmin,
                        double cmin, double rmax, double cmax, double* t0,
                        double* t1)
{
  double lo = 0.0, hi = 1.0;
  double dr = r1 - r0, dc = c1 - c0;
  double p[4], q[4];
  int    i;

  p[0] = -dr; q[0] = r0 - rmin;
  p[1] =  dr; q[1] = rmax - r0;
  p[2] = -dc; q[2] = c0 - cmin;
  p[3] =  dc; q[3] = cmax - c0;
  for (i = 0; i < 4; i++)
  {
    if (p[i] == 0.0)
    {
      if (q[i] < 0.0)
        return false;
      continue;
    }
    {
      double t = q[i] / p[i];

      if (p[i] < 0.0)
      {
        if (t > hi)
          return false;
        if (t > lo)
          lo = t;
      }
      else
      {
        if (t < lo)
          return false;
        if (t < hi)
          hi = t;
      }
    }
  }
  *t0 = lo;
  *t1 = hi;
  return lo <= hi;
}

/* Append one point to a growing contour. */
static bool HtsCropPush(double** pr, double** pc, int* num, int* cap, double r,
                        double c)
{
  if (*num == *cap)
  {
    int     ncap = (*cap == 0) ? 16 : *cap * 2;
    double* nr   = (double*)realloc(*pr, (size_t)ncap * sizeof(double));
    double* nc;

    if (nr == NULL)
      return false;
    *pr = nr;
    nc = (double*)realloc(*pc, (size_t)ncap * sizeof(double));
    if (nc == NULL)
      return false;
    *pc  = nc;
    *cap = ncap;
  }
  (*pr)[*num] = r;
  (*pc)[*num] = c;
  (*num)++;
  return true;
}

/* Emit the collected points as one XLD contour and remember its object key. */
static bool HtsCropEmit(Hproc_handle proc_handle, double* pr, double* pc,
                        int num, Hkey** keys, int* kept, int* cap)
{
  Hcont* cont;
  Hkey   key = NULL;
  int    i;

  if (num < 1)
    return true;
  cont = HtsXldNewContour((INT4_8)num);
  if (cont == NULL)
    return false;
  for (i = 0; i < num; i++)
  {
    cont->row[i] = (HSUBCOOR)pr[i];
    cont->col[i] = (HSUBCOOR)pc[i];
  }
  cont->num = (HITEMCNT)num;
  if (HtsXldStoreKey(proc_handle, cont, XLD_CONTOUR_ID, HtsXldFreeContour,
                     &key) != H_MSG_OK)
  {
    HtsXldFreeContour(proc_handle, cont);
    return false;
  }
  if (*kept == *cap)
  {
    int   ncap = (*cap == 0) ? 8 : *cap * 2;
    Hkey* nk   = (Hkey*)realloc(*keys, (size_t)ncap * sizeof(Hkey));

    if (nk == NULL)
      return false;
    *keys = nk;
    *cap  = ncap;
  }
  (*keys)[(*kept)++] = key;
  return true;
}

static bool HtsCropInsidePolygon(double const* rows, double const* cols, int n,
                                 double row, double col)
{
  bool inside = false;
  int i;
  int j;

  for (i = 0, j = n - 1; i < n; j = i++)
  {
    if ((rows[i] > row) != (rows[j] > row) &&
        col < (cols[j] - cols[i]) * (row - rows[i]) /
                  (rows[j] - rows[i]) + cols[i])
      inside = !inside;
  }
  return inside;
}

/* crop_contours_xld (opid 14)
 *
 * The IDE calls this while hit-testing a click against an XLD: it crops the
 * contour set to a small rectangle around the pointer and takes a non-empty
 * answer as a hit.  Segments that leave the rectangle are cut at the exact
 * intersection point, so one input contour can produce several output
 * contours; with CloseContours = 'true' each produced contour is closed by
 * appending its first point again. */
void HtsOpCropContoursXld(Hproc_handle proc_handle)
{
  INT4_8 comps = HProcInObjComponentCount(proc_handle, 1);
  double row1, col1, row2, col2;
  double rmin, cmin, rmax, cmax;
  char   close_s[32];
  bool   want_close;
  Hkey*  keys = NULL;
  int    kept = 0, cap = 0;
  INT4_8 k;

  row1 = HtsElemDouble(HtsInCtrl(proc_handle, 0), 0);
  col1 = HtsElemDouble(HtsInCtrl(proc_handle, 1), 0);
  row2 = HtsElemDouble(HtsInCtrl(proc_handle, 2), 0);
  col2 = HtsElemDouble(HtsInCtrl(proc_handle, 3), 0);
  {
    HProcParam* cp = HtsInCtrl(proc_handle, 4);
    char const* cs = HtsElemIsString(cp, 0) ? HtsElemString(cp, 0) : NULL;

    snprintf(close_s, sizeof close_s, "%s", cs != NULL ? cs : "");
  }
  want_close = (_stricmp(close_s, "true") == 0);
  rmin = (row1 < row2) ? row1 : row2;
  rmax = (row1 < row2) ? row2 : row1;
  cmin = (col1 < col2) ? col1 : col2;
  cmax = (col1 < col2) ? col2 : col1;

  for (k = 0; k < comps; k++)
  {
    int    type = 0;
    Hcont* src  = (Hcont*)HProcInObjXld(proc_handle, 1, k, &type, NULL, NULL);
    double *pr = NULL, *pc = NULL;
    double *sr = NULL, *sc = NULL;
    int     num = 0, ccap = 0, snum = 0;
    INT4_8  i;

    if (src == NULL || type != XLD_CONTOUR_ID)
      continue;
    /* Copy the points first: storing an output object can move the object
       database, which would leave `src` dangling while this contour is being
       cropped. */
    snum = (int)src->num;
    if (snum > 0)
    {
      sr = (double*)malloc((size_t)snum * sizeof(double));
      sc = (double*)malloc((size_t)snum * sizeof(double));
      if (sr == NULL || sc == NULL)
      {
        free(sr);
        free(sc);
        free(keys);
        HProcFail(proc_handle, 7200);
        return;
      }
      for (i = 0; i < snum; i++)
      {
        sr[i] = (double)src->row[i];
        sc[i] = (double)src->col[i];
      }
    }
    src = NULL;
    for (i = 1; i < (INT4_8)snum; i++)
    {
      double r0 = sr[i - 1], c0 = sc[i - 1];
      double r1 = sr[i], c1 = sc[i];
      double t0, t1;

      if (!HtsCropClip(r0, c0, r1, c1, rmin, cmin, rmax, cmax, &t0, &t1))
      {
        if (!HtsCropEmit(proc_handle, pr, pc, num, &keys, &kept, &cap))
          goto fail;
        num = 0;
        continue;
      }
      if (t0 > 0.0 || num == 0)
      {
        if (num > 0)
        {
          if (!HtsCropEmit(proc_handle, pr, pc, num, &keys, &kept, &cap))
            goto fail;
          num = 0;
        }
        if (!HtsCropPush(&pr, &pc, &num, &ccap, r0 + t0 * (r1 - r0),
                         c0 + t0 * (c1 - c0)))
          goto fail;
      }
      if (!HtsCropPush(&pr, &pc, &num, &ccap, r0 + t1 * (r1 - r0),
                       c0 + t1 * (c1 - c0)))
        goto fail;
      if (t1 < 1.0)
      {
        if (!HtsCropEmit(proc_handle, pr, pc, num, &keys, &kept, &cap))
          goto fail;
        num = 0;
      }
    }
    if (num > 0)
    {
      if (want_close && num > 2)
      {
        if (!HtsCropPush(&pr, &pc, &num, &ccap, pr[0], pc[0]))
          goto fail;
      }
      if (!HtsCropEmit(proc_handle, pr, pc, num, &keys, &kept, &cap))
        goto fail;
    }
    else if (want_close && kept == 0 && snum > 2 &&
             sr[0] == sr[snum - 1] && sc[0] == sc[snum - 1] &&
             HtsCropInsidePolygon(sr, sc, snum, 0.5 * (rmin + rmax),
                                  0.5 * (cmin + cmax)))
    {
      if (!HtsCropPush(&pr, &pc, &num, &ccap, rmin, cmin) ||
          !HtsCropPush(&pr, &pc, &num, &ccap, rmin, cmax) ||
          !HtsCropPush(&pr, &pc, &num, &ccap, rmax, cmax) ||
          !HtsCropPush(&pr, &pc, &num, &ccap, rmax, cmin) ||
          !HtsCropPush(&pr, &pc, &num, &ccap, rmin, cmin) ||
          !HtsCropEmit(proc_handle, pr, pc, num, &keys, &kept, &cap))
        goto fail;
    }
    free(pr);
    free(pc);
    free(sr);
    free(sc);
    continue;
  fail:
    free(pr);
    free(pc);
    free(sr);
    free(sc);
    free(keys);
    HProcFail(proc_handle, 7200);
    return;
  }
  if (HProcSetOutObjKeys(proc_handle, 1, keys, kept) != H_MSG_OK)
    HProcFail(proc_handle, 7200);
  free(keys);
}

typedef struct
{
  double x;
  double y;
} HtsRectPoint;

static int HtsRectPointCompare(void const* pa, void const* pb)
{
  HtsRectPoint const* a = (HtsRectPoint const*)pa;
  HtsRectPoint const* b = (HtsRectPoint const*)pb;

  if (a->x < b->x) return -1;
  if (a->x > b->x) return 1;
  if (a->y < b->y) return -1;
  if (a->y > b->y) return 1;
  return 0;
}

static double HtsRectCross(HtsRectPoint const* o, HtsRectPoint const* a,
                           HtsRectPoint const* b)
{
  return (a->x - o->x) * (b->y - o->y) -
         (a->y - o->y) * (b->x - o->x);
}

static int HtsRectHull(Hcont const* cont, HtsRectPoint** output)
{
  HtsRectPoint* points;
  HtsRectPoint* hull;
  INT4_8 n = (INT4_8)cont->num;
  INT4_8 i;
  int hn = 0;
  int lower;

  *output = NULL;
  if (n > 1 && cont->row[0] == cont->row[n - 1] &&
      cont->col[0] == cont->col[n - 1])
    n--;
  if (n <= 0)
    return 0;
  points = (HtsRectPoint*)malloc((size_t)n * sizeof(HtsRectPoint));
  hull = (HtsRectPoint*)malloc((size_t)(2 * n + 1) * sizeof(HtsRectPoint));
  if (points == NULL || hull == NULL)
  {
    free(points);
    free(hull);
    return 0;
  }
  for (i = 0; i < n; i++)
  {
    points[i].x = cont->col[i];
    points[i].y = cont->row[i];
  }
  qsort(points, (size_t)n, sizeof(HtsRectPoint), HtsRectPointCompare);
  for (i = 0; i < n; i++)
  {
    while (hn >= 2 && HtsRectCross(&hull[hn - 2], &hull[hn - 1],
                                   &points[i]) <= 0.0)
      hn--;
    hull[hn++] = points[i];
  }
  lower = hn + 1;
  for (i = n - 2; i >= 0; i--)
  {
    while (hn >= lower && HtsRectCross(&hull[hn - 2], &hull[hn - 1],
                                       &points[i]) <= 0.0)
      hn--;
    hull[hn++] = points[i];
  }
  if (hn > 1)
    hn--;
  for (i = 1; i < hn - i; i++)
  {
    HtsRectPoint swap = hull[i];
    hull[i] = hull[hn - i];
    hull[hn - i] = swap;
  }
  free(points);
  *output = hull;
  return hn;
}

static HtsRectPoint HtsRectProject(HtsRectPoint const* point,
                                   HtsRectPoint const* origin, double nr,
                                   double nc, double den)
{
  HtsRectPoint result;
  double t = fma(nc, point->x - origin->x,
                 nr * (point->y - origin->y)) / den;

  result.y = fma(nr, t, origin->y);
  result.x = fma(nc, t, origin->x);
  return result;
}

static int HtsRectFromContour(Hcont const* cont, double* out_row,
                              double* out_col, double* out_phi,
                              double* out_l1, double* out_l2)
{
  HtsRectPoint* hull = NULL;
  HtsRectPoint best[4];
  double best_area = -1.0;
  int hn = HtsRectHull(cont, &hull);
  int i;

  if (hn <= 0)
  {
    free(hull);
    return 0;
  }
  if (hn == 1)
  {
    *out_row = hull[0].y;
    *out_col = hull[0].x;
    *out_phi = *out_l1 = *out_l2 = 0.0;
    free(hull);
    return 1;
  }
  for (i = 0; i < hn; i++)
  {
    int j = i + 1 == hn ? 0 : i + 1;
    double dr = hull[j].y - hull[i].y;
    double dc = hull[j].x - hull[i].x;
    double nr = -dr;
    double nc = -dc;
    double den = fma(nr, nr, nc * nc);
    int a = j;
    int b = j;
    int c;
    double across = dr * hull[j].x - dc * hull[j].y;
    double bdot = dr * hull[j].y + dc * hull[j].x;
    HtsRectPoint corners[4];
    double d0r;
    double d0c;
    double d1r;
    double d1c;
    double side0;
    double side1;
    double area;
    int k;

    if (den == 0.0)
      continue;
    for (k = 1; k < hn; k++)
    {
      int q = (j + k) % hn;
      double cross = dr * hull[q].x - dc * hull[q].y;
      double dot = dr * hull[q].y + dc * hull[q].x;

      if (cross >= across)
      {
        across = cross;
        a = q;
      }
      if (dot >= bdot)
      {
        bdot = dot;
        b = q;
      }
    }
    c = a;
    bdot = -(dr * hull[c].y + dc * hull[c].x);
    for (k = 1; k < hn; k++)
    {
      int q = (a + k) % hn;
      double dot = -(dr * hull[q].y + dc * hull[q].x);

      if (dot >= bdot)
      {
        bdot = dot;
        c = q;
      }
    }
    corners[0] = HtsRectProject(&hull[b], &hull[i], nr, nc, den);
    corners[1] = HtsRectProject(&hull[c], &hull[i], nr, nc, den);
    corners[2] = HtsRectProject(&hull[c], &hull[a], nr, nc, den);
    corners[3] = HtsRectProject(&hull[b], &hull[a], nr, nc, den);
    d0r = corners[1].y - corners[0].y;
    d0c = corners[1].x - corners[0].x;
    d1r = corners[2].y - corners[1].y;
    d1c = corners[2].x - corners[1].x;
    side0 = fma(d0r, d0r, d0c * d0c);
    side1 = fma(d1r, d1r, d1c * d1c);
    area = side0 * side1;
    if (best_area < 0.0 || area <= best_area)
    {
      best_area = area;
      memcpy(best, corners, sizeof(best));
    }
  }
  free(hull);
  if (best_area < 0.0)
    return 0;
  *out_row = 0.25 * ((best[0].y + best[3].y) + best[1].y + best[2].y);
  *out_col = 0.25 * ((best[0].x + best[3].x) + best[1].x + best[2].x);
  {
    double d0r = best[1].y - best[0].y;
    double d0c = best[1].x - best[0].x;
    double d1r = best[2].y - best[1].y;
    double d1c = best[2].x - best[1].x;
    double side0 = 0.5 * sqrt(fma(d0r, d0r, d0c * d0c));
    double side1 = 0.5 * sqrt(fma(d1r, d1r, d1c * d1c));

    if (side1 > side0)
    {
      *out_phi = atan2(-d1r, d1c);
      *out_l1 = side1;
      *out_l2 = side0;
    }
    else
    {
      *out_phi = atan2(-d0r, d0c);
      *out_l1 = side0;
      *out_l2 = side1;
    }
  }
  while (*out_phi > 3.14159265358979323846 / 2.0)
    *out_phi -= 3.14159265358979323846;
  while (*out_phi <= -3.14159265358979323846 / 2.0)
    *out_phi += 3.14159265358979323846;
  if (*out_phi == 0.0)
    *out_phi = 0.0;
  return 1;
}

void HtsOpSmallestRectangle2Xld(Hproc_handle proc_handle)
{
  INT4_8 comps = HProcInObjComponentCount(proc_handle, 1);
  INT4_8 k;

  for (k = 0; k < comps; k++)
  {
    int type = 0;
    Hcont* cont = (Hcont*)HProcInObjXld(proc_handle, 1, k, &type, NULL, NULL);
    double row;
    double col;
    double phi;
    double length1;
    double length2;

    if (cont == NULL || type != XLD_CONTOUR_ID)
      continue;
    if (!HtsRectFromContour(cont, &row, &col, &phi, &length1, &length2))
    {
      HProcFail(proc_handle, 7200);
      return;
    }
    HtsOutNumbers(proc_handle, 0, &row, 1, false);
    HtsOutNumbers(proc_handle, 1, &col, 1, false);
    HtsOutNumbers(proc_handle, 2, &phi, 1, false);
    HtsOutNumbers(proc_handle, 3, &length1, 1, false);
    HtsOutNumbers(proc_handle, 4, &length2, 1, false);
  }
}

typedef struct
{
  double x;
  double y;
} HtsXldPoint;

typedef struct
{
  double area;
  double row;
  double col;
  double m11;
  double m20;
  double m02;
  double u11;
  double u20;
  double u02;
  double ia;
  double ib;
} HtsXldMoments;

static void HtsXldFinishMoments(HtsXldMoments* m)
{
  double root;

  if (m->area == 0.0)
    return;
  m->u11 = m->m11 / m->area;
  m->u20 = m->m20 / m->area;
  m->u02 = m->m02 / m->area;
  root = sqrt((m->m20 - m->m02) * (m->m20 - m->m02) +
              4.0 * m->m11 * m->m11);
  m->ia = 0.5 * (m->m20 + m->m02 + root);
  m->ib = 0.5 * (m->m20 + m->m02 - root);
}

static void HtsXldPointMomentsOf(Hcont const* cont, HtsXldMoments* m)
{
  INT4_8 n;
  INT4_8 i;

  memset(m, 0, sizeof *m);
  if (cont == NULL || cont->num == 0)
    return;
  n = (INT4_8)cont->num;
  if (n > 1 && cont->row[0] == cont->row[n - 1] &&
      cont->col[0] == cont->col[n - 1])
    n--;
  if (n == 0)
    return;
  m->area = (double)n;
  for (i = 0; i < n; i++)
  {
    m->row += cont->row[i];
    m->col += cont->col[i];
  }
  m->row /= m->area;
  m->col /= m->area;
  for (i = 0; i < n; i++)
  {
    double dr = (double)cont->row[i] - m->row;
    double dc = (double)cont->col[i] - m->col;

    m->m20 += dr * dr;
    m->m02 += dc * dc;
    m->m11 += dr * dc;
  }
  HtsXldFinishMoments(m);
}

static void HtsXldPolygonMomentsOf(Hcont const* cont, HtsXldMoments* m)
{
  double s = 0.0;
  double sr = 0.0;
  double sc = 0.0;
  INT4_8 i;

  memset(m, 0, sizeof *m);
  if (cont == NULL || cont->num < 3)
    return;
  for (i = 0; i < (INT4_8)cont->num; i++)
  {
    INT4_8 j = (i + 1 == (INT4_8)cont->num) ? 0 : i + 1;
    double r0 = cont->row[i];
    double c0 = cont->col[i];
    double r1 = cont->row[j];
    double c1 = cont->col[j];
    double cross = c0 * r1 - c1 * r0;

    s += cross;
    sr += (r0 + r1) * cross;
    sc += (c0 + c1) * cross;
  }
  if (s == 0.0)
    return;
  m->area = fabs(s) * 0.5;
  m->row = sr / (3.0 * s);
  m->col = sc / (3.0 * s);
  for (i = 0; i < (INT4_8)cont->num; i++)
  {
    INT4_8 j = (i + 1 == (INT4_8)cont->num) ? 0 : i + 1;
    double r0 = (double)cont->row[i] - m->row;
    double c0 = (double)cont->col[i] - m->col;
    double r1 = (double)cont->row[j] - m->row;
    double c1 = (double)cont->col[j] - m->col;
    double cross = c0 * r1 - c1 * r0;

    m->m20 += cross * (r0 * r0 + r0 * r1 + r1 * r1) / 12.0;
    m->m02 += cross * (c0 * c0 + c0 * c1 + c1 * c1) / 12.0;
    m->m11 += cross * (2.0 * r0 * c0 + r0 * c1 + r1 * c0 +
                       2.0 * r1 * c1) / 24.0;
  }
  if (s < 0.0)
  {
    m->m20 = -m->m20;
    m->m02 = -m->m02;
    m->m11 = -m->m11;
  }
  HtsXldFinishMoments(m);
}

static void HtsXldEllipse(HtsXldMoments const* m, double* ra, double* rb,
                          double* phi)
{
  if (m->area == 0.0)
  {
    *ra = *rb = *phi = 0.0;
    return;
  }
  *ra = 2.0 * sqrt(m->ia / m->area);
  *rb = 2.0 * sqrt(m->ib / m->area);
  *phi = -0.5 * atan2(2.0 * m->u11, m->u02 - m->u20);
  if (*phi >= 1.5707963267948966)
    *phi -= 3.141592653589793;
  else if (*phi < -1.5707963267948966)
    *phi += 3.141592653589793;
  if (*phi == 0.0)
    *phi = 0.0;
}

typedef void (*HtsXldRealFeature)(Hcont const* cont, double* out);

static void HtsXldOutReal(Hproc_handle proc_handle, int nout,
                          HtsXldRealFeature feature)
{
  INT4_8 n = HProcInObjComponentCount(proc_handle, 1);
  double* values;
  INT4_8 i;
  int j;

  if (n <= 0)
  {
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
  {
    int type = 0;
    Hcont* cont = (Hcont*)HProcInObjXld(proc_handle, 1, i, &type, NULL, NULL);

    if (cont != NULL && type == XLD_CONTOUR_ID)
      feature(cont, values + (size_t)i * nout);
  }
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

static void HtsXFAreaCenterPoints(Hcont const* cont, double* out)
{
  HtsXldMoments m;

  HtsXldPointMomentsOf(cont, &m);
  out[0] = m.area;
  out[1] = m.row;
  out[2] = m.col;
}

static void HtsXFMomentsPoints(Hcont const* cont, double* out)
{
  HtsXldMoments m;

  HtsXldPointMomentsOf(cont, &m);
  out[0] = m.m11;
  out[1] = m.m20;
  out[2] = m.m02;
}

static void HtsXFEllipsePoints(Hcont const* cont, double* out)
{
  HtsXldMoments m;

  HtsXldPointMomentsOf(cont, &m);
  if (m.area != 0.0)
    HtsXldEllipse(&m, out, out + 1, out + 2);
}

static void HtsXFOrientationPoints(Hcont const* cont, double* out)
{
  double ra;
  double rb;
  double best = -1.0;
  INT4_8 farthest = 0;
  INT4_8 i;
  HtsXldMoments m;

  if (cont->num == 2)
  {
    double dr = (double)cont->row[1] - cont->row[0];
    double dc = (double)cont->col[1] - cont->col[0];

    if (dr != 0.0 || dc != 0.0)
      out[0] = -atan2(dr, dc);
    return;
  }
  HtsXldPointMomentsOf(cont, &m);
  if (m.area == 0.0)
    return;
  HtsXldEllipse(&m, &ra, &rb, out);
  {
    INT4_8 n = (INT4_8)cont->num;

    if (n > 1 && cont->row[0] == cont->row[n - 1] &&
        cont->col[0] == cont->col[n - 1])
      n--;
    for (i = 0; i < n; i++)
    {
      double dr = (double)cont->row[i] - m.row;
      double dc = (double)cont->col[i] - m.col;
      double d2 = dr * dr + dc * dc;

      if (d2 >= best)
      {
        best = d2;
        farthest = i;
      }
    }
  }
  {
    double dr = (double)cont->row[farthest] - m.row;
    double dc = (double)cont->col[farthest] - m.col;

    if (-cos(*out) * dr + sin(*out) * dc < 0.0)
      *out -= 3.141592653589793;
  }
  if (*out < -3.141592653589793)
    *out += 2.0 * 3.141592653589793;
}

static void HtsXFEccentricityPoints(Hcont const* cont, double* out)
{
  HtsXldMoments m;

  HtsXldPointMomentsOf(cont, &m);
  if (m.ib > 0.0)
    out[0] = sqrt(m.ia / m.ib);
}

static void HtsXFMoments(Hcont const* cont, double* out)
{
  HtsXldMoments m;

  HtsXldPolygonMomentsOf(cont, &m);
  out[0] = m.m11;
  if (out[0] == 0.0)
    out[0] = -0.0;
  out[1] = m.m20;
  out[2] = m.m02;
}

static void HtsXFEllipse(Hcont const* cont, double* out)
{
  HtsXldMoments m;

  HtsXldPolygonMomentsOf(cont, &m);
  if (m.area != 0.0)
    HtsXldEllipse(&m, out, out + 1, out + 2);
}

static void HtsXFEccentricity(Hcont const* cont, double* out)
{
  HtsXldMoments m;

  HtsXldPolygonMomentsOf(cont, &m);
  if (m.area == 0.0 || m.ib <= 0.0)
    return;
  out[0] = sqrt(m.ia / m.ib);
  out[1] = 4.0 * 3.141592653589793 * sqrt(m.ia * m.ib) /
           (m.area * m.area);
  out[2] = out[0] * out[1] - 1.0;
}

static void HtsXFHeightWidthRatio(Hcont const* cont, double* out)
{
  double r1;
  double r2;
  double c1;
  double c2;
  INT4_8 i;

  if (cont->num == 0)
    return;
  r1 = r2 = cont->row[0];
  c1 = c2 = cont->col[0];
  for (i = 1; i < (INT4_8)cont->num; i++)
  {
    if (cont->row[i] < r1) r1 = cont->row[i];
    if (cont->row[i] > r2) r2 = cont->row[i];
    if (cont->col[i] < c1) c1 = cont->col[i];
    if (cont->col[i] > c2) c2 = cont->col[i];
  }
  out[0] = r2 - r1;
  out[1] = c2 - c1;
  if (out[1] != 0.0)
    out[2] = out[0] / out[1];
}

static double HtsXldLength(Hcont const* cont)
{
  double length = 0.0;
  INT4_8 i;

  for (i = 1; i < (INT4_8)cont->num; i++)
  {
    double dr = (double)cont->row[i] - cont->row[i - 1];
    double dc = (double)cont->col[i] - cont->col[i - 1];

    length += sqrt(dr * dr + dc * dc);
  }
  return length;
}

static void HtsXFCompactness(Hcont const* cont, double* out)
{
  HtsXldMoments m;
  double length = HtsXldLength(cont);

  HtsXldPolygonMomentsOf(cont, &m);
  if (m.area > 0.0)
  {
    out[0] = length * length / (4.0 * 3.141592653589793 * m.area);
    if (out[0] < 1.0)
      out[0] = 1.0;
  }
}

static void HtsXFCircularity(Hcont const* cont, double* out)
{
  HtsXldMoments m;
  double max2 = 0.0;
  INT4_8 i;

  HtsXldPolygonMomentsOf(cont, &m);
  for (i = 0; i < (INT4_8)cont->num; i++)
  {
    double dr = (double)cont->row[i] - m.row;
    double dc = (double)cont->col[i] - m.col;
    double d2 = dr * dr + dc * dc;

    if (d2 > max2)
      max2 = d2;
  }
  if (m.area > 0.0 && max2 >= 0.01)
  {
    out[0] = m.area / (3.141592653589793 * max2);
    if (out[0] > 1.0)
      out[0] = 1.0;
  }
}

static int HtsXldPointCmp(void const* pa, void const* pb)
{
  HtsXldPoint const* a = (HtsXldPoint const*)pa;
  HtsXldPoint const* b = (HtsXldPoint const*)pb;

  if (a->x < b->x) return -1;
  if (a->x > b->x) return 1;
  if (a->y < b->y) return -1;
  if (a->y > b->y) return 1;
  return 0;
}

static double HtsXldCross(HtsXldPoint const* o, HtsXldPoint const* a,
                          HtsXldPoint const* b)
{
  return (a->x - o->x) * (b->y - o->y) -
         (a->y - o->y) * (b->x - o->x);
}

static int HtsXldHull(Hcont const* cont, HtsXldPoint** out)
{
  HtsXldPoint* points;
  HtsXldPoint* hull;
  int n = (int)cont->num;
  int hn = 0;
  int i;

  *out = NULL;
  if (n <= 0)
    return 0;
  points = (HtsXldPoint*)malloc((size_t)n * sizeof(HtsXldPoint));
  hull = (HtsXldPoint*)malloc((size_t)(2 * n + 4) * sizeof(HtsXldPoint));
  if (points == NULL || hull == NULL)
  {
    free(points);
    free(hull);
    return 0;
  }
  for (i = 0; i < n; i++)
  {
    points[i].x = cont->col[i];
    points[i].y = cont->row[i];
  }
  qsort(points, (size_t)n, sizeof(HtsXldPoint), HtsXldPointCmp);
  for (i = 0; i < n; i++)
  {
    while (hn >= 2 && HtsXldCross(hull + hn - 2, hull + hn - 1, points + i) <= 0.0)
      hn--;
    hull[hn++] = points[i];
  }
  {
    int lower = hn + 1;

    for (i = n - 2; i >= 0; i--)
    {
      while (hn >= lower &&
             HtsXldCross(hull + hn - 2, hull + hn - 1, points + i) <= 0.0)
        hn--;
      hull[hn++] = points[i];
    }
  }
  if (hn > 1)
    hn--;
  free(points);
  *out = hull;
  return hn;
}

static double HtsXldHullArea(HtsXldPoint const* hull, int n)
{
  double area = 0.0;
  int i;

  for (i = 0; i < n; i++)
  {
    int j = (i + 1 == n) ? 0 : i + 1;

    area += hull[i].x * hull[j].y - hull[j].x * hull[i].y;
  }
  return fabs(area) * 0.5;
}

static double HtsXldMinRect(Hcont const* cont, double* row, double* col,
                            double* phi, double* l1, double* l2)
{
  HtsXldPoint* hull = NULL;
  int n = HtsXldHull(cont, &hull);
  double best = -1.0;
  int i;

  *row = *col = *phi = *l1 = *l2 = 0.0;
  if (n == 1)
  {
    *row = hull[0].y;
    *col = hull[0].x;
  }
  for (i = 0; i < n; i++)
  {
    int j = (i + 1 == n) ? 0 : i + 1;
    double dx = hull[j].x - hull[i].x;
    double dy = hull[j].y - hull[i].y;
    double len = sqrt(dx * dx + dy * dy);
    double ux;
    double uy;
    double umin;
    double umax;
    double vmin;
    double vmax;
    int k;

    if (len == 0.0)
      continue;
    ux = dx / len;
    uy = dy / len;
    umin = umax = hull[0].x * ux + hull[0].y * uy;
    vmin = vmax = -hull[0].x * uy + hull[0].y * ux;
    for (k = 1; k < n; k++)
    {
      double u = hull[k].x * ux + hull[k].y * uy;
      double v = -hull[k].x * uy + hull[k].y * ux;

      if (u < umin) umin = u;
      if (u > umax) umax = u;
      if (v < vmin) vmin = v;
      if (v > vmax) vmax = v;
    }
    {
      double w = umax - umin;
      double h = vmax - vmin;
      double area = w * h;

      if (best < 0.0 || area < best)
      {
        double um = 0.5 * (umin + umax);
        double vm = 0.5 * (vmin + vmax);

        best = area;
        *row = um * uy + vm * ux;
        *col = um * ux - vm * uy;
        if (w >= h)
        {
          *phi = atan2(-uy, ux);
          *l1 = 0.5 * w;
          *l2 = 0.5 * h;
        }
        else
        {
          *phi = atan2(ux, uy);
          *l1 = 0.5 * h;
          *l2 = 0.5 * w;
        }
      }
    }
  }
  free(hull);
  return best > 0.0 ? best : 0.0;
}

static void HtsXFConvexity(Hcont const* cont, double* out)
{
  HtsXldMoments m;
  HtsXldPoint* hull = NULL;
  int n;

  HtsXldPolygonMomentsOf(cont, &m);
  n = HtsXldHull(cont, &hull);
  if (m.area > 0.0 && n > 0)
  {
    double area = HtsXldHullArea(hull, n);

    if (area > 0.0)
      out[0] = m.area / area;
  }
  free(hull);
}

static INT4_8 HtsXldClipBoundary(HtsXldPoint const* input, INT4_8 count,
                                 HtsXldPoint* output, int axis, double bound,
                                 int keep_greater)
{
  INT4_8 n = 0;
  INT4_8 i;

  for (i = 0; i < count; i++)
  {
    HtsXldPoint s = input[i];
    HtsXldPoint e = input[(i + 1) % count];
    double sv = axis == 0 ? s.x : s.y;
    double ev = axis == 0 ? e.x : e.y;
    int si = keep_greater ? sv >= bound : sv <= bound;
    int ei = keep_greater ? ev >= bound : ev <= bound;

    if (si != ei)
    {
      double t = (bound - sv) / (ev - sv);
      output[n].x = s.x + t * (e.x - s.x);
      output[n].y = s.y + t * (e.y - s.y);
      n++;
    }
    if (ei)
      output[n++] = e;
  }
  return n;
}

static double HtsXldRectDifference(Hcont const* cont, HtsXldMoments const* m,
                                   double a, double b, double phi)
{
  size_t capacity = (size_t)cont->num * 2u + 16u;
  HtsXldPoint* first = (HtsXldPoint*)malloc(capacity * sizeof(HtsXldPoint));
  HtsXldPoint* second = (HtsXldPoint*)malloc(capacity * sizeof(HtsXldPoint));
  HtsXldPoint* input = first;
  HtsXldPoint* output = second;
  double sn = sin(phi);
  double cs = cos(phi);
  double intersection = 0.0;
  INT4_8 count = (INT4_8)cont->num;
  INT4_8 i;
  int side;

  if (first == NULL || second == NULL)
  {
    free(first);
    free(second);
    return 0.0;
  }
  for (i = 0; i < count; i++)
  {
    double dr = (double)cont->row[i] - m->row;
    double dc = (double)cont->col[i] - m->col;

    first[i].x = dc * cs - dr * sn;
    first[i].y = dr * cs + dc * sn;
  }
  for (side = 0; side < 4 && count > 0; side++)
  {
    int axis = side / 2;
    double bound = (axis == 0 ? a : b) + 0.5;

    if ((side & 1) == 0)
      bound = -bound;
    count = HtsXldClipBoundary(input, count, output, axis, bound,
                               (side & 1) == 0);
    {
      HtsXldPoint* swap = input;
      input = output;
      output = swap;
    }
  }
  for (i = 0; i < count; i++)
  {
    INT4_8 j = (i + 1) % count;
    intersection += input[i].x * input[j].y - input[j].x * input[i].y;
  }
  free(first);
  free(second);
  return fabs(m->area - 2.0 * fabs(intersection) * 0.5 +
              (2.0 * a + 1.0) * (2.0 * b + 1.0));
}

static void HtsXFRectangularity(Hcont const* cont, double* out)
{
  HtsXldMoments m;
  double ra;
  double rb;
  double phi;
  double a;
  double b;
  double difference;
  double denominator;

  if (cont->num < 3)
  {
    *out = cont->num == 0 ? 0.0 : 1.0;
    return;
  }
  HtsXldPolygonMomentsOf(cont, &m);
  if (m.area <= 0.0)
    return;
  HtsXldEllipse(&m, &ra, &rb, &phi);
  if (ra < 1.1754943508222875e-38 && rb < 1.1754943508222875e-38)
  {
    *out = 1.0;
    return;
  }
  a = ra * 0.866 - 0.5;
  b = rb * 0.866 - 0.5;
  if (a < 0.0) a = 0.0;
  if (b < 0.0) b = 0.0;
  difference = HtsXldRectDifference(cont, &m, a, b, phi);
  if (ra <= rb ? ra / rb >= 0.95 : rb / ra >= 0.95)
  {
    double center = phi + 0.392699081;
    double delta = 0.785398163;
    int iteration;

    for (iteration = 0; iteration < 3; iteration++)
    {
      double right;
      double left;

      delta *= 0.5;
      right = HtsXldRectDifference(cont, &m, a, b, center + delta);
      left = HtsXldRectDifference(cont, &m, a, b, center - delta);
      if (right < difference)
        difference = right;
      if (left < difference)
        difference = left;
      center += right <= left ? delta : -delta;
    }
  }
  denominator = (2.0 * a + 1.0) * (2.0 * b + 1.0);
  if (denominator > 0.0)
  {
    double value = 1.0 - difference / denominator;
    *out = value < 0.0 ? 0.0 : value > 1.0 ? 1.0 : value;
  }
}

static void HtsXFMinRect(Hcont const* cont, double* out)
{
  (void)HtsXldMinRect(cont, out, out + 1, out + 2, out + 3, out + 4);
}

static void HtsXFDiameter(Hcont const* cont, double* out)
{
  double best = -1.0;
  INT4_8 i;
  INT4_8 j;

  for (i = 0; i < (INT4_8)cont->num; i++)
    for (j = i + 1; j < (INT4_8)cont->num; j++)
    {
      double dr = (double)cont->row[j] - cont->row[i];
      double dc = (double)cont->col[j] - cont->col[i];
      double d2 = dr * dr + dc * dc;

      if (d2 > best)
      {
        best = d2;
        out[0] = cont->row[i];
        out[1] = cont->col[i];
        out[2] = cont->row[j];
        out[3] = cont->col[j];
        out[4] = sqrt(d2);
      }
    }
}

void HtsOpAreaCenterPointsXld(Hproc_handle proc_handle)
{
  HtsXldOutReal(proc_handle, 3, HtsXFAreaCenterPoints);
}

void HtsOpMomentsPointsXld(Hproc_handle proc_handle)
{
  HtsXldOutReal(proc_handle, 3, HtsXFMomentsPoints);
}

void HtsOpEllipticAxisPointsXld(Hproc_handle proc_handle)
{
  HtsXldOutReal(proc_handle, 3, HtsXFEllipsePoints);
}

void HtsOpOrientationPointsXld(Hproc_handle proc_handle)
{
  HtsXldOutReal(proc_handle, 1, HtsXFOrientationPoints);
}

void HtsOpEccentricityPointsXld(Hproc_handle proc_handle)
{
  HtsXldOutReal(proc_handle, 1, HtsXFEccentricityPoints);
}

void HtsOpMomentsXld(Hproc_handle proc_handle)
{
  HtsXldOutReal(proc_handle, 3, HtsXFMoments);
}

void HtsOpEllipticAxisXld(Hproc_handle proc_handle)
{
  HtsXldOutReal(proc_handle, 3, HtsXFEllipse);
}

void HtsOpEccentricityXld(Hproc_handle proc_handle)
{
  HtsXldOutReal(proc_handle, 3, HtsXFEccentricity);
}

void HtsOpHeightWidthRatioXld(Hproc_handle proc_handle)
{
  HtsXldOutReal(proc_handle, 3, HtsXFHeightWidthRatio);
}

void HtsOpCompactnessXld(Hproc_handle proc_handle)
{
  HtsXldOutReal(proc_handle, 1, HtsXFCompactness);
}

void HtsOpCircularityXld(Hproc_handle proc_handle)
{
  HtsXldOutReal(proc_handle, 1, HtsXFCircularity);
}

void HtsOpConvexityXld(Hproc_handle proc_handle)
{
  HtsXldOutReal(proc_handle, 1, HtsXFConvexity);
}

void HtsOpRectangularityXld(Hproc_handle proc_handle)
{
  HtsXldOutReal(proc_handle, 1, HtsXFRectangularity);
}

void HtsOpDiameterXld(Hproc_handle proc_handle)
{
  HtsXldOutReal(proc_handle, 5, HtsXFDiameter);
}

void HtsOpSmallestRectangle2XldTuple(Hproc_handle proc_handle)
{
  HtsXldOutReal(proc_handle, 5, HtsXFMinRect);
}

static void HtsXFOrientation(Hcont const* cont, double* out)
{
  HtsXldMoments m;
  double ra;
  double rb;
  double best = -1.0;
  double r1;
  double r2;
  double c1;
  double c2;
  double crow;
  double ccol;
  INT4_8 farthest = 0;
  INT4_8 n;
  INT4_8 i;

  HtsXldPolygonMomentsOf(cont, &m);
  if (m.area == 0.0)
    return;
  HtsXldEllipse(&m, &ra, &rb, out);
  n = (INT4_8)cont->num;
  r1 = r2 = cont->row[0];
  c1 = c2 = cont->col[0];
  for (i = 1; i < n; i++)
  {
    if (cont->row[i] < r1) r1 = cont->row[i];
    if (cont->row[i] > r2) r2 = cont->row[i];
    if (cont->col[i] < c1) c1 = cont->col[i];
    if (cont->col[i] > c2) c2 = cont->col[i];
  }
  crow = 0.5 * (r1 + r2);
  ccol = 0.5 * (c1 + c2);
  if (n > 1 && cont->row[0] == cont->row[n - 1] &&
      cont->col[0] == cont->col[n - 1])
    n--;
  for (i = 0; i < n; i++)
  {
    double dr = (double)cont->row[i] - crow;
    double dc = (double)cont->col[i] - ccol;
    double d2 = dr * dr + dc * dc;

    if (d2 >= best)
    {
      best = d2;
      farthest = i;
    }
  }
  {
    double dr = (double)cont->row[farthest] - crow;
    double dc = (double)cont->col[farthest] - ccol;

    if (-cos(*out) * dr + sin(*out) * dc < 0.0)
      *out -= 3.141592653589793;
  }
  if (*out < -3.141592653589793)
    *out += 2.0 * 3.141592653589793;
}

void HtsOpOrientationXld(Hproc_handle proc_handle)
{
  HtsXldOutReal(proc_handle, 1, HtsXFOrientation);
}

double HtsXldRegionContourLength(Hrlregion const* region)
{
  HtsXRWalk walk;
  double length = 0.0;
  int i;
  int j;

  if (region != NULL && region->num > 0)
  {
    HIMGCOOR first_row = region->rl[0].l;
    HIMGCOOR first_cb = region->rl[0].cb;
    HIMGCOOR first_ce = region->rl[0].ce;
    bool rectangular = true;

    for (i = 0; i < (int)region->num; i++)
      if (region->rl[i].l != first_row + i || region->rl[i].cb != first_cb ||
          region->rl[i].ce != first_ce)
      {
        rectangular = false;
        break;
      }
    if (rectangular)
      return 2.0 * ((double)(region->rl[region->num - 1].l - first_row + 1) +
                    (double)(first_ce - first_cb + 1) - 2.0);
  }
  if (!HtsXRBuildMask(&walk, region))
    return 0.0;
  for (i = walk.r0; i <= walk.r0 + walk.h; i++)
    for (j = walk.c0; j <= walk.c0 + walk.w; j++)
    {
      static int const dirs[4][2] = {{0, 1}, {1, 0}, {0, -1}, {-1, 0}};
      int d;

      for (d = 0; d < 4; d++)
      {
        int dr = dirs[d][0];
        int dc = dirs[d][1];
        int* vr = NULL;
        int* vc = NULL;
        int* pr = NULL;
        int* pc = NULL;
        int num = 0;
        int cap = 0;
        int cnt = 0;
        int k;

        if (!HtsXREdge(&walk, i, j, dr, dc) ||
            HtsXREdgeUsed(&walk, i, j, dr, dc))
          continue;
        if (!HtsXRWalkRing(&walk, i, j, dr, dc, &vr, &vc, &num, &cap))
        {
          free(vr);
          free(vc);
          continue;
        }
        if (num >= 2)
        {
          pr = (int*)malloc((size_t)num * sizeof(int));
          pc = (int*)malloc((size_t)num * sizeof(int));
        }
        if (pr != NULL && pc != NULL)
        {
          for (k = 0; k < num; k++)
          {
            int ndr = vr[(k + 1) % num] - vr[k];
            int ndc = vc[(k + 1) % num] - vc[k];
            int r;
            int c;
            int dir;

            HtsXREdgeOwner(&walk, vr[k], vc[k], ndr, ndc, &r, &c, &dir);
            if (cnt > 0 && pr[cnt - 1] == r && pc[cnt - 1] == c)
              continue;
            pr[cnt] = r;
            pc[cnt] = c;
            cnt++;
          }
          if (cnt > 1 && pr[0] == pr[cnt - 1] && pc[0] == pc[cnt - 1])
            cnt--;
          for (k = 0; k < cnt; k++)
          {
            int next = (k + 1 == cnt) ? 0 : k + 1;
            double rr = (double)pr[next] - pr[k];
            double cc = (double)pc[next] - pc[k];

            length += sqrt(rr * rr + cc * cc);
          }
        }
        free(pr);
        free(pc);
        free(vr);
        free(vc);
      }
    }
  HtsXRFreeMask(&walk);
  return length;
}

static double HtsXldPointDistance(HtsXldPoint const* a, HtsXldPoint const* b)
{
  double dx = a->x - b->x;
  double dy = a->y - b->y;

  return sqrt(dx * dx + dy * dy);
}

static void HtsXldCircle3(HtsXldPoint const* a, HtsXldPoint const* b,
                          HtsXldPoint const* c, HtsXldPoint* center,
                          double* radius)
{
  double d = 2.0 * (a->x * (b->y - c->y) + b->x * (c->y - a->y) +
                    c->x * (a->y - b->y));
  double aa = a->x * a->x + a->y * a->y;
  double bb = b->x * b->x + b->y * b->y;
  double cc = c->x * c->x + c->y * c->y;

  if (fabs(d) < 1e-14)
  {
    *radius = 0.0;
    return;
  }
  center->x = (aa * (b->y - c->y) + bb * (c->y - a->y) +
               cc * (a->y - b->y)) / d;
  center->y = (aa * (c->x - b->x) + bb * (a->x - c->x) +
               cc * (b->x - a->x)) / d;
  *radius = HtsXldPointDistance(center, a);
}

static void HtsXFSmallestCircle(Hcont const* cont, double* out)
{
  HtsXldPoint* points;
  HtsXldPoint center;
  double radius = 0.0;
  INT4_8 n = (INT4_8)cont->num;
  INT4_8 i;
  INT4_8 j;
  INT4_8 k;

  if (n == 0)
    return;
  points = (HtsXldPoint*)malloc((size_t)n * sizeof(HtsXldPoint));
  if (points == NULL)
    return;
  for (i = 0; i < n; i++)
  {
    points[i].x = cont->col[i];
    points[i].y = cont->row[i];
  }
  center = points[0];
  for (i = 1; i < n; i++)
  {
    if (HtsXldPointDistance(&center, points + i) <= radius + 1e-12)
      continue;
    center = points[i];
    radius = 0.0;
    for (j = 0; j < i; j++)
    {
      if (HtsXldPointDistance(&center, points + j) <= radius + 1e-12)
        continue;
      center.x = 0.5 * (points[i].x + points[j].x);
      center.y = 0.5 * (points[i].y + points[j].y);
      radius = 0.5 * HtsXldPointDistance(points + i, points + j);
      for (k = 0; k < j; k++)
      {
        HtsXldPoint c;
        double r;

        if (HtsXldPointDistance(&center, points + k) <= radius + 1e-12)
          continue;
        HtsXldCircle3(points + i, points + j, points + k, &c, &r);
        if (r > 0.0)
        {
          center = c;
          radius = r;
        }
      }
    }
  }
  out[0] = center.y;
  out[1] = center.x;
  out[2] = radius;
  free(points);
}

void HtsOpSmallestCircleXld(Hproc_handle proc_handle)
{
  HtsXldOutReal(proc_handle, 3, HtsXFSmallestCircle);
}
