#include <limits.h>
#include <emmintrin.h>
#include <intrin.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ecc200.h"
#include "imgbase.h"

typedef struct
{
  int row;
  int cb;
  int ce;
  int parent;
  int root;
} HtsEccRun;

typedef struct
{
  int area;
  int r0;
  int r1;
  int c0;
  int c1;
  int runs;
} HtsEccComponent;

typedef struct
{
  double x;
  double y;
} HtsEccPoint;

typedef struct
{
  uint64_t* sum;
  uint64_t* squares;
  uint8_t* foreground;
  int left;
  int top;
  int right;
  int bottom;
  int stride;
} HtsEccLocal;

static int HtsEccRoot(HtsEccRun* runs, int index)
{
  int root = index;

  while (runs[root].parent != root)
    root = runs[root].parent;
  while (runs[index].parent != root)
  {
    int next = runs[index].parent;
    runs[index].parent = root;
    index = next;
  }
  return root;
}

static void HtsEccUnion(HtsEccRun* runs, int a, int b)
{
  a = HtsEccRoot(runs, a);
  b = HtsEccRoot(runs, b);
  if (a != b)
    runs[b].parent = a;
}

static int HtsEccPointCompare(void const* a, void const* b)
{
  HtsEccPoint const* p = (HtsEccPoint const*)a;
  HtsEccPoint const* q = (HtsEccPoint const*)b;

  if (p->x < q->x) return -1;
  if (p->x > q->x) return 1;
  if (p->y < q->y) return -1;
  if (p->y > q->y) return 1;
  return 0;
}

static int HtsEccHull(Hrlregion const* region, HtsEccPoint** output)
{
  size_t count = (size_t)region->num * 4;
  HtsEccPoint* points = (HtsEccPoint*)malloc(count * sizeof(HtsEccPoint));
  HtsEccPoint* hull;
  size_t i;
  size_t n = 0;
  size_t k = 0;
  size_t t;
  INT4_8 r;

  if (points == NULL)
    return 0;
  for (r = 0; r < region->num; r++)
  {
    double left = region->rl[r].cb;
    double right = region->rl[r].ce + 1.0;
    double top = region->rl[r].l;
    double bottom = top + 1.0;

    points[n++] = (HtsEccPoint){ left, top };
    points[n++] = (HtsEccPoint){ right, top };
    points[n++] = (HtsEccPoint){ left, bottom };
    points[n++] = (HtsEccPoint){ right, bottom };
  }
  qsort(points, n, sizeof(HtsEccPoint), HtsEccPointCompare);
  hull = (HtsEccPoint*)malloc((2 * n + 1) * sizeof(HtsEccPoint));
  if (hull == NULL)
  {
    free(points);
    return 0;
  }
  for (i = 0; i < n; i++)
  {
    while (k >= 2)
    {
      double cross = (hull[k - 1].x - hull[k - 2].x) * (points[i].y - hull[k - 2].y) -
                     (hull[k - 1].y - hull[k - 2].y) * (points[i].x - hull[k - 2].x);
      if (cross > 0.0)
        break;
      k--;
    }
    hull[k++] = points[i];
  }
  t = k + 1;
  for (i = n; i-- > 0;)
  {
    while (k >= t)
    {
      double cross = (hull[k - 1].x - hull[k - 2].x) * (points[i].y - hull[k - 2].y) -
                     (hull[k - 1].y - hull[k - 2].y) * (points[i].x - hull[k - 2].x);
      if (cross > 0.0)
        break;
      k--;
    }
    hull[k++] = points[i];
  }
  free(points);
  if (k > 1)
    k--;
  if (k > 1 && hull[0].x == hull[k - 1].x && hull[0].y == hull[k - 1].y)
    k--;
  *output = hull;
  return (int)k;
}

static double HtsEccMinRect(Hrlregion const* region, double* center_row,
                            double* center_col, double* phi, double* length1,
                            double* length2)
{
  HtsEccPoint* hull = NULL;
  int count = HtsEccHull(region, &hull);
  double best = -1.0;
  int i;

  *center_row = *center_col = *phi = *length1 = *length2 = 0.0;
  if (count < 1)
  {
    free(hull);
    return 0.0;
  }
  for (i = 0; i < count; i++)
  {
    int j = i + 1 == count ? 0 : i + 1;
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

    if (len <= 0.0)
      continue;
    ux = dx / len;
    uy = dy / len;
    umin = umax = hull[0].x * ux + hull[0].y * uy;
    vmin = vmax = -hull[0].x * uy + hull[0].y * ux;
    for (k = 1; k < count; k++)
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
        double um = (umin + umax) * 0.5;
        double vm = (vmin + vmax) * 0.5;

        best = area;
        *center_row = um * uy + vm * ux;
        *center_col = um * ux - vm * uy;
        if (w >= h)
        {
          *phi = atan2(-uy, ux);
          *length1 = w * 0.5;
          *length2 = h * 0.5;
        }
        else
        {
          *phi = atan2(-ux, -uy);
          *length1 = h * 0.5;
          *length2 = w * 0.5;
        }
      }
    }
  }
  free(hull);
  if (best < 0.0)
    return 0.0;
  while (*phi > 3.14159265358979323846 / 2.0)
    *phi -= 3.14159265358979323846;
  while (*phi < -3.14159265358979323846 / 2.0)
    *phi += 3.14159265358979323846;
  return best;
}

static uint64_t HtsEccArea(uint64_t const* integral, int stride, int r0,
                           int c0, int r1, int c1)
{
  return integral[(r1 + 1) * stride + c1 + 1] - integral[r0 * stride + c1 + 1] -
         integral[(r1 + 1) * stride + c0] + integral[r0 * stride + c0];
}

static int HtsEccComputeForeground(HtsEccLocal const* local, uint8_t const* pixels,
                                   int width, int x, int y)
{
  int r = y - local->top;
  int c = x - local->left;
  int r0 = r > 5 ? r - 5 : 0;
  int c0 = c > 5 ? c - 5 : 0;
  int r1 = r + 5 < local->bottom - local->top ? r + 5 : local->bottom - local->top;
  int c1 = c + 5 < local->right - local->left ? c + 5 : local->right - local->left;
  uint64_t sum = HtsEccArea(local->sum, local->stride, r0, c0, r1, c1);
  uint64_t squares = HtsEccArea(local->squares, local->stride, r0, c0, r1, c1);
  uint64_t count = (uint64_t)(r1 - r0 + 1) * (uint64_t)(c1 - c0 + 1);
  double mean = (double)sum / (double)count;
  double variance = (double)squares / (double)count - mean * mean;
  double threshold;

  if (variance < 0.0)
    variance = 0.0;
  threshold = mean * (1.0 + 0.2 * (sqrt(variance) / 128.0 - 1.0));
  return pixels[(size_t)y * (size_t)width + x] > threshold;
}

static int HtsEccLocalInit(HtsEccLocal* local, uint8_t const* pixels,
                           int width, int height, int r0, int c0, int r1, int c1)
{
  int w;
  int h;

  local->left = c0 - 12;
  local->top = r0 - 12;
  local->right = c1 + 12;
  local->bottom = r1 + 12;
  if (local->left < 0) local->left = 0;
  if (local->top < 0) local->top = 0;
  if (local->right >= width) local->right = width - 1;
  if (local->bottom >= height) local->bottom = height - 1;
  w = local->right - local->left + 1;
  h = local->bottom - local->top + 1;
  local->stride = w + 1;
  local->sum = (uint64_t*)calloc((size_t)local->stride * (size_t)(h + 1), sizeof(uint64_t));
  local->squares = (uint64_t*)calloc((size_t)local->stride * (size_t)(h + 1), sizeof(uint64_t));
  local->foreground = (uint8_t*)malloc((size_t)w * (size_t)h);
  if (local->sum == NULL || local->squares == NULL || local->foreground == NULL)
    return 0;
  {
    int r;
    int c;

    for (r = 0; r < h; r++)
    {
      uint64_t row_sum = 0;
      uint64_t row_squares = 0;

      for (c = 0; c < w; c++)
      {
        uint64_t value = pixels[(size_t)(local->top + r) * (size_t)width + local->left + c];
        size_t pos = (size_t)(r + 1) * (size_t)local->stride + c + 1;

        row_sum += value;
        row_squares += value * value;
        local->sum[pos] = local->sum[pos - local->stride] + row_sum;
        local->squares[pos] = local->squares[pos - local->stride] + row_squares;
      }
    }
    for (r = 0; r < h; r++)
      for (c = 0; c < w; c++)
        local->foreground[r * w + c] = (uint8_t)HtsEccComputeForeground(
            local, pixels, width, local->left + c, local->top + r);
  }
  return 1;
}

static int HtsEccForeground(HtsEccLocal const* local, uint8_t const* pixels,
                            int width, int x, int y)
{
  (void)pixels;
  (void)width;
  if (x < local->left || x > local->right || y < local->top || y > local->bottom)
    return 0;
  return local->foreground[(y - local->top) * (local->right - local->left + 1) +
                           x - local->left] != 0;
}

