#include <stdio.h>
#include <stdlib.h>

#define _HLibStatic
#include "ecc200.h"
#include "imgbase.h"
#include "ecc200_union_fixture.h"

static int CheckUnionSequences(void)
{
  int ok = 1;
  size_t s;

  for (s = 0; s < sizeof(kUnionFixtures) / sizeof(kUnionFixtures[0]); s++)
  {
    HtsEcc200UnionFixture const* fixture = &kUnionFixtures[s];
    HtsEcc200Contour* contours = (HtsEcc200Contour*)calloc(
        (size_t)fixture->input_count, sizeof(HtsEcc200Contour));
    int actual = -1;
    int cleanup_count = fixture->input_count;
    int sequence_ok = contours != NULL;
    int i;

    if (contours == NULL)
    {
      ok = 0;
      continue;
    }
    for (i = 0; sequence_ok && i < fixture->input_count; i++)
    {
      int j;
      int count = fixture->input_counts[i];
      contours[i].count = count;
      contours[i].rows = (float*)malloc((size_t)count * sizeof(float));
      contours[i].cols = (float*)malloc((size_t)count * sizeof(float));
      if (contours[i].rows == NULL || contours[i].cols == NULL)
      {
        sequence_ok = 0;
        break;
      }
      for (j = 0; j < count; j++)
      {
        contours[i].rows[j] = fixture->input_rows[i][j];
        contours[i].cols[j] = fixture->input_cols[i][j];
      }
    }
    if (sequence_ok)
    {
      actual = HtsEcc200UnionFirstPass(contours, fixture->input_count);
      sequence_ok = actual == fixture->output_count;
      if (actual >= 0)
        cleanup_count = actual;
    }
    if (sequence_ok)
      for (i = 0; i < actual; i++)
      {
        int j;
        if (contours[i].count != fixture->output_counts[i])
        {
          sequence_ok = 0;
          break;
        }
        for (j = 0; j < contours[i].count; j++)
          if (contours[i].rows[j] != fixture->output_rows[i][j] ||
              contours[i].cols[j] != fixture->output_cols[i][j])
          {
            sequence_ok = 0;
            break;
          }
        if (!sequence_ok)
          break;
      }
    if (!sequence_ok)
      fprintf(stderr, "union sequence=%d count=%d expected=%d contour=%d\n",
              (int)s, actual, fixture->output_count, i);
    for (i = 0; i < cleanup_count; i++)
    {
      free(contours[i].rows);
      free(contours[i].cols);
    }
    free(contours);
    ok = sequence_ok && ok;
  }
  return ok;
}

HLibExport Hrlregion* HtsRegionAlloc(size_t num_max)
{
  (void)num_max;
  return NULL;
}

HLibExport Herror HtsRegionAddRun(Hrlregion* region, int l, int cb, int ce)
{
  (void)region;
  (void)l;
  (void)cb;
  (void)ce;
  return H_MSG_OK;
}

static int Check(float const* rows, float const* cols, int count,
                 int const* expected, int expected_count)
{
  int* indices = NULL;
  int actual_count;
  int result;
  int i;

  actual_count = HtsEcc200Polygon(rows, cols, count, 1.0, &indices);
  result = actual_count == expected_count;

  for (i = 0; result && i < actual_count; i++)
    result = indices[i] == expected[i];
  if (!result)
  {
    fprintf(stderr, "polygon count=%d expected=%d\n", actual_count, expected_count);
    for (i = 0; i < actual_count; i++)
      fprintf(stderr, "%d%c", indices[i], i + 1 == actual_count ? '\n' : ',');
  }
  free(indices);
  return result;
}

static HtsEcc200Line Line(float r0, float c0, float r1, float c1, double length)
{
  HtsEcc200Line line = {{r0, c0, r1, c1}, {-1.0, 0.0},
                        {r0, c0, r1, c1}, length, 15.0, 0.00001};
  return line;
}

