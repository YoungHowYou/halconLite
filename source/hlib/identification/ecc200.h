#ifndef HALCONLITE_ECC200_H
#define HALCONLITE_ECC200_H

#include <stddef.h>
#include <stdint.h>

int HtsEcc200Decode(uint8_t const* codewords, int count, char* text,
                    size_t capacity);
int HtsEcc200EncodeLayout(uint8_t const* codewords, int count, int rows,
                          int cols, uint8_t* modules);
int HtsEcc200Layout(uint8_t const* modules, int rows, int cols, uint8_t* out,
                    int capacity);
int HtsEcc200Correct(uint8_t* codewords, int count, int ec);

typedef struct
{
  char* text;
  int size;
  double rows[5];
  double cols[5];
  int orientation;
  double grid_rows[4];
  double grid_cols[4];
} HtsEcc200Symbol;

int HtsEcc200Detect(uint8_t const* pixels, int width, int height,
                    int recognition, HtsEcc200Symbol* symbol);
int HtsEcc200DetectEx(uint8_t const* pixels, int width, int height,
                      int recognition, int allow_fallback, HtsEcc200Symbol* symbol);
int HtsEcc200Polygon(float const* rows, float const* cols, int count,
                     double alpha, int** indices);

typedef struct
{
  float raw[4];
  double direction[2];
  double projected[4];
  double length;
  double max_distance;
  double error;
} HtsEcc200Line;

int HtsEcc200FitLine(float const* rows, float const* cols, int count,
                     double max_distance_abs, double max_distance_rel,
                     double max_regression_error, double link_weight,
                     HtsEcc200Line* line);
int HtsEcc200CollinearRelation(HtsEcc200Line const* a, HtsEcc200Line const* b,
                               float max_shift, float* distance, float* shift,
                               float* endpoint_distance);
typedef struct
{
  double cost;
  float distance;
  float shift;
  float endpoint;
  float gap;
  int relation;
  int swap;
} HtsEcc200Candidate;

int HtsEcc200CollinearCost(HtsEcc200Line const* a, HtsEcc200Line const* b,
                           float max_shift, float min_cos, double max_costs,
                           double const weights[5], HtsEcc200Candidate* candidate);
int HtsEcc200ConcatPoints(float const* arows, float const* acols, int an,
                          float const* brows, float const* bcols, int bn,
                          int relation, float** rows, float** cols);

typedef struct
{
  float* rows;
  float* cols;
  int count;
  HtsEcc200Line line;
} HtsEcc200Contour;

int HtsEcc200UnionCollinear(HtsEcc200Contour* contours, int count,
                            double max_distance_abs, double max_distance_rel,
                            double max_shift, double max_angle,
                            double max_regression_error);
int HtsEcc200UnionFirstPass(HtsEcc200Contour* contours, int count);

#endif