static void HtsEccSample(HtsEccLocal const* local, uint8_t const* pixels,
                         int width, double const rows[4], double const cols[4],
                         int min_votes, uint8_t modules[16 * 16])
{
  double u[2] = { cols[1] - cols[0], rows[1] - rows[0] };
  double v[2] = { cols[3] - cols[0], rows[3] - rows[0] };
  double w[2] = { cols[2] + cols[0] - cols[1] - cols[3],
                  rows[2] + rows[0] - rows[1] - rows[3] };
  int r;
  int c;

  for (r = 0; r < 16; r++)
    for (c = 0; c < 16; c++)
    {
      double y = rows[0] + u[1] * (c + 0.5) / 16.0 + v[1] * (r + 0.5) / 16.0 +
                 w[1] * (r + 0.5) * (c + 0.5) / 256.0;
      double x = cols[0] + u[0] * (c + 0.5) / 16.0 + v[0] * (r + 0.5) / 16.0 +
                 w[0] * (r + 0.5) * (c + 0.5) / 256.0;
      int row = (int)(y + 0.5);
      int col = (int)(x + 0.5);
      int votes = 0;
      int dy;
      int dx;

      for (dy = -1; dy <= 1; dy++)
        for (dx = -1; dx <= 1; dx++)
          votes += HtsEccForeground(local, pixels, width, col + dx, row + dy);
      modules[r * 16 + c] = (uint8_t)(votes >= min_votes);
    }
}

static int HtsEccDecode16(uint8_t const* modules, int orientation, int max_border,
                          char* text, size_t capacity, int* bit_errors,
                          int* border_errors)
{
  uint8_t rotated[16 * 16];
  uint8_t interior[14 * 14];
  uint8_t codewords[24];
  uint8_t original[24];
  int r;
  int c;
  int length;
  int bits = 0;
  int border = 0;

  for (r = 0; r < 16; r++)
    for (c = 0; c < 16; c++)
    {
      int sr = r;
      int sc = c;

      switch (orientation)
      {
        case 1: sr = 15 - c; sc = r; break;
        case 2: sr = 15 - r; sc = 15 - c; break;
        case 3: sr = c; sc = 15 - r; break;
        case 4: sc = 15 - c; break;
        case 5: sr = c; sc = r; break;
        case 6: sr = 15 - r; sc = c; break;
        case 7: sr = 15 - c; sc = 15 - r; break;
        default: break;
      }
      rotated[r * 16 + c] = modules[sr * 16 + sc];
    }
  for (c = 0; c < 16; c++)
  {
    border += rotated[c] != 1 - (c & 1);
    border += rotated[15 * 16 + c] != 1;
    if (c > 0 && c < 15)
    {
      border += rotated[c * 16] != 1;
      border += rotated[c * 16 + 15] != (c & 1);
    }
  }
  if (border > max_border)
    return -1;
  for (r = 0; r < 14; r++)
    for (c = 0; c < 14; c++)
      interior[r * 14 + c] = rotated[(r + 1) * 16 + c + 1];
  r = HtsEcc200Layout(interior, 14, 14, codewords, 24);
  if (r != 24)
    return -1;
  memcpy(original, codewords, sizeof(original));
  if (!HtsEcc200Correct(codewords, 24, 12))
    return -1;
  length = HtsEcc200Decode(codewords, 12, text, capacity);
  if (length > 0)
  {
    char const* path;
    for (c = 0; c < 24; c++)
      for (r = 0; r < 8; r++)
        bits += (original[c] ^ codewords[c]) >> r & 1;
    if (bit_errors != NULL) *bit_errors = bits;
    if (border_errors != NULL) *border_errors = border;
    path = getenv("HTS_DATACODE_BORDER_LOG");
    if (path != NULL && path[0] != 0)
    {
      FILE* f = fopen(path, "a");
      if (f != NULL)
      {
        fprintf(f, "orientation=%d bits=%d border=%d\n", orientation, bits, border);
        for (r = 0; r < 16; r++)
        {
          for (c = 0; c < 16; c++)
            fputc(rotated[r * 16 + c] ? '1' : '0', f);
          fputc('\n', f);
        }
        fclose(f);
      }
    }
  }
  return length > 0 ? length : -1;
}

int HtsEcc200Polygon(float const* rows, float const* cols, int count,
                     double alpha, int** indices)
{
  int* left = NULL;
  int* right = NULL;
  int nleft = 1;
  int nright = 1;
  double threshold = alpha * alpha;
  int result = 0;

  if (rows == NULL || cols == NULL || indices == NULL || count < 1)
    return 0;
  *indices = NULL;
  left = (int*)malloc((size_t)count * sizeof(int));
  right = (int*)malloc((size_t)count * sizeof(int));
  if (left == NULL || right == NULL)
    goto cleanup;
  left[0] = 0;
  right[0] = count - 1;
  if (count == 1)
    nright = 0;
  if (count > 1 && rows[0] == rows[count - 1] && cols[0] == cols[count - 1])
  {
    int middle = (count - 1) >> 1;
    int selected = middle;
    float mrf = rows[middle] - rows[0];
    float mcf = cols[middle] - cols[0];
    double best = (double)mrf * (double)mrf + (double)mcf * (double)mcf;
    int i;

    for (i = middle + 1; i < count - 1; i++)
    {
      float drf = rows[i] - rows[0];
      float dcf = cols[i] - cols[0];
      double distance = (double)drf * (double)drf + (double)dcf * (double)dcf;

      if (best > distance)
        break;
      if (distance > best)
      {
        selected = i;
        best = distance;
      }
    }
    if (selected == middle)
      for (i = middle - 1; i > 0; i--)
      {
        float drf = rows[i] - rows[0];
        float dcf = cols[i] - cols[0];
        double distance = (double)drf * (double)drf + (double)dcf * (double)dcf;

        if (best > distance)
          break;
        if (distance > best)
        {
          selected = i;
          best = distance;
        }
      }
    right[nright++] = selected;
  }
  while (nright > 0)
  {
    int first = left[nleft - 1];
    int last = right[nright - 1];
    double dr = (double)rows[last] - (double)rows[first];
    double dc = (double)cols[last] - (double)cols[first];
    double length2 = dr * dr + dc * dc;
    double best = -1.0;
    int split = -1;
    int i;

    for (i = first + 1; i < last; i++)
    {
      double row = (double)rows[i] - (double)rows[first];
      double col = (double)cols[i] - (double)cols[first];
      double projection = dr * row + dc * col;
      double cross = dr * col - dc * row;
      double distance = cross * cross;

      if (projection < 0.0)
        distance += projection * projection;
      else if (projection > length2)
      {
        double excess = projection - length2;
        distance += excess * excess;
      }
      if (distance > best)
      {
        best = distance;
        split = i;
      }
    }
    if (best > length2 * threshold)
      right[nright++] = split;
    else
      left[nleft++] = right[--nright];
  }
  *indices = left;
  left = NULL;
  result = nleft;

cleanup:
  free(left);
  free(right);
  return result;
}

int HtsEcc200FitLine(float const* rows, float const* cols, int count,
                     double max_distance_abs, double max_distance_rel,
                     double max_regression_error, double link_weight,
                     HtsEcc200Line* line)
{
  double mean_row = 0.0;
  double mean_col = 0.0;
  double xx = 0.0;
  double xy = 0.0;
  double yy = 0.0;
  double a;
  double b;
  double d0;
  double d1;
  double norm;
  double cross_first;
  double cross_last;
  int i;

  if (rows == NULL || cols == NULL || line == NULL || count < 1)
    return 0;
  memset(line, 0, sizeof(*line));
  for (i = 0; i < count; i++)
  {
    mean_row += rows[i];
    mean_col += cols[i];
  }
  mean_row /= count;
  mean_col /= count;
  for (i = 0; i < count; i++)
  {
    double dx = (double)cols[i] - mean_col;
    double dy = (double)rows[i] - mean_row;
    xx += dx * dx;
    xy += dy * dx;
    yy += dy * dy;
  }
  a = 0.5 * (xx - yy);
  b = hypot(a, xy);
  if (a >= 0.0)
  {
    d0 = -xy;
    d1 = a + b;
  }
  else
  {
    d0 = b - a;
    d1 = -xy;
  }
  norm = hypot(d0, d1);
  if (norm > 0.0)
  {
    d0 /= norm;
    d1 /= norm;
  }
  else
  {
    d0 = 0.0;
    d1 = 1.0;
  }
  line->raw[0] = cols[0];
  line->raw[1] = rows[0];
  line->raw[2] = cols[count - 1];
  line->raw[3] = rows[count - 1];
  cross_first = ((double)line->raw[1] - mean_row) * d0 -
                ((double)line->raw[0] - mean_col) * d1;
  cross_last = ((double)line->raw[3] - mean_row) * d0 -
               ((double)line->raw[2] - mean_col) * d1;
  line->projected[0] = mean_col - d1 * cross_first;
  line->projected[1] = mean_row + d0 * cross_first;
  line->projected[2] = mean_col - d1 * cross_last;
  line->projected[3] = mean_row + d0 * cross_last;
  line->length = cross_last - cross_first;
  if (line->length < 0.0)
  {
    line->length = -line->length;
    d0 = -d0;
    d1 = -d1;
  }
  line->direction[0] = d0;
  line->direction[1] = d1;
  line->max_distance = max_distance_rel * line->length;
  if (max_distance_abs < line->max_distance)
    line->max_distance = max_distance_abs;
  line->error = line->length * link_weight;
  if (line->error > max_regression_error)
    line->error = max_regression_error != 0.0 ? max_regression_error : 0.00001;
  return 1;
}

