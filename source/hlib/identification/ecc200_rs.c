#include <stdlib.h>
#include <string.h>

#include "ecc200.h"

#define HTS_RS_MAX 2500

typedef struct
{
  int exp[512];
  int log[256];
} HtsRsField;

typedef struct
{
  int n;
  int c[HTS_RS_MAX];
} HtsRsPoly;

static void HtsRsFieldInit(HtsRsField* field)
{
  int x = 1;
  int i;

  for (i = 0; i < 255; i++)
  {
    field->exp[i] = x;
    field->log[x] = i;
    x <<= 1;
    if (x & 0x100)
      x ^= 0x12d;
  }
  for (i = 255; i < 512; i++)
    field->exp[i] = field->exp[i - 255];
  field->log[0] = 0;
}

static int HtsRsMul(HtsRsField const* field, int a, int b)
{
  if (a == 0 || b == 0)
    return 0;
  return field->exp[field->log[a] + field->log[b]];
}

static int HtsRsInv(HtsRsField const* field, int a)
{
  if (a == 0)
    return 0;
  return field->exp[255 - field->log[a]];
}

static int HtsRsEval(HtsRsField const* field, HtsRsPoly const* poly, int x)
{
  int value = 0;
  int i;

  for (i = 0; i < poly->n; i++)
    value = HtsRsMul(field, value, x) ^ poly->c[i];
  return value;
}

static void HtsRsNormalize(HtsRsPoly* poly)
{
  while (poly->n > 1 && poly->c[0] == 0)
  {
    memmove(poly->c, poly->c + 1, (size_t)(poly->n - 1) * sizeof(int));
    poly->n--;
  }
}

static void HtsRsMonomial(HtsRsPoly* poly, int degree, int coefficient)
{
  int i;

  poly->n = degree + 1;
  for (i = 0; i < poly->n; i++)
    poly->c[i] = 0;
  poly->c[0] = coefficient;
}

static void HtsRsAddMonomial(HtsRsPoly* poly, int degree, int coefficient)
{
  int oldn = poly->n;
  int i;

  if (poly->n < degree + 1)
    poly->n = degree + 1;
  for (i = oldn; i < poly->n; i++)
    poly->c[i] = 0;
  poly->c[poly->n - degree - 1] ^= coefficient;
}

static void HtsRsAddScaled(HtsRsField const* field, HtsRsPoly* dst,
                           HtsRsPoly const* src, int degree, int scale)
{
  int i;

  for (i = 0; i < src->n; i++)
    dst->c[dst->n - src->n - degree + i] ^=
        HtsRsMul(field, scale, src->c[i]);
  HtsRsNormalize(dst);
}

static void HtsRsMultiply(HtsRsField const* field, HtsRsPoly* out,
                          HtsRsPoly const* a, HtsRsPoly const* b)
{
  int i;
  int j;

  out->n = a->n + b->n - 1;
  for (i = 0; i < out->n; i++)
    out->c[i] = 0;
  for (i = 0; i < a->n; i++)
    for (j = 0; j < b->n; j++)
      out->c[i + j] ^= HtsRsMul(field, a->c[i], b->c[j]);
  HtsRsNormalize(out);
}

static void HtsRsAdd(HtsRsPoly* out, HtsRsPoly const* a, HtsRsPoly const* b)
{
  int n = a->n > b->n ? a->n : b->n;
  int i;

  for (i = 0; i < n; i++)
  {
    int av = i >= n - a->n ? a->c[i - (n - a->n)] : 0;
    int bv = i >= n - b->n ? b->c[i - (n - b->n)] : 0;

    out->c[i] = av ^ bv;
  }
  out->n = n;
  HtsRsNormalize(out);
}

static void HtsRsScale(HtsRsField const* field, HtsRsPoly* poly, int scale)
{
  int i;

  for (i = 0; i < poly->n; i++)
    poly->c[i] = HtsRsMul(field, poly->c[i], scale);
}