static int CheckRelation(HtsEcc200Line const* a, HtsEcc200Line const* b,
                         int expected, double expected_distance,
                         double expected_shift, double expected_endpoint)
{
  float distance = -123.0f;
  float shift = -123.0f;
  float endpoint = -123.0f;
  int relation = HtsEcc200CollinearRelation(a, b, 2.0f, &distance, &shift,
                                            &endpoint);
  int ok = relation == expected;

  if (ok && expected != 0)
  {
    double d = distance - expected_distance;
    double s = shift - expected_shift;
    double e = endpoint - expected_endpoint;
    ok = (d < 0.0 ? -d : d) < 0.00002 &&
         (s < 0.0 ? -s : s) < 0.00002 &&
         (e < 0.0 ? -e : e) < 0.00002;
  }
  if (!ok)
    fprintf(stderr, "relation=%d expected=%d distance=%.9g shift=%.9g endpoint=%.9g\n",
            relation, expected, distance, shift, endpoint);
  return ok;
}

static int CheckCost(HtsEcc200Line const* a, HtsEcc200Line const* b,
                     int relation, int swap, double expected)
{
  static double const weights[] = {0.25, 0.125, 5.597413152300258, 0.0625, 0.0};
  HtsEcc200Candidate candidate;
  int accepted = HtsEcc200CollinearCost(a, b, 2.0f, 0.9553365111351013f,
                                        1.0, weights, &candidate);
  double delta = candidate.cost - expected;
  int ok = accepted && candidate.relation == relation &&
           candidate.swap == swap && (delta < 0.0 ? -delta : delta) < 0.0000002;

  if (HtsEcc200CollinearCost(a, b, 2.0f, 0.9553365111351013f,
                             expected * 0.5, weights, &candidate) != 0)
    ok = 0;
  if (!ok)
    fprintf(stderr, "cost accepted=%d relation=%d swap=%d cost=%.12g expected=%.12g\n",
            accepted, candidate.relation, candidate.swap, candidate.cost, expected);
  return ok;
}

static int CheckRelations(void)
{
  HtsEcc200Line a = Line(0.0f, 0.0f, 0.0f, -10.0f, 10.0);
  HtsEcc200Line b = Line(0.0f, 1.0f, 0.0f, 10.0f, 10.0);
  static HtsEcc200Line const native_a4 = {
      {146.0f, 454.0f, 137.0f, 453.0f},
      {-0.07928287484322148, 0.9968521584250064},
      {145.9840836886297, 454.20012151899164, 136.96162235190675, 453.4825360005258},
      9.050952300668278, 15.0, 0.00001};
  static HtsEcc200Line const native_b4 = {
      {127.0f, 454.0f, 137.0f, 453.0f},
      {-0.13150269198011136, -0.9913158134530005},
      {127.0089799696152, 454.0676943243505, 136.96641108770655, 452.74679438563726},
      10.044660826510114, 15.0, 0.00001};
  static HtsEcc200Line const native_a3 = {
      {155.0f, 457.0f, 146.0f, 454.0f},
      {-0.3008533878155215, 0.9536704037768622},
      {154.9504827771263, 457.1569638629459, 145.90435271025999, 454.3031908335447},
      9.485593797438323, 15.0, 0.00001};
  static HtsEcc200Line const native_b3 = {
      {146.0f, 454.0f, 137.0f, 453.0f},
      {-0.07928287484322148, 0.9968521584250064},
      {145.9840836886297, 454.20012151899164, 136.96162235190675, 453.4825360005258},
      9.050952300668278, 15.0, 0.00001};
  static HtsEcc200Line const native_a2 = {
      {153.0f, 466.0f, 151.0f, 474.0f},
      {0.9961331506846629, 0.08785639479882307},
      {152.35778541554203, 465.94335831706945, 151.64221458445797, 474.05664168293055},
      8.14477799507495, 15.0, 0.00001};
  static HtsEcc200Line const native_b2 = {
      {152.0f, 459.0f, 153.0f, 466.0f},
      {0.9870874576374967, -0.1601822430069672},
      {152.12251482265543, 458.9801185812435, 153.2549703546891, 465.95862400742874},
      7.069794446469444, 14.139588892938889, 0.00001};
  int ok = CheckRelation(&a, &b, 1, 1.0, 0.0, 0.0);

  b = Line(0.0f, 10.0f, 0.0f, 1.0f, 10.0);
  ok = CheckRelation(&a, &b, 2, 1.0, 0.0, 0.0) && ok;
  b = Line(0.0f, -11.0f, 0.0f, -15.0f, 4.0);
  ok = CheckRelation(&a, &b, 3, 1.0, 0.0, 0.0) && ok;
  b = Line(0.0f, -15.0f, 0.0f, -11.0f, 4.0);
  ok = CheckRelation(&a, &b, 4, 1.0, 0.0, 0.0) && ok;
  b = Line(0.0f, -11.0f, 0.0f, -32.0f, 21.0);
  ok = CheckRelation(&a, &b, 0, 0.0, 0.0, 0.0) && ok;
  ok = CheckRelation(&native_a4, &native_b4, 4, 3.429656487696775e-7,
                     1.3723903894424438, 3.429656487696775e-7) && ok;
  ok = CheckRelation(&native_a3, &native_b3, 3, -1.6619559062291955e-9,
                     1.9078165292739868, 0.0) && ok;
  ok = CheckRelation(&native_a2, &native_b2, 2, 1.471160704109159e-14,
                     0.8950568437576294, 0.0) && ok;
  ok = CheckCost(&native_a4, &native_b4, 4, 0, 0.2959827780723572) && ok;
  ok = CheckCost(&native_b3, &native_a3, 3, 1, 0.3810940086841583) && ok;
  ok = CheckCost(&native_b2, &native_a2, 2, 1, 0.2842963635921478) && ok;
  return ok;
}