int HtsEcc200CollinearRelation(HtsEcc200Line const* a, HtsEcc200Line const* b,
                               float max_shift, float* distance, float* shift,
                               float* endpoint_distance)
{
  float first;
  float last;
  float shift_first;
  float shift_last;
  double value;
  int relation;

  if (b->length > 2.0 * a->length)
    return 0;
  first = (float)(((double)b->raw[1] - a->projected[1]) * a->direction[0] -
                  ((double)b->raw[0] - a->projected[0]) * a->direction[1]);
  last = (float)(((double)b->raw[3] - a->projected[1]) * a->direction[0] -
                 ((double)b->raw[2] - a->projected[0]) * a->direction[1]);
  if (first > last)
  {
    if (a->error >= (double)first)
    {
      if (-a->max_distance > (double)first)
        return 0;
      if (1.5f > first)
      {
        *distance = -first;
        *endpoint_distance = 0.0f;
      }
      else
      {
        if ((double)first > b->error)
          return 0;
        *distance = first;
        *endpoint_distance = first;
      }
      relation = 1;
    }
    else
    {
      value = (double)(float)((double)last - a->length);
      if (-a->error > value || value > a->max_distance)
        return 0;
      if (value > 0.5)
      {
        *distance = (float)value;
        *endpoint_distance = 0.0f;
      }
      else
      {
        value = -value;
        if (value > b->error)
          return 0;
        *distance = (float)value;
        *endpoint_distance = (float)value;
      }
      relation = 4;
    }
  }
  else
  {
    if (a->error >= (double)last)
    {
      if (-a->max_distance > (double)last)
        return 0;
      if (1.5f > last)
      {
        *distance = -last;
        *endpoint_distance = 0.0f;
      }
      else
      {
        if ((double)last > b->error)
          return 0;
        *distance = last;
        *endpoint_distance = last;
      }
      relation = 2;
    }
    else
    {
      value = (double)(float)((double)first - a->length);
      if (-a->error > value || value > a->max_distance)
        return 0;
      if (value > 0.5)
      {
        *distance = (float)value;
        *endpoint_distance = 0.0f;
      }
      else
      {
        value = -value;
        if (value > b->error)
          return 0;
        *distance = (float)value;
        *endpoint_distance = (float)value;
      }
      relation = 3;
    }
  }
  shift_first = (float)fabs((a->projected[0] - b->projected[0]) * a->direction[0] +
                            (a->projected[1] - b->projected[1]) * a->direction[1]);
  if (shift_first > max_shift)
    return 0;
  shift_last = (float)fabs((a->projected[0] - b->projected[2]) * a->direction[0] +
                           (a->projected[1] - b->projected[3]) * a->direction[1]);
  if (shift_last > max_shift)
    return 0;
  *shift = shift_first > shift_last ? shift_first : shift_last;
  return relation;
}

int HtsEcc200CollinearCost(HtsEcc200Line const* a, HtsEcc200Line const* b,
                           float max_shift, float min_cos, double max_costs,
                           double const weights[5], HtsEcc200Candidate* candidate)
{
  float dab = 0.0f;
  float sab = 0.0f;
  float eab = 0.0f;
  float dba = 0.0f;
  float sba = 0.0f;
  float eba = 0.0f;
  float cosine;
  float base_ab;
  float base_ba = 0.0f;
  float cost;
  float dr;
  float dc;
  float gap;
  int rab;
  int rba;
  HtsEcc200Line const* first;
  HtsEcc200Line const* second;

  if (a == NULL || b == NULL || weights == NULL || candidate == NULL)
    return 0;
  memset(candidate, 0, sizeof(*candidate));
  cosine = (float)fabs(a->direction[0] * b->direction[0] +
                       a->direction[1] * b->direction[1]);
  if (min_cos > cosine)
    return 0;
  rab = HtsEcc200CollinearRelation(a, b, max_shift, &dab, &sab, &eab);
  rba = HtsEcc200CollinearRelation(b, a, max_shift, &dba, &sba, &eba);
  if (rab == 0 && rba == 0)
    return 0;
  base_ab = (float)((a->max_distance > 0.0 ?
                     (double)dab * weights[0] / a->max_distance : 0.0) +
                    (double)sab * weights[1]);
  if (rba != 0)
    base_ba = (float)((b->max_distance > 0.0 ?
                       (double)dba * weights[0] / b->max_distance : 0.0) +
                      (double)sba * weights[1]);
  candidate->swap = rab == 0 || (rba != 0 && base_ab > base_ba);
  candidate->relation = candidate->swap ? rba : rab;
  candidate->distance = candidate->swap ? dba : dab;
  candidate->shift = candidate->swap ? sba : sab;
  candidate->endpoint = candidate->swap ? eba : eab;
  cost = (float)((double)(candidate->swap ? base_ba : base_ab) +
                 (1.0 - (double)cosine) * weights[2]);
  if ((double)cost > max_costs)
    return 0;
  first = candidate->swap ? b : a;
  second = candidate->swap ? a : b;
  if (candidate->relation == 1 || candidate->relation == 2)
  {
    int bi = candidate->relation == 1 ? 0 : 2;
    dr = first->raw[0] - second->raw[bi];
    dc = first->raw[1] - second->raw[bi + 1];
  }
  else
  {
    int bi = candidate->relation == 3 ? 0 : 2;
    dr = first->raw[2] - second->raw[bi];
    dc = first->raw[3] - second->raw[bi + 1];
  }
  gap = (float)fabs((float)((double)dc * first->direction[1] +
                            (double)dr * first->direction[0]));
  candidate->gap = gap;
  if (gap > 0.0f)
    cost = (float)((double)cost + weights[3] * (double)gap * (double)gap /
                   (double)(float)(gap + candidate->distance));
  cost = (float)((double)candidate->endpoint * weights[4] + (double)cost);
  if ((double)cost > max_costs)
    return 0;
  candidate->cost = cost;
  return 1;
}

int HtsEcc200ConcatPoints(float const* arows, float const* acols, int an,
                          float const* brows, float const* bcols, int bn,
                          int relation, float** rows, float** cols)
{
  size_t count;
  float* out_rows;
  float* out_cols;
  int duplicate = 0;
  int i;

  if (rows == NULL || cols == NULL)
    return -1;
  *rows = NULL;
  *cols = NULL;
  if (an < 0 || bn < 0 || relation < 1 || relation > 4 ||
      (an > 0 && (arows == NULL || acols == NULL)) ||
      (bn > 0 && (brows == NULL || bcols == NULL)))
    return -1;
  if (an > 0 && bn > 0)
  {
    if (relation == 1)
      duplicate = arows[0] == brows[0] && acols[0] == bcols[0];
    else if (relation == 2)
      duplicate = brows[bn - 1] == arows[0] && bcols[bn - 1] == acols[0];
    else if (relation == 3)
      duplicate = arows[an - 1] == brows[0] && acols[an - 1] == bcols[0];
    else
      duplicate = arows[an - 1] == brows[bn - 1] &&
                  acols[an - 1] == bcols[bn - 1];
  }
  count = (size_t)an + (size_t)bn - (size_t)duplicate;
  if (count > INT_MAX)
    return -1;
  if (count == 0)
    return 0;
  out_rows = (float*)malloc(count * sizeof(float));
  out_cols = (float*)malloc(count * sizeof(float));
  if (out_rows == NULL || out_cols == NULL)
  {
    free(out_rows);
    free(out_cols);
    return -1;
  }
  for (i = 0; i < (int)count; i++)
  {
    int index;
    int second;
    float const* source_rows;
    float const* source_cols;

    if (relation == 2)
    {
      second = i >= bn;
      source_rows = second ? arows : brows;
      source_cols = second ? acols : bcols;
      index = second ? i - bn + duplicate : i;
    }
    else
    {
      second = i >= an;
      source_rows = second ? brows : arows;
      source_cols = second ? bcols : acols;
      index = second ? i - an + duplicate : i;
      if (!second && relation == 1)
        index = an - 1 - index;
      else if (second && relation == 4)
        index = bn - 1 - index;
    }
    out_rows[i] = source_rows[index];
    out_cols[i] = source_cols[index];
  }
  *rows = out_rows;
  *cols = out_cols;
  return (int)count;
}

static int HtsEcc200BoxesNear(HtsEcc200Line const* a, HtsEcc200Line const* b,
                              int slack)
{
  int a0;
  int a1;
  int a2;
  int a3;
  int b0;
  int b1;
  int b2;
  int b3;

  if (a->projected[2] > a->projected[0])
  {
    a0 = (int)a->projected[0];
    a1 = (int)a->projected[2] + 1;
  }
  else
  {
    a0 = (int)a->projected[2];
    a1 = (int)a->projected[0] + 1;
  }
  if (a->projected[3] > a->projected[1])
  {
    a2 = (int)a->projected[1];
    a3 = (int)a->projected[3] + 1;
  }
  else
  {
    a2 = (int)a->projected[3];
    a3 = (int)a->projected[1] + 1;
  }
  if (b->projected[2] > b->projected[0])
  {
    b0 = (int)b->projected[0];
    b1 = (int)b->projected[2] + 1;
  }
  else
  {
    b0 = (int)b->projected[2];
    b1 = (int)b->projected[0] + 1;
  }
  if (b->projected[3] > b->projected[1])
  {
    b2 = (int)b->projected[1];
    b3 = (int)b->projected[3] + 1;
  }
  else
  {
    b2 = (int)b->projected[3];
    b3 = (int)b->projected[1] + 1;
  }
  return a0 - b1 <= slack && b0 - a1 <= slack &&
         a2 - b3 <= slack && b2 - a3 <= slack;
}