static int HtsRsEuclidean(HtsRsField const* field, HtsRsPoly* a,
                          HtsRsPoly* b, int ec, HtsRsPoly* sigma,
                          HtsRsPoly* omega)
{
  HtsRsPoly r_last_last, t_last_last, q, product, sum;
  HtsRsPoly r_last = *a;
  HtsRsPoly r = *b;
  HtsRsPoly t_last, t;
  int outer_steps = 0;

  t_last.n = t.n = 1;
  t_last.c[0] = 0;
  t.c[0] = 1;
  if (r_last.n < r.n)
  {
    HtsRsPoly swap = r_last;
    r_last = r;
    r = swap;
  }
  while (2 * (r.n - 1) >= ec)
  {
    int denominator_inv;
    int failed = 0;
    int inner_steps = 0;

    if (++outer_steps > ec)
      return 0;
    r_last_last = r_last;
    t_last_last = t_last;
    r_last = r;
    t_last = t;
    r = r_last_last;
    q.n = 1;
    q.c[0] = 0;
    if (r_last.n == 1 && r_last.c[0] == 0)
      return 0;
    denominator_inv = HtsRsInv(field, r_last.c[0]);
    while (r.n >= r_last.n && !(r.n == 1 && r.c[0] == 0))
    {
      int degree = r.n - r_last.n;
      int scale = HtsRsMul(field, r.c[0], denominator_inv);

      if (++inner_steps > ec + 1)
        return 0;
      HtsRsAddMonomial(&q, degree, scale);
      HtsRsAddScaled(field, &r, &r_last, degree, scale);
      if (r.n > HTS_RS_MAX)
      {
        failed = 1;
        break;
      }
    }
    if (failed || r.n >= r_last.n)
      return 0;
    HtsRsMultiply(field, &product, &q, &t_last);
    HtsRsAdd(&sum, &product, &t_last_last);
    t = sum;
  }
  if (t.c[t.n - 1] == 0)
    return 0;
  {
    int inverse = HtsRsInv(field, t.c[t.n - 1]);
    *sigma = t;
    *omega = r;
    HtsRsScale(field, sigma, inverse);
    HtsRsScale(field, omega, inverse);
  }
  return 1;
}

int HtsEcc200Correct(uint8_t* codewords, int count, int ec)
{
  HtsRsField field;
  HtsRsPoly received, syndrome, a, sigma, omega;
  int errors = 0;
  int locations[512];
  int i;

  if (codewords == NULL || count < 1 || count > HTS_RS_MAX || ec < 1 ||
      ec > 511 || ec >= count)
    return 0;
  HtsRsFieldInit(&field);
  received.n = count;
  for (i = 0; i < count; i++)
    received.c[i] = codewords[i];
  syndrome.n = ec;
  errors = 0;
  for (i = 0; i < ec; i++)
  {
    int value = HtsRsEval(&field, &received, field.exp[i + 1]);

    syndrome.c[ec - 1 - i] = value;
    if (value != 0)
      errors = 1;
  }
  if (!errors)
    return 1;
  HtsRsMonomial(&a, ec, 1);
  if (!HtsRsEuclidean(&field, &a, &syndrome, ec, &sigma, &omega))
    return 0;
  errors = sigma.n - 1;
  if (errors < 1 || errors > 512)
    return 0;
  if (errors == 1)
    locations[0] = sigma.c[1];
  else
  {
    int found = 0;

    for (i = 1; i < 256 && found < errors; i++)
      if (HtsRsEval(&field, &sigma, i) == 0)
        locations[found++] = HtsRsInv(&field, i);
    if (found != errors)
      return 0;
  }
  for (i = 0; i < errors; i++)
  {
    int inverse = HtsRsInv(&field, locations[i]);
    int denominator = 1;
    int magnitude;
    int position;
    int j;

    for (j = 0; j < errors; j++)
      if (i != j)
        denominator = HtsRsMul(&field, denominator,
                               1 ^ HtsRsMul(&field, locations[j], inverse));
    if (denominator == 0)
      return 0;
    magnitude = HtsRsMul(&field, HtsRsEval(&field, &omega, inverse),
                         HtsRsInv(&field, denominator));
    magnitude = HtsRsMul(&field, magnitude, inverse);
    if (field.log[locations[i]] >= count)
      return 0;
    position = count - 1 - field.log[locations[i]];
    codewords[position] ^= (uint8_t)magnitude;
  }
  for (i = 0; i < count; i++)
    received.c[i] = codewords[i];
  for (i = 0; i < ec; i++)
    if (HtsRsEval(&field, &received, field.exp[i + 1]) != 0)
      return 0;
  return 1;
}