static int CheckFit(float const* rows, float const* cols, int count,
                    HtsEcc200Line const* expected)
{
  HtsEcc200Line line;
  int ok = HtsEcc200FitLine(rows, cols, count, 15.0, 2.0, 0.0, 0.0625, &line);
  int i;

  for (i = 0; ok && i < 4; i++)
    ok = line.raw[i] == expected->raw[i];
  for (i = 0; ok && i < 2; i++)
  {
    double delta = line.direction[i] - expected->direction[i];
    ok = (delta < 0.0 ? -delta : delta) < 0.000000001;
  }
  for (i = 0; ok && i < 4; i++)
  {
    double delta = line.projected[i] - expected->projected[i];
    ok = (delta < 0.0 ? -delta : delta) < 0.000000001;
  }
  if (ok)
  {
    double d0 = line.length - expected->length;
    double d1 = line.max_distance - expected->max_distance;
    double d2 = line.error - expected->error;
    ok = (d0 < 0.0 ? -d0 : d0) < 0.000000001 &&
         (d1 < 0.0 ? -d1 : d1) < 0.000000001 &&
         (d2 < 0.0 ? -d2 : d2) < 0.000000001;
  }
  if (!ok)
    fprintf(stderr, "fit direction=(%.12g,%.12g) length=%.12g maxdist=%.12g\n",
            line.direction[0], line.direction[1], line.length, line.max_distance);
  return ok;
}