int HtsEcc200UnionCollinear(HtsEcc200Contour* contours, int count,
                            double max_distance_abs, double max_distance_rel,
                            double max_shift, double max_angle,
                            double max_regression_error)
{
  double weights[] = {0.25, 0.25, 0.25, 0.25, 0.0};
  double cosine = cos(max_angle);
  float min_cos = (float)cosine;
  int slack;
  int i;

  if (contours == NULL || count < 0 || max_distance_abs < 0.0 ||
      max_distance_rel < 0.0 || max_shift < 0.0 || max_angle < 0.0 ||
      max_angle > 3.14159265358979323846 / 4.0 || cosine <= 0.0)
    return -1;
  if (max_distance_rel > 0.0)
  {
    weights[1] /= max_distance_rel;
    weights[3] /= 2.0 * max_distance_rel;
  }
  if (cosine < 1.0)
    weights[2] /= 1.0 - cosine;
  slack = (int)(max_distance_abs / cosine + 0.5) + 1;
  for (i = 0; i < count; i++)
    if (!HtsEcc200FitLine(contours[i].rows, contours[i].cols, contours[i].count,
                          max_distance_abs, max_distance_rel,
                          max_regression_error, weights[3], &contours[i].line))
      return -1;
  for (;;)
  {
    HtsEcc200Candidate best;
    double best_cost = HUGE_VAL;
    int best_i = -1;
    int best_j = -1;
    int first;
    int second;
    int merged_count;
    float* merged_rows;
    float* merged_cols;
    int read;
    int write;

    for (i = 0; i < count; i++)
    {
      int j;
      if (contours[i].count == 0)
        continue;
      for (j = i + 1; j < count; j++)
      {
        HtsEcc200Candidate candidate;

        if (contours[j].count == 0)
          continue;
        if (!HtsEcc200BoxesNear(&contours[i].line, &contours[j].line, slack))
          continue;
        if (HtsEcc200CollinearCost(&contours[i].line, &contours[j].line,
                                   (float)max_shift, min_cos, 1.0,
                                   weights, &candidate) &&
            candidate.cost < best_cost)
        {
          best = candidate;
          best_cost = candidate.cost;
          best_i = i;
          best_j = j;
        }
      }
    }
    if (best_i < 0)
    {
      write = 0;
      for (read = 0; read < count; read++)
        if (contours[read].count > 0)
        {
          if (write != read)
            contours[write] = contours[read];
          write++;
        }
      return write;
    }
    first = best.swap ? best_j : best_i;
    second = best.swap ? best_i : best_j;
    merged_count = HtsEcc200ConcatPoints(
        contours[first].rows, contours[first].cols, contours[first].count,
        contours[second].rows, contours[second].cols, contours[second].count,
        best.relation, &merged_rows, &merged_cols);
    if (merged_count < 0)
      return -1;
    free(contours[first].rows);
    free(contours[first].cols);
    free(contours[second].rows);
    free(contours[second].cols);
    contours[first].rows = merged_rows;
    contours[first].cols = merged_cols;
    contours[first].count = merged_count;
    contours[second].rows = NULL;
    contours[second].cols = NULL;
    contours[second].count = 0;
    if (!HtsEcc200FitLine(merged_rows, merged_cols, merged_count,
                          max_distance_abs, max_distance_rel,
                          max_regression_error, weights[3], &contours[first].line))
      return -1;
  }
  return count;
}

int HtsEcc200UnionFirstPass(HtsEcc200Contour* contours, int count)
{
  return HtsEcc200UnionCollinear(contours, count, 15.0, 2.0, 2.0, 0.3, 0.0);
}

static Hrlregion* HtsEccDenseRegion(Hrlregion const* region)
{
  int r0;
  int c0;
  int r1;
  int c1;
  int h;
  int w;
  int* rows;
  int* cols;
  int row_max = 0;
  int col_max = 0;
  int dr0 = 0;
  int dc0 = 0;
  int dr1;
  int dc1;
  int row_threshold;
  int col_threshold;
  Hrlregion* dense = NULL;
  INT4_8 i;

  if (region->num < 1)
    return NULL;
  r0 = c0 = INT_MAX;
  r1 = c1 = INT_MIN;
  for (i = 0; i < region->num; i++)
  {
    if (region->rl[i].l < r0) r0 = region->rl[i].l;
    if (region->rl[i].l > r1) r1 = region->rl[i].l;
    if (region->rl[i].cb < c0) c0 = region->rl[i].cb;
    if (region->rl[i].ce > c1) c1 = region->rl[i].ce;
  }
  h = r1 - r0 + 1;
  w = c1 - c0 + 1;
  rows = (int*)calloc((size_t)h, sizeof(int));
  cols = (int*)calloc((size_t)w, sizeof(int));
  if (rows == NULL || cols == NULL)
    goto cleanup;
  for (i = 0; i < region->num; i++)
  {
    int c;
    int row = region->rl[i].l - r0;

    rows[row] += region->rl[i].ce - region->rl[i].cb + 1;
    if (rows[row] > row_max) row_max = rows[row];
    for (c = region->rl[i].cb; c <= region->rl[i].ce; c++)
    {
      cols[c - c0]++;
      if (cols[c - c0] > col_max) col_max = cols[c - c0];
    }
  }
  row_threshold = (row_max + 3) / 4;
  col_threshold = (col_max + 3) / 4;
  dr1 = h - 1;
  dc1 = w - 1;
  while (dr0 < h && rows[dr0] < row_threshold) dr0++;
  while (dr1 > dr0 && rows[dr1] < row_threshold) dr1--;
  while (dc0 < w && cols[dc0] < col_threshold) dc0++;
  while (dc1 > dc0 && cols[dc1] < col_threshold) dc1--;
  if (dr0 >= h || dc0 >= w)
    goto cleanup;
  dense = HtsRegionAlloc((size_t)region->num);
  if (dense == NULL)
    goto cleanup;
  for (i = 0; i < region->num; i++)
  {
    int row = region->rl[i].l;
    int cb = region->rl[i].cb;
    int ce = region->rl[i].ce;

    if (row < r0 + dr0 || row > r0 + dr1)
      continue;
    if (cb < c0 + dc0) cb = c0 + dc0;
    if (ce > c0 + dc1) ce = c0 + dc1;
    if (cb <= ce)
      HtsRegionAddRun(dense, row, cb, ce);
  }

cleanup:
  free(rows);
  free(cols);
  return dense;
}

typedef struct
{
  double rho;
  double t;
  double x;
  double y;
} HtsEccProjected;

typedef struct
{
  HtsEccPoint a;
  HtsEccPoint b;
  double angle;
  double length;
} HtsEccSegment;

typedef struct
{
  HtsEccSegment* values;
  int count;
  int capacity;
} HtsEccSegments;

typedef struct
{
  uint8_t* data;
  HtsEccPoint* points;
  int count;
  int width;
  int height;
  int left;
  int top;
} HtsEccEdges;

static int HtsEccProjectedTCompare(void const* a, void const* b)
{
  HtsEccProjected const* p = (HtsEccProjected const*)a;
  HtsEccProjected const* q = (HtsEccProjected const*)b;

  if (p->t < q->t) return -1;
  if (p->t > q->t) return 1;
  if (p->rho < q->rho) return -1;
  if (p->rho > q->rho) return 1;
  return 0;
}

static uint8_t HtsEccSobelPixel(uint8_t const* pixels, int width, int height,
                                int row, int col)
{
  if (row < 0) row = 0;
  if (row >= height) row = height - 1;
  if (col < 0) col = 0;
  if (col >= width) col = width - 1;
  return pixels[(size_t)row * (size_t)width + (size_t)col];
}

static void HtsEccCanny(uint8_t const* pixels, int width, int height,
                        Hrlregion const* region, HtsEccEdges* edges)
{
  int r0 = INT_MAX;
  int c0 = INT_MAX;
  int r1 = INT_MIN;
  int c1 = INT_MIN;
  INT4_8 i;
  int x;
  int y;
  int count;
  float* magnitude;
  uint8_t* direction;
  uint8_t* weak;
  int* queue;
  int head = 0;
  int tail = 0;
  int ok = 0;

  memset(edges, 0, sizeof(*edges));
  for (i = 0; i < region->num; i++)
  {
    if (region->rl[i].l < r0) r0 = region->rl[i].l;
    if (region->rl[i].l > r1) r1 = region->rl[i].l;
    if (region->rl[i].cb < c0) c0 = region->rl[i].cb;
    if (region->rl[i].ce > c1) c1 = region->rl[i].ce;
  }
  if (r0 < 0) r0 = 0;
  if (c0 < 0) c0 = 0;
  if (r1 >= height) r1 = height - 1;
  if (c1 >= width) c1 = width - 1;
  if (r1 < r0 || c1 < c0)
    return;
  edges->left = c0 - 1;
  edges->top = r0 - 1;
  edges->width = c1 - c0 + 3;
  edges->height = r1 - r0 + 3;
  count = edges->width * edges->height;
  edges->data = (uint8_t*)calloc((size_t)count, 1);
  magnitude = (float*)calloc((size_t)count, sizeof(float));
  direction = (uint8_t*)calloc((size_t)count, 1);
  weak = (uint8_t*)calloc((size_t)count, 1);
  queue = (int*)malloc((size_t)count * sizeof(int));
  if (edges->data == NULL || magnitude == NULL || direction == NULL ||
      weak == NULL || queue == NULL)
    goto cleanup;
  ok = 1;
  for (i = 0; i < region->num; i++)
  {
    int row = region->rl[i].l - edges->top;
    int first = region->rl[i].cb - edges->left;
    int last = region->rl[i].ce - edges->left;

    if (row < 1 || row >= edges->height - 1)
      continue;
    if (first < 1) first = 1;
    if (last >= edges->width - 1) last = edges->width - 2;
    if (last >= first)
      memset(weak + row * edges->width + first, 1, (size_t)(last - first + 1));
  }
  for (y = 0; y < edges->height; y++)
    for (x = 0; x < edges->width; x++)
    {
      int a00 = HtsEccSobelPixel(pixels, width, height, edges->top + y - 1, edges->left + x - 1);
      int a01 = HtsEccSobelPixel(pixels, width, height, edges->top + y - 1, edges->left + x);
      int a02 = HtsEccSobelPixel(pixels, width, height, edges->top + y - 1, edges->left + x + 1);
      int a10 = HtsEccSobelPixel(pixels, width, height, edges->top + y, edges->left + x - 1);
      int a12 = HtsEccSobelPixel(pixels, width, height, edges->top + y, edges->left + x + 1);
      int a20 = HtsEccSobelPixel(pixels, width, height, edges->top + y + 1, edges->left + x - 1);
      int a21 = HtsEccSobelPixel(pixels, width, height, edges->top + y + 1, edges->left + x);
      int a22 = HtsEccSobelPixel(pixels, width, height, edges->top + y + 1, edges->left + x + 1);
      double gx = a02 - a00 + 2 * (a12 - a10) + a22 - a20;
      double gy = a20 + 2 * a21 + a22 - a00 - 2 * a01 - a02;
      double ax = fabs(gx);
      double ay = fabs(gy);
      int pos = y * edges->width + x;

      magnitude[pos] = (float)sqrt(gx * gx + gy * gy);
      if (ax >= ay * 2.414213562373095)
        direction[pos] = 0;
      else if (ay >= ax * 2.414213562373095)
        direction[pos] = 2;
      else
        direction[pos] = gx * gy >= 0.0 ? 1 : 3;
    }
  for (y = 1; y < edges->height - 1; y++)
    for (x = 1; x < edges->width - 1; x++)
    {
      int pos = y * edges->width + x;
      int n0;
      int n1;
      int in_region = weak[pos];

      weak[pos] = 0;
      if (direction[pos] == 0)
      {
        n0 = pos - 1;
        n1 = pos + 1;
      }
      else if (direction[pos] == 1)
      {
        n0 = pos - edges->width + 1;
        n1 = pos + edges->width - 1;
      }
      else if (direction[pos] == 2)
      {
        n0 = pos - edges->width;
        n1 = pos + edges->width;
      }
      else
      {
        n0 = pos - edges->width - 1;
        n1 = pos + edges->width + 1;
      }
      if (magnitude[pos] < magnitude[n0] || magnitude[pos] < magnitude[n1])
        continue;
      if (magnitude[pos] >= 80.0f && in_region)
      {
        edges->data[pos] = 1;
        queue[tail++] = pos;
      }
      else if (magnitude[pos] >= 20.0f && in_region)
        weak[pos] = 1;
    }
  while (head < tail)
  {
    int pos = queue[head++];
    int py = pos / edges->width;
    int px = pos % edges->width;
    int dy;
    int dx;

    for (dy = -1; dy <= 1; dy++)
      for (dx = -1; dx <= 1; dx++)
      {
        int nx = px + dx;
        int ny = py + dy;
        int next;

        if (nx < 0 || nx >= edges->width || ny < 0 || ny >= edges->height)
          continue;
        next = ny * edges->width + nx;
        if (weak[next] && !edges->data[next])
        {
          edges->data[next] = 1;
          queue[tail++] = next;
        }
      }
  }
cleanup:
  free(magnitude);
  free(direction);
  free(weak);
  free(queue);
  if (!ok)
  {
    free(edges->data);
    memset(edges, 0, sizeof(*edges));
  }
}

static void HtsEccSegmentsFree(HtsEccSegments* segments)
{
  free(segments->values);
  memset(segments, 0, sizeof(*segments));
}

static double HtsEccFitPoints(HtsEccProjected const* points, int count,
                              double angle, HtsEccSegment* segment)
{
  double cx = 0.0;
  double cy = 0.0;
  double xx = 0.0;
  double xy = 0.0;
  double yy = 0.0;
  double ux = cos(angle);
  double uy = sin(angle);
  double a;
  double b;
  double nx;
  double ny;
  double length;
  double t;
  double error = 0.0;
  int i;

  if (count < 2)
    return -1.0;
  for (i = 0; i < count; i++)
  {
    cx += points[i].x;
    cy += points[i].y;
  }
  cx /= count;
  cy /= count;
  for (i = 0; i < count; i++)
  {
    double dx = points[i].x - cx;
    double dy = points[i].y - cy;

    xx += dx * dx;
    xy += dx * dy;
    yy += dy * dy;
  }
  a = 0.5 * (yy - xx);
  b = hypot(a, xy);
  nx = b - a;
  ny = xy;
  if (nx * ux + ny * uy < 0.0)
  {
    nx = -nx;
    ny = -ny;
  }
  length = hypot(nx, ny);
  if (length > 0.0)
  {
    ux = nx / length;
    uy = ny / length;
  }
  t = (points[0].x - cx) * ux + (points[0].y - cy) * uy;
  segment->a.x = cx + t * ux;
  segment->a.y = cy + t * uy;
  t = (points[count - 1].x - cx) * ux + (points[count - 1].y - cy) * uy;
  segment->b.x = cx + t * ux;
  segment->b.y = cy + t * uy;
  segment->angle = atan2(uy, ux);
  segment->length = hypot(segment->b.x - segment->a.x,
                          segment->b.y - segment->a.y);
  for (i = 0; i < count; i++)
  {
    double dx = points[i].x - cx;
    double dy = points[i].y - cy;
    double distance = dy * ux - dx * uy;

    error += distance * distance;
  }
  return sqrt(error / count);
}

static void HtsEccAppendSegment(HtsEccSegments* segments, HtsEccProjected const* first,
                                HtsEccProjected const* last, double angle)
{
  HtsEccSegment segment;
  int index = segments->count;

  HtsEccFitPoints(first, (int)(last - first + 1), angle, &segment);
  if (segments->count == 128)
  {
    int i;
    int weakest = 0;

    for (i = 1; i < segments->count; i++)
      if (segments->values[i].length < segments->values[weakest].length)
        weakest = i;
    if (segment.length <= segments->values[weakest].length)
      return;
    index = weakest;
  }
  else
  {
    if (segments->count == segments->capacity)
    {
      int capacity = segments->capacity == 0 ? 32 : segments->capacity * 2;
      HtsEccSegment* values = (HtsEccSegment*)realloc(
          segments->values, (size_t)capacity * sizeof(HtsEccSegment));

      if (values == NULL)
        return;
      segments->values = values;
      segments->capacity = capacity;
    }
    segments->count++;
  }
  segments->values[index] = segment;
}

static void HtsEccCollectSegments(HtsEccEdges const* edges, double angle,
                                  HtsEccSegments* segments)
{
  HtsEccProjected* points = NULL;
  HtsEccProjected* ordered = NULL;
  size_t* offsets = NULL;
  int count = edges->count;
  double sa = sin(angle);
  double ca = cos(angle);
  int min_rho = INT_MAX;
  int max_rho = INT_MIN;
  int first = 0;
  int last;
  int i;

  if (count == 0)
    return;
  points = (HtsEccProjected*)malloc((size_t)count * sizeof(HtsEccProjected));
  if (points == NULL)
    return;
  for (i = 0; i < count; i++)
  {
    double px = edges->points[i].x;
    double py = edges->points[i].y;
    int rho = (int)floor(py * ca - px * sa + 0.5);

    points[i].rho = rho;
    points[i].t = px * ca + py * sa;
    points[i].x = edges->points[i].x;
    points[i].y = edges->points[i].y;
    if (rho < min_rho) min_rho = rho;
    if (rho > max_rho) max_rho = rho;
  }
  offsets = (size_t*)calloc((size_t)(max_rho - min_rho + 2), sizeof(size_t));
  ordered = (HtsEccProjected*)malloc((size_t)count * sizeof(HtsEccProjected));
  if (offsets == NULL || ordered == NULL)
    goto cleanup;
  for (i = 0; i < count; i++)
    offsets[(int)points[i].rho - min_rho + 1]++;
  for (i = 1; i <= max_rho - min_rho + 1; i++)
    offsets[i] += offsets[i - 1];
  for (i = 0; i < count; i++)
    ordered[offsets[(int)points[i].rho - min_rho]++] = points[i];
  free(points);
  points = ordered;
  ordered = NULL;
  while (first < count)
  {
    int start;
    int end;

    last = first + 1;
    while (last < count && points[last].rho == points[first].rho)
      last++;
    qsort(points + first, (size_t)(last - first), sizeof(HtsEccProjected),
          HtsEccProjectedTCompare);
    start = first;
    for (end = first + 1; end <= last; end++)
      if (end == last || points[end].t - points[end - 1].t > 4.0)
      {
        if (end - start >= 2 && points[end - 1].t - points[start].t >= 45.0)
          HtsEccAppendSegment(segments, &points[start], &points[end - 1], angle);
        start = end;
      }
    first = last;
  }
cleanup:
  free(points);
  free(ordered);
  free(offsets);
}

static double HtsEccAngleDistance(double a, double b)
{
  double d = remainder(a - b, 3.14159265358979323846);

  return fabs(d);
}