static int CheckFits(void)
{
  static float const a4rows[] = {454, 454, 454, 454, 454, 454, 454, 454, 454, 453, 453};
  static float const a4cols[] = {146, 145, 144, 143, 142, 141, 140, 139, 138, 138, 137};
  static float const b4rows[] = {454, 454, 454, 454, 454, 453, 453, 453, 453, 453, 453, 453};
  static float const b4cols[] = {127, 128, 129, 130, 131, 131, 132, 133, 134, 135, 136, 137};
  static float const a2rows[] = {466, 466, 467, 468, 469, 470, 471, 472, 473, 474, 474};
  static float const a2cols[] = {153, 152, 152, 152, 152, 152, 152, 152, 152, 152, 151};
  static float const b2rows[] = {459, 460, 461, 461, 462, 463, 464, 465, 466};
  static float const b2cols[] = {152, 152, 152, 153, 153, 153, 153, 153, 153};
  static HtsEcc200Line const a4 = {
      {146.0f, 454.0f, 137.0f, 453.0f},
      {-0.07928287484322148, 0.9968521584250064},
      {145.9840836886297, 454.20012151899164, 136.96162235190675, 453.4825360005258},
      9.050952300668278, 15.0, 0.00001};
  static HtsEcc200Line const b4 = {
      {127.0f, 454.0f, 137.0f, 453.0f},
      {-0.13150269198011136, -0.9913158134530005},
      {127.0089799696152, 454.0676943243505, 136.96641108770655, 452.74679438563726},
      10.044660826510114, 15.0, 0.00001};
  static HtsEcc200Line const a2 = {
      {153.0f, 466.0f, 151.0f, 474.0f},
      {0.9961331506846629, 0.08785639479882307},
      {152.35778541554203, 465.94335831706945, 151.64221458445797, 474.05664168293055},
      8.14477799507495, 15.0, 0.00001};
  static HtsEcc200Line const b2 = {
      {152.0f, 459.0f, 153.0f, 466.0f},
      {0.9870874576374967, -0.1601822430069672},
      {152.12251482265543, 458.9801185812435, 153.2549703546891, 465.95862400742874},
      7.069794446469444, 14.139588892938889, 0.00001};
  static float const merged2rows[] = {459, 460, 461, 461, 462, 463, 464, 465, 466, 466, 467, 468, 469, 470, 471, 472, 473, 474, 474};
  static float const merged2cols[] = {152, 152, 152, 153, 153, 153, 153, 153, 153, 152, 152, 152, 152, 152, 152, 152, 152, 152, 151};
  static float const merged4rows[] = {454, 454, 454, 454, 454, 454, 454, 454, 454, 453, 453, 453, 453, 453, 453, 453, 453, 454, 454, 454, 454, 454};
  static float const merged4cols[] = {146, 145, 144, 143, 142, 141, 140, 139, 138, 138, 137, 136, 135, 134, 133, 132, 131, 131, 130, 129, 128, 127};
  static HtsEcc200Line const merged2 = {
      {152.0f, 459.0f, 151.0f, 474.0f},
      {0.9981273879397703, 0.06116957940456295},
      {152.72490611024054, 459.0444253933987, 151.80533890510927, 474.04935466424314},
      15.033080398501117, 15.0, 0.00001};
  static HtsEcc200Line const merged4 = {
      {146.0f, 454.0f, 127.0f, 454.0f},
      {-0.021015178738594913, 0.999779156745421},
      {146.00336433924343, 453.8399444376064, 127.01175545625432, 453.44074422172196},
      18.995803978162996, 15.0, 0.00001};
  static float const degenerate_rows[] = {3.0f, 3.0f};
  static float const degenerate_cols[] = {4.0f, 4.0f};
  HtsEcc200Line degenerate;
  int ok = CheckFit(a4rows, a4cols, 11, &a4);

  ok = CheckFit(b4rows, b4cols, 12, &b4) && ok;
  ok = CheckFit(a2rows, a2cols, 11, &a2) && ok;
  ok = CheckFit(b2rows, b2cols, 9, &b2) && ok;
  ok = CheckFit(merged2rows, merged2cols, 19, &merged2) && ok;
  ok = CheckFit(merged4rows, merged4cols, 22, &merged4) && ok;
  if (!HtsEcc200FitLine(degenerate_rows, degenerate_cols, 2,
                        15.0, 2.0, 0.0, 0.0625, &degenerate) ||
      degenerate.direction[0] != 0.0 || degenerate.direction[1] != 1.0 ||
      degenerate.length != 0.0 || degenerate.max_distance != 0.0 ||
      degenerate.error != 0.0)
    ok = 0;
  if (HtsEcc200FitLine(NULL, NULL, 0, 15.0, 2.0, 0.0, 0.0625, &degenerate) != 0)
    ok = 0;
  return ok;
}