static void HtsEccUnionSegments(HtsEccSegments* segments)
{
  for (;;)
  {
    double best = 15.0;
    int first = -1;
    int second = -1;
    int i;
    int j;

    for (i = 0; i < segments->count; i++)
      for (j = i + 1; j < segments->count; j++)
      {
        HtsEccSegment const* a = &segments->values[i];
        HtsEccSegment const* b = &segments->values[j];
        HtsEccPoint const* pa[2] = { &a->a, &a->b };
        HtsEccPoint const* pb[2] = { &b->a, &b->b };
        double angle = HtsEccAngleDistance(a->angle, b->angle);
        double nx = -sin(a->angle);
        double ny = cos(a->angle);
        double offset = fabs((b->a.x - a->a.x) * nx + (b->a.y - a->a.y) * ny);
        int u;
        int v;

        if (angle >= 0.3 || offset > 2.0)
          continue;
        for (u = 0; u < 2; u++)
          for (v = 0; v < 2; v++)
          {
            double distance = hypot(pa[u]->x - pb[v]->x, pa[u]->y - pb[v]->y);

            if (distance < best)
            {
              best = distance;
              first = i;
              second = j;
            }
          }
      }
    if (first < 0)
      break;
    {
      HtsEccSegment* a = &segments->values[first];
      HtsEccSegment const* b = &segments->values[second];
      HtsEccPoint const* points[4] = { &a->a, &a->b, &b->a, &b->b };
      double la = a->length > 1e-9 ? a->length : 1e-9;
      double lb = b->length > 1e-9 ? b->length : 1e-9;
      double sign = cos(a->angle) * cos(b->angle) + sin(a->angle) * sin(b->angle) < 0.0 ? -1.0 : 1.0;
      double dx = cos(a->angle) * la + sign * cos(b->angle) * lb;
      double dy = sin(a->angle) * la + sign * sin(b->angle) * lb;
      double length = hypot(dx, dy);
      double cx = ((a->a.x + a->b.x) * la + (b->a.x + b->b.x) * lb) / (2.0 * (la + lb));
      double cy = ((a->a.y + a->b.y) * la + (b->a.y + b->b.y) * lb) / (2.0 * (la + lb));
      double tmin;
      double tmax;
      int k;

      if (length > 0.0)
      {
        dx /= length;
        dy /= length;
      }
      tmin = tmax = (points[0]->x - cx) * dx + (points[0]->y - cy) * dy;
      for (k = 1; k < 4; k++)
      {
        double t = (points[k]->x - cx) * dx + (points[k]->y - cy) * dy;
        if (t < tmin) tmin = t;
        if (t > tmax) tmax = t;
      }
      a->a.x = cx + tmin * dx;
      a->a.y = cy + tmin * dy;
      a->b.x = cx + tmax * dx;
      a->b.y = cy + tmax * dy;
      a->angle = atan2(dy, dx);
      a->length = hypot(a->b.x - a->a.x, a->b.y - a->a.y);
      memmove(&segments->values[second], &segments->values[second + 1],
              (size_t)(segments->count - second - 1) * sizeof(HtsEccSegment));
      segments->count--;
    }
  }
}

static int HtsEccChoosePair(HtsEccSegments const* segments, double phi,
                            HtsEccSegment const** first, HtsEccSegment const** second)
{
  double best = -1.0;
  int i;
  int j;

  for (i = 0; i < segments->count; i++)
    for (j = i + 1; j < segments->count; j++)
    {
      HtsEccSegment const* a = &segments->values[i];
      HtsEccSegment const* b = &segments->values[j];
      double da = HtsEccAngleDistance(a->angle, phi);
      double db = HtsEccAngleDistance(b->angle, phi - 3.14159265358979323846 / 2.0);
      double score;
      int swap = 0;

      if (da >= 0.35 || db >= 0.35)
      {
        da = HtsEccAngleDistance(a->angle, phi - 3.14159265358979323846 / 2.0);
        db = HtsEccAngleDistance(b->angle, phi);
        swap = 1;
      }
      if (da >= 0.35 || db >= 0.35)
        continue;
      score = a->length + b->length - 80.0 * (da + db);
      if (score > best)
      {
        best = score;
        *first = swap ? b : a;
        *second = swap ? a : b;
      }
    }
  return best >= 0.0;
}

static double HtsEccLineSupport(HtsEccEdges const* edges, HtsEccPoint a,
                                HtsEccPoint b)
{
  double total = 0.0;
  int i;

  for (i = 0; i < 500; i++)
  {
    double t = (double)i / 499.0;
    double x = a.x + (b.x - a.x) * t;
    double y = a.y + (b.y - a.y) * t;
    int ix = (int)floor(x + 0.5) - edges->left;
    int iy = (int)floor(y + 0.5) - edges->top;

    if (ix >= 0 && ix < edges->width && iy >= 0 && iy < edges->height &&
        edges->data[iy * edges->width + ix])
      total += 1.0;
  }
  return total;
}

static int HtsEccRefineGrid(uint8_t const* pixels, int width, int height,
                            Hrlregion const* region, HtsEcc200Symbol* symbol)
{
  HtsEccEdges edges;
  HtsEccSegments segments;
  HtsEccProjected point;
  HtsEccSegment const* first;
  HtsEccSegment const* second;
  HtsEccPoint intersection;
  HtsEccPoint u;
  HtsEccPoint v;
  double phi = atan2(symbol->grid_rows[1] - symbol->grid_rows[0],
                     symbol->grid_cols[1] - symbol->grid_cols[0]);
  double side = 0.5 * (hypot(symbol->grid_cols[1] - symbol->grid_cols[0],
                             symbol->grid_rows[1] - symbol->grid_rows[0]) +
                       hypot(symbol->grid_cols[3] - symbol->grid_cols[0],
                             symbol->grid_rows[3] - symbol->grid_rows[0]));
  double best_top = -1.0;
  double best_right = -1.0;
  double top_distance = 0.0;
  double right_distance = 0.0;
  double scale;
  double rows[4];
  double cols[4];
  double displacement = 0.0;
  int i;
  int start = 0;
  int ok = 0;
  memset(&segments, 0, sizeof(segments));
  HtsEccCanny(pixels, width, height, region, &edges);
  if (edges.data == NULL)
    return 0;
  for (i = 0; i < edges.width * edges.height; i++)
    if (edges.data[i])
      edges.count++;
  if (edges.count == 0)
    goto cleanup;
  edges.points = (HtsEccPoint*)malloc((size_t)edges.count * sizeof(HtsEccPoint));
  if (edges.points == NULL)
    goto cleanup;
  edges.count = 0;
  for (i = 0; i < edges.width * edges.height; i++)
    if (edges.data[i])
    {
      edges.points[edges.count].x = edges.left + i % edges.width;
      edges.points[edges.count].y = edges.top + i / edges.width;
      edges.count++;
    }
  for (scale = -0.035; scale <= 0.0351; scale += 3.14159265358979323846 / 720.0)
  {
    HtsEccCollectSegments(&edges, phi + scale, &segments);
    HtsEccCollectSegments(&edges, phi - 3.14159265358979323846 / 2.0 + scale, &segments);
  }
  HtsEccUnionSegments(&segments);
  if (!HtsEccChoosePair(&segments, phi, &first, &second))
  {
    HtsEccSegmentsFree(&segments);
    for (scale = -0.35; scale <= 0.3501; scale += 3.14159265358979323846 / 720.0)
      if (fabs(scale) > 0.035)
      {
        HtsEccCollectSegments(&edges, phi + scale, &segments);
        HtsEccCollectSegments(&edges, phi - 3.14159265358979323846 / 2.0 + scale, &segments);
      }
      HtsEccUnionSegments(&segments);
      if (!HtsEccChoosePair(&segments, phi, &first, &second))
      goto cleanup;
  }
  u.x = cos(first->angle);
  u.y = sin(first->angle);
  v.x = cos(second->angle);
  v.y = sin(second->angle);
  point.x = second->a.x - first->a.x;
  point.y = second->a.y - first->a.y;
  {
    double det = u.x * (-v.y) - (-v.x) * u.y;
    double t;

    if (fabs(det) < 1e-12)
      goto cleanup;
    t = (point.x * (-v.y) - (-v.x) * point.y) / det;
    intersection.x = first->a.x + t * u.x;
    intersection.y = first->a.y + t * u.y;
  }
  for (scale = side * 0.88; scale <= side * 1.12 + 1e-9; scale += 0.25)
  {
    HtsEccPoint a = { intersection.x - u.x * scale, intersection.y - u.y * scale };
    HtsEccPoint b = { a.x - v.x * scale, a.y - v.y * scale };
    double score = HtsEccLineSupport(&edges, a, b);

    if (score > best_top)
    {
      best_top = score;
      top_distance = scale;
    }
    a.x = intersection.x - v.x * scale;
    a.y = intersection.y - v.y * scale;
    b.x = intersection.x - u.x * scale - v.x * scale;
    b.y = intersection.y - u.y * scale - v.y * scale;
    score = HtsEccLineSupport(&edges, a, b);
    if (score > best_right)
    {
      best_right = score;
      right_distance = scale;
    }
  }
  if (fabs(top_distance - side) > 5.0 || fabs(right_distance - side) > 5.0)
    goto cleanup;
  {
    double aligned_rows[4];
    double aligned_cols[4];
    double best_displacement = 0.0;
    int reverse;

    cols[0] = intersection.x - u.x * top_distance;
    rows[0] = intersection.y - u.y * top_distance;
    cols[1] = intersection.x;
    rows[1] = intersection.y;
    cols[2] = intersection.x - v.x * right_distance;
    rows[2] = intersection.y - v.y * right_distance;
    cols[3] = intersection.x - u.x * top_distance - v.x * right_distance;
    rows[3] = intersection.y - u.y * top_distance - v.y * right_distance;
    for (reverse = 0; reverse < 2; reverse++)
      for (start = 0; start < 4; start++)
      {
        displacement = 0.0;
        for (i = 0; i < 4; i++)
        {
          int j = (start + i) % 4;
          double distance;

          aligned_rows[i] = reverse ? rows[(4 - j) % 4] : rows[j];
          aligned_cols[i] = reverse ? cols[(4 - j) % 4] : cols[j];
          distance = fabs(aligned_cols[i] - symbol->grid_cols[i]);
          if (distance > displacement) displacement = distance;
          distance = fabs(aligned_rows[i] - symbol->grid_rows[i]);
          if (distance > displacement) displacement = distance;
        }
        if ((reverse == 0 && start == 0) || displacement < best_displacement)
        {
          memcpy(symbol->rows, aligned_rows, sizeof(aligned_rows));
          memcpy(symbol->cols, aligned_cols, sizeof(aligned_cols));
          best_displacement = displacement;
        }
      }
    if (best_displacement > 8.0)
      goto cleanup;
    symbol->rows[4] = symbol->rows[0];
    symbol->cols[4] = symbol->cols[0];
  }
  ok = 1;
cleanup:
  HtsEccSegmentsFree(&segments);
  free(edges.points);
  free(edges.data);
  return ok;
}