static int CheckConcat(int relation, float const* ar, float const* ac, int an,
                       float const* br, float const* bc, int bn,
                       float const* expected_rows, float const* expected_cols,
                       int expected)
{
  float* rows = NULL;
  float* cols = NULL;
  int count = HtsEcc200ConcatPoints(ar, ac, an, br, bc, bn, relation,
                                    &rows, &cols);
  int ok = count == expected;
  int i;

  for (i = 0; ok && i < count; i++)
    ok = rows[i] == expected_rows[i] && cols[i] == expected_cols[i];
  if (!ok)
    fprintf(stderr, "concat relation=%d count=%d expected=%d\n",
            relation, count, expected);
  free(rows);
  free(cols);
  return ok;
}

static int CheckConcatenations(void)
{
  static float const ar[] = {0.0f, 1.0f};
  static float const ac[] = {2.0f, 3.0f};
  static float const br[] = {0.0f, 4.0f, 5.0f};
  static float const bc[] = {2.0f, 6.0f, 7.0f};
  static float const expected1r[] = {1.0f, 0.0f, 4.0f, 5.0f};
  static float const expected1c[] = {3.0f, 2.0f, 6.0f, 7.0f};
  static float const expected2r[] = {0.0f, 4.0f, 5.0f, 0.0f, 1.0f};
  static float const expected2c[] = {2.0f, 6.0f, 7.0f, 2.0f, 3.0f};
  static float const expected3r[] = {0.0f, 1.0f, 0.0f, 4.0f, 5.0f};
  static float const expected3c[] = {2.0f, 3.0f, 2.0f, 6.0f, 7.0f};
  static float const b4r[] = {4.0f, 5.0f, 1.0f};
  static float const b4c[] = {6.0f, 7.0f, 3.0f};
  static float const expected4r[] = {0.0f, 1.0f, 5.0f, 4.0f};
  static float const expected4c[] = {2.0f, 3.0f, 7.0f, 6.0f};
  static float const native2ar[] = {153, 152, 152, 152, 152, 152, 152, 152, 152, 152, 151};
  static float const native2ac[] = {466, 466, 467, 468, 469, 470, 471, 472, 473, 474, 474};
  static float const native2br[] = {152, 152, 152, 153, 153, 153, 153, 153, 153};
  static float const native2bc[] = {459, 460, 461, 461, 462, 463, 464, 465, 466};
  static float const native2r[] = {152, 152, 152, 153, 153, 153, 153, 153, 153, 152, 152, 152, 152, 152, 152, 152, 152, 152, 151};
  static float const native2c[] = {459, 460, 461, 461, 462, 463, 464, 465, 466, 466, 467, 468, 469, 470, 471, 472, 473, 474, 474};
  static float const native4ar[] = {146, 145, 144, 143, 142, 141, 140, 139, 138, 138, 137};
  static float const native4ac[] = {454, 454, 454, 454, 454, 454, 454, 454, 454, 453, 453};
  static float const native4br[] = {127, 128, 129, 130, 131, 131, 132, 133, 134, 135, 136, 137};
  static float const native4bc[] = {454, 454, 454, 454, 454, 453, 453, 453, 453, 453, 453, 453};
  static float const native4r[] = {146, 145, 144, 143, 142, 141, 140, 139, 138, 138, 137, 136, 135, 134, 133, 132, 131, 131, 130, 129, 128, 127};
  static float const native4c[] = {454, 454, 454, 454, 454, 454, 454, 454, 454, 453, 453, 453, 453, 453, 453, 453, 453, 454, 454, 454, 454, 454};
  float* rows = (float*)1;
  float* cols = (float*)1;
  int ok = CheckConcat(1, ar, ac, 2, br, bc, 3, expected1r, expected1c, 4);

  ok = CheckConcat(2, ar, ac, 2, br, bc, 3, expected2r, expected2c, 5) && ok;
  ok = CheckConcat(3, ar, ac, 2, br, bc, 3, expected3r, expected3c, 5) && ok;
  ok = CheckConcat(4, ar, ac, 2, b4r, b4c, 3, expected4r, expected4c, 4) && ok;
  ok = CheckConcat(2, native2ar, native2ac, 11, native2br, native2bc, 9,
                   native2r, native2c, 19) && ok;
  ok = CheckConcat(4, native4ar, native4ac, 11, native4br, native4bc, 12,
                   native4r, native4c, 22) && ok;
  if (HtsEcc200ConcatPoints(NULL, NULL, 0, NULL, NULL, 0, 1,
                            &rows, &cols) != 0 || rows != NULL || cols != NULL)
    ok = 0;
  if (HtsEcc200ConcatPoints(ar, ac, 2, br, bc, 3, 0, &rows, &cols) != -1 ||
      rows != NULL || cols != NULL)
    ok = 0;
  return ok;
}

int main(void)
{
  static float const rows[] = {
      457.3150634765625f,458.0f,459.0f,459.65216064453125f,460.0f,460.8888854980469f,461.0f,461.0294189453125f,
      462.0f,463.0f,464.0f,465.0f,466.0f,466.7894592285156f,466.4666748046875f,466.1612854003906f,
      466.0f,465.28570556640625f,465.0f,464.0f,463.0f,462.1555480957031f,462.0f,461.24658203125f,
      461.0f,460.5384521484375f,461.0f,461.7910461425781f,461.7323913574219f,461.79998779296875f,462.0f,463.0f,
      464.0f,465.0f,466.0f,466.1041564941406f,466.6666564941406f,466.1428527832031f,466.0f,465.4125061035156f,
      466.0f,466.5526428222656f,466.8052062988281f,467.0f,467.3999938964844f,467.0f,466.0f,465.0f,
      464.0f,463.0f,462.0f,461.0f,460.0f,459.5333251953125f,459.1844787597656f,459.20001220703125f,
      459.1549377441406f,459.0f,458.7924499511719f,458.75860595703125f,458.6400146484375f,458.4711608886719f,
      458.3543395996094f,458.3414611816406f,458.3008728027344f,458.5365905761719f,458.1224365234375f,458.0f,
      457.6666564941406f,457.4927673339844f,457.4142761230469f,457.3150634765625f
  };
  static float const cols[] = {
      132.0f,131.10714721679688f,131.26315307617188f,131.0f,130.7948760986328f,131.0f,131.025634765625f,131.0f,
      130.53521728515625f,130.5774688720703f,130.406982421875f,130.44827270507812f,130.33824157714844f,131.0f,132.0f,133.0f,
      133.6666717529297f,134.0f,134.07142639160156f,134.21212768554688f,134.09524536132812f,135.0f,135.20289611816406f,136.0f,
      136.75f,137.0f,137.10169982910156f,138.0f,139.0f,140.0f,140.75f,140.8000030517578f,
      140.38888549804688f,140.38888549804688f,140.5f,141.0f,142.0f,143.0f,143.0208282470703f,144.0f,
      144.52809143066406f,145.0f,146.0f,146.7142791748047f,147.0f,147.12765502929688f,147.6587371826172f,147.67999267578125f,
      147.67796325683594f,147.72381591796875f,148.0f,148.24444580078125f,148.4375f,148.0f,147.0f,146.0f,
      145.0f,144.5f,144.0f,143.0f,142.0f,141.0f,140.0f,139.0f,138.0f,137.0f,
      136.0f,135.76922607421875f,135.0f,134.0f,133.0f,132.0f
  };
  static int const expected[] = { 0, 13, 16, 20, 25, 30, 34, 37, 44, 53, 71 };
  static float const two_rows[] = { 1.0f, 2.0f };
  static float const two_cols[] = { 3.0f, 4.0f };
  static int const two_expected[] = { 0, 1 };
  int ok = Check(rows, cols, (int)(sizeof(rows) / sizeof(rows[0])),
                 expected, (int)(sizeof(expected) / sizeof(expected[0])));

  ok = Check(two_rows, two_cols, 2, two_expected, 2) && ok;
  ok = Check(two_rows, two_cols, 1, two_expected, 1) && ok;
  if (HtsEcc200Polygon(NULL, NULL, 0, 1.0, NULL) != 0)
    ok = 0;
  ok = CheckRelations() && ok;
  ok = CheckFits() && ok;
  ok = CheckUnionSequences() && ok;
  ok = CheckConcatenations() && ok;
  printf("ecc200_polygon_probe=%s\n", ok ? "PASS" : "FAIL");
  return ok ? 0 : 1;
}