static int HtsEccTryCandidate(uint8_t const* pixels, int width, int height,
                              Hrlregion const* region, int recognition, int max_border,
                              int allow_fallback, HtsEcc200Symbol* symbol)
{
  double center_row;
  double center_col;
  double phi;
  double length1;
  double length2;
  HtsEccLocal local;
  Hrlregion* dense = HtsEccDenseRegion(region);
  uint8_t modules[16 * 16];
  double candidate_rows[65][4];
  double candidate_cols[65][4];
  double area = HtsEccMinRect(dense != NULL ? dense : region, &center_row, &center_col,
                              &phi, &length1, &length2);
  int r0 = INT_MAX;
  int c0 = INT_MAX;
  int r1 = INT_MIN;
  int c1 = INT_MIN;
  int candidate_count = 0;
  int scale_index;
  int angle_index;
  int candidate_index;
  int best_bits = INT_MAX;
  int best_border = INT_MAX;
  int best_angle = INT_MAX;
  int best_scale = INT_MAX;
  int best_first = INT_MAX;
  int best_length = 0;
  char best_text[256];

  free(dense);
  if (area <= 0.0)
    return 0;
  {
    char const* lp = getenv("HTS_DATACODE_FIT");

    if (lp != NULL && lp[0] != 0)
    {
      FILE* f = fopen(lp, "a");

      if (f != NULL)
      {
        fprintf(f, "initial center=(%.3f,%.3f) phi=%.6f l1=%.4f l2=%.4f area=%.1f\n",
                center_row, center_col, phi, length1, length2, area);
        fclose(f);
      }
    }
  }
  for (scale_index = 0; scale_index < 5; scale_index++)
    for (angle_index = 0; angle_index < 13; angle_index++)
    {
      double scale;
      double candidate_phi;

      if (recognition == 0 && (scale_index != 4 || angle_index != 6))
        continue;
      scale = 0.8 + scale_index * 0.05;
      candidate_phi = phi - 0.3 + angle_index * 0.05;
      double long_row = -length1 * scale * sin(candidate_phi);
      double long_col = length1 * scale * cos(candidate_phi);
      double short_row = length2 * scale * cos(candidate_phi);
      double short_col = length2 * scale * sin(candidate_phi);
      double* rows = candidate_rows[candidate_count];
      double* cols = candidate_cols[candidate_count];
      int i;

      candidate_count++;
      rows[0] = center_row - long_row + short_row;
      cols[0] = center_col - long_col + short_col;
      rows[1] = center_row + long_row + short_row;
      cols[1] = center_col + long_col + short_col;
      rows[2] = center_row + long_row - short_row;
      cols[2] = center_col + long_col - short_col;
      rows[3] = center_row - long_row - short_row;
      cols[3] = center_col - long_col - short_col;
      for (i = 0; i < 4; i++)
      {
        int top = (int)floor(rows[i]);
        int bottom = (int)ceil(rows[i]);
        int left = (int)floor(cols[i]);
        int right = (int)ceil(cols[i]);

        if (top < r0) r0 = top;
        if (bottom > r1) r1 = bottom;
        if (left < c0) c0 = left;
        if (right > c1) c1 = right;
      }
    }
  memset(&local, 0, sizeof(local));
  if (!HtsEccLocalInit(&local, pixels, width, height, r0, c0, r1, c1))
  {
    free(local.sum);
    free(local.squares);
    free(local.foreground);
    return 0;
  }
  for (candidate_index = 0; candidate_index < candidate_count; candidate_index++)
  {
    double const* rows = candidate_rows[candidate_index];
    double const* cols = candidate_cols[candidate_index];
    int orientation;

    HtsEccSample(&local, pixels, width, rows, cols, 5, modules);
    for (orientation = 0; orientation < 8; orientation++)
    {
      char text[256];
      int first_bits = 0;
      int first_border = 0;
      int length = HtsEccDecode16(modules, orientation, max_border, text, sizeof(text),
                                  &first_bits, &first_border);

      if (length > 0)
      {
        char verify[256];
        int strict_bits = 0;
        int strict_border = 0;
        int angle_distance = abs(candidate_index % 13 - 6);
        int scale_distance = abs(candidate_index / 13 - 4);
        int start = 0;
        int i;

        HtsEccSample(&local, pixels, width, rows, cols, 9, modules);
        {
          int strict_length = HtsEccDecode16(modules, orientation, max_border, verify,
                                             sizeof(verify), &strict_bits, &strict_border);
          if (strict_length <= 0 || strcmp(verify, text) != 0)
          {
            if (allow_fallback && (best_length == 0 || best_bits >= 1000) &&
                first_bits <= 8 && first_border <= 8)
            {
              strict_bits = 1000 + first_bits;
              strict_border = first_border;
            }
            else
              continue;
          }
        }
        if (strict_bits < best_bits ||
            (strict_bits == best_bits && strict_border < best_border) ||
            (strict_bits == best_bits && strict_border == best_border &&
             angle_distance < best_angle) ||
            (strict_bits == best_bits && strict_border == best_border &&
             angle_distance == best_angle && scale_distance < best_scale) ||
            (strict_bits == best_bits && strict_border == best_border &&
             angle_distance == best_angle && scale_distance == best_scale &&
             first_bits < best_first))
        {
          best_bits = strict_bits;
          best_border = strict_border;
          best_angle = angle_distance;
          best_scale = scale_distance;
          best_first = first_bits;
          best_length = length;
          memcpy(best_text, text, (size_t)length + 1);
          symbol->size = 16;
          symbol->orientation = orientation;
          for (i = 0; i < 4; i++)
          {
            symbol->grid_rows[i] = rows[i];
            symbol->grid_cols[i] = cols[i];
          }
          for (i = 1; i < 4; i++)
            if (cols[i] < cols[start])
              start = i;
          for (i = 0; i < 4; i++)
          {
            symbol->rows[i] = rows[(start + i) % 4];
            symbol->cols[i] = cols[(start + i) % 4];
          }
          symbol->rows[4] = rows[start];
          symbol->cols[4] = cols[start];
        }
      }
    }
  }
  free(local.sum);
  free(local.squares);
  free(local.foreground);
  if (best_length > 0)
  {
    char const* lp = getenv("HTS_DATACODE_FIT");

    if (lp != NULL && lp[0] != 0)
    {
      FILE* f = fopen(lp, "a");

      if (f != NULL)
      {
        fprintf(f, "best orientation=%d corners=(%.17g,%.17g) (%.17g,%.17g) (%.17g,%.17g) (%.17g,%.17g)\n",
                symbol->orientation,
                symbol->grid_cols[0], symbol->grid_rows[0],
                symbol->grid_cols[1], symbol->grid_rows[1],
                symbol->grid_cols[2], symbol->grid_rows[2],
                symbol->grid_cols[3], symbol->grid_rows[3]);
        fclose(f);
      }
    }
    symbol->text = (char*)malloc((size_t)best_length + 1);
    if (symbol->text == NULL)
      return 0;
    memcpy(symbol->text, best_text, (size_t)best_length + 1);
    (void)HtsEccRefineGrid(pixels, width, height, region, symbol);
    return 1;
  }
  return 0;
}

static int HtsEccAppendRun(HtsEccRun** runs, size_t* capacity, int* nruns,
                           int row, int cb, int ce, int previous_begin,
                           int previous_end, int* previous_index, int* count)
{
  int index;
  int other;

  if ((size_t)*nruns == *capacity)
  {
    size_t new_capacity = *capacity * 2;
    HtsEccRun* grown = (HtsEccRun*)realloc(
        *runs, new_capacity * sizeof(HtsEccRun));

    if (grown == NULL)
      return 0;
    *runs = grown;
    *capacity = new_capacity;
  }
  index = (*nruns)++;
  (*runs)[index].row = row;
  (*runs)[index].cb = cb;
  (*runs)[index].ce = ce;
  (*runs)[index].parent = index;
  (*runs)[index].root = -1;
  *count += ce - cb + 1;
  while (*previous_index < previous_end && (*runs)[*previous_index].ce < cb)
    (*previous_index)++;
  for (other = *previous_index;
       other < previous_end && (*runs)[other].cb <= ce; other++)
    HtsEccUnion(*runs, index, other);
  return 1;
}

static int HtsEccThreshold(uint8_t const* pixels, int width, int height,
                           int threshold, int recognition, int max_border,
                           int allow_fallback, HtsEcc200Symbol* symbol)
{
  HtsEccRun* runs = NULL;
  HtsEccComponent* components = NULL;
  Hrlregion** regions = NULL;
  size_t run_capacity = (size_t)width * 16;
  size_t component_capacity = (size_t)width * 2;
  int nruns = 0;
  int count = 0;
  int ncomp = 0;
  int r;
  int result = 0;
  int i;

  runs = (HtsEccRun*)malloc(run_capacity * sizeof(HtsEccRun));
  components = (HtsEccComponent*)calloc(component_capacity, sizeof(HtsEccComponent));
  if (runs == NULL || components == NULL)
    goto cleanup;
  {
    __m128i bias = _mm_set1_epi8((char)0x80);
    __m128i cutoff = _mm_set1_epi8((char)(threshold ^ 0x80));
    int blocks = (width + 15) / 16;
    int previous_begin = 0;
    int previous_end = 0;

    for (r = 0; r < height; r++)
    {
      uint8_t const* row = pixels + (size_t)r * (size_t)width;
      int previous_index = previous_begin;
      int current_begin = nruns;
      int start = -1;
      int block;

      for (block = 0; block < blocks; block++)
      {
        int base = block * 16;
        int remaining = width - base;
        unsigned bits;
        __m128i values;

        if (remaining >= 16)
          values = _mm_loadu_si128((__m128i const*)(row + base));
        else
        {
          uint8_t tail[16] = { 0 };
          memcpy(tail, row + base, (size_t)remaining);
          values = _mm_loadu_si128((__m128i const*)tail);
        }
        values = _mm_xor_si128(values, bias);
        bits = (unsigned)_mm_movemask_epi8(_mm_cmpgt_epi8(values, cutoff));
        if (remaining < 16)
          bits &= (1u << remaining) - 1u;
        if (start >= 0)
        {
          unsigned long first;

          if (bits == 0)
          {
            if (!HtsEccAppendRun(&runs, &run_capacity, &nruns, r, start, base - 1,
                                 previous_begin, previous_end, &previous_index, &count))
              goto cleanup;
            start = -1;
            continue;
          }
          _BitScanForward(&first, bits);
          if (first != 0)
          {
            if (!HtsEccAppendRun(&runs, &run_capacity, &nruns, r, start,
                                 base + (int)first - 1, previous_begin, previous_end,
                                 &previous_index, &count))
              goto cleanup;
            start = -1;
          }
        }
        while (bits != 0)
        {
          unsigned long first;
          unsigned long zero;
          unsigned shifted;
          unsigned inverted;

          _BitScanForward(&first, bits);
          shifted = bits >> first;
          inverted = ~shifted;
          if (start < 0)
            start = base + (int)first;
          if (shifted == (0xffffu >> first))
            break;
          _BitScanForward(&zero, inverted);
          if (!HtsEccAppendRun(&runs, &run_capacity, &nruns, r, start,
                               base + (int)(first + zero) - 1, previous_begin,
                               previous_end, &previous_index, &count))
            goto cleanup;
          start = -1;
          bits >>= first + zero;
        }
      }
      if (start >= 0 &&
          !HtsEccAppendRun(&runs, &run_capacity, &nruns, r, start, width - 1,
                           previous_begin, previous_end, &previous_index, &count))
        goto cleanup;
      previous_begin = current_begin;
      previous_end = nruns;
    }
  }
  for (i = 0; i < nruns; i++)
  {
    HtsEccRun const* run = &runs[i];
    int root = HtsEccRoot(runs, i);
    int index = runs[root].root;
    HtsEccComponent* component;

    if (index < 0)
    {
      if ((size_t)ncomp == component_capacity)
      {
        size_t new_capacity = component_capacity * 2;
        HtsEccComponent* grown = (HtsEccComponent*)realloc(
            components, new_capacity * sizeof(HtsEccComponent));

        if (grown == NULL)
          goto cleanup;
        components = grown;
        memset(components + component_capacity, 0,
               (new_capacity - component_capacity) * sizeof(HtsEccComponent));
        component_capacity = new_capacity;
      }
      index = ncomp++;
      runs[root].root = index;
      components[index].r0 = components[index].r1 = run->row;
      components[index].c0 = components[index].c1 = run->cb;
    }
    component = &components[index];
    component->area += run->ce - run->cb + 1;
    component->runs++;
    if (run->row < component->r0) component->r0 = run->row;
    if (run->row > component->r1) component->r1 = run->row;
    if (run->cb < component->c0) component->c0 = run->cb;
    if (run->ce > component->c1) component->c1 = run->ce;
    runs[i].root = index;
  }
  if (ncomp > 0)
  {
    regions = (Hrlregion**)calloc((size_t)ncomp, sizeof(Hrlregion*));
    if (regions == NULL)
      goto cleanup;
  }
  for (i = 0; i < ncomp; i++)
  {
    int w = components[i].c1 - components[i].c0 + 1;
    int h = components[i].r1 - components[i].r0 + 1;

    if (components[i].area < 2000 || components[i].area * 2 < w * h ||
        components[i].runs > 1024 || w < 64 || h < 64 || w > 512 || h > 512 ||
        w > 2 * h || h > 2 * w || components[i].r0 == 0 || components[i].c0 == 0 ||
        components[i].r1 == height - 1 || components[i].c1 == width - 1)
      continue;
    regions[i] = HtsRegionAlloc((size_t)components[i].runs);
  }
  for (i = 0; i < nruns; i++)
  {
    HtsEccRun const* run = &runs[i];

    if (regions[run->root] != NULL)
      HtsRegionAddRun(regions[run->root], run->row, run->cb, run->ce);
  }
  {
    char const* path = getenv("HTS_DATACODE_LOG");

    if (path != NULL && path[0] != '\0')
    {
      FILE* f = fopen(path, "a");
      if (f != NULL)
      {
        fprintf(f, "threshold=%d runs=%d components=%d\n", threshold, count, ncomp);
        {
          int largest = 0;

          for (i = 1; i < ncomp; i++)
            if (components[i].area > components[largest].area)
              largest = i;
          if (ncomp > 0)
            fprintf(f, "largest=%d area=%d runs=%d bbox=%d,%d,%d,%d\n", largest,
                    components[largest].area, components[largest].runs,
                    components[largest].r0, components[largest].c0,
                    components[largest].r1, components[largest].c1);
        }
        for (i = 0; i < ncomp; i++)
          if (components[i].area >= 200)
            fprintf(f, "candidate=%d area=%d runs=%d bbox=%d,%d,%d,%d\n", i,
                    components[i].area, components[i].runs, components[i].r0,
                    components[i].c0, components[i].r1, components[i].c1);
        fclose(f);
      }
    }
  }
  for (i = 0; i < ncomp && result == 0; i++)
    if (regions[i] != NULL && regions[i]->num <= 1024)
      result = HtsEccTryCandidate(pixels, width, height, regions[i], recognition,
                                  max_border, allow_fallback, symbol);

cleanup:
  if (regions != NULL)
  {
    for (i = 0; i < ncomp; i++)
      free(regions[i]);
    free(regions);
  }
  free(runs);
  free(components);
  return result;
}

static int HtsEccPreferredThreshold(uint8_t const* pixels, size_t total)
{
  uint64_t sum = 0;
  size_t count = 0;
  size_t i;
  double mean;
  int threshold;

  for (i = 0; i < total; i += 64)
  {
    sum += pixels[i];
    count++;
  }
  mean = count > 0 ? (double)sum / (double)count : 0.0;
  threshold = ((int)(mean * 1.5) + 5) / 10 * 10;
  if (threshold < 10) threshold = 10;
  if (threshold > 100) threshold = 100;
  return threshold;
}

int HtsEcc200DetectEx(uint8_t const* pixels, int width, int height,
                      int recognition, int allow_fallback, HtsEcc200Symbol* symbol)
{
  int order[10];
  int order_count = 0;
  int threshold;
  int result = 0;
  int i;

  if (pixels == NULL || symbol == NULL || width < 32 || height < 32)
    return 0;
  memset(symbol, 0, sizeof(*symbol));
  order[order_count++] = HtsEccPreferredThreshold(
      pixels, (size_t)width * (size_t)height);
  for (threshold = order[0] + 10; threshold <= 100; threshold += 10)
    order[order_count++] = threshold;
  for (threshold = order[0] - 10; threshold >= 10; threshold -= 10)
    order[order_count++] = threshold;
  for (i = 0; i < order_count && result == 0; i++)
  {
    char const* path = getenv("HTS_DATACODE_PROFILE");
    clock_t started = clock();

    threshold = order[i];
    result = HtsEccThreshold(pixels, width, height, threshold, recognition, 16,
                             allow_fallback, symbol);
    if (path != NULL && path[0] != '\0')
    {
      FILE* f = fopen(path, "a");
      if (f != NULL)
      {
        fprintf(f, "threshold=%d result=%d cpu_ms=%.3f\n", threshold, result,
                (double)(clock() - started) * 1000.0 / CLOCKS_PER_SEC);
        fclose(f);
      }
    }
  }
  if (result == 0)
  {
    free(symbol->text);
    symbol->text = NULL;
  }
  return result;
}


int HtsEcc200Detect(uint8_t const* pixels, int width, int height,
                    int recognition, HtsEcc200Symbol* symbol)
{
  return HtsEcc200DetectEx(pixels, width, height, recognition, 0, symbol);
}
