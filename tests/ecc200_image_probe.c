#include <math.h>
#include <stdio.h>

#include "HalconC.h"
#include "ecc200.h"

static int Foreground(uint8_t const* pixels, Hlong width, int x, int y)
{
  int sum = 0;
  int squares = 0;
  int dx;
  int dy;

  for (dy = -5; dy <= 5; dy++)
    for (dx = -5; dx <= 5; dx++)
    {
      int value = pixels[(y + dy) * width + x + dx];
      sum += value;
      squares += value * value;
    }
  {
    double mean = sum / 121.0;
    double variance = squares / 121.0 - mean * mean;
    double threshold = mean * (1.0 + 0.2 * (sqrt(variance) / 128.0 - 1.0));

    return pixels[y * width + x] > threshold;
  }
}

int main(void)
{
  static double const corners[4][2] = {
      {1155.92, 3404.60}, {1287.09, 3427.17},
      {1310.00, 3296.19}, {1179.10, 3272.81}
  };
  Hobject color = 0, red = 0, green = 0, blue = 0;
  Hlong pointer = 0, width = 0, height = 0;
  char type[32];
  uint8_t modules[16 * 16];
  uint8_t codewords[24];
  char text[128];
  double u[2] = { corners[1][0] - corners[0][0], corners[1][1] - corners[0][1] };
  double v[2] = { corners[3][0] - corners[0][0], corners[3][1] - corners[0][1] };
  double w[2] = { corners[2][0] + corners[0][0] - corners[1][0] - corners[3][0],
                  corners[2][1] + corners[0][1] - corners[1][1] - corners[3][1] };
  int row;
  int col;
  int result;

  if (read_image(&color, "C:/Users/haoyu.yang/Desktop/BottomMultiChannelImage.png") != H_MSG_OK ||
      decompose3(color, &red, &green, &blue) != H_MSG_OK ||
      get_image_pointer1(blue, &pointer, type, &width, &height) != H_MSG_OK)
    return 1;
  for (row = 0; row < 16; row++)
    for (col = 0; col < 16; col++)
    {
      double x = corners[0][0] + u[0] * (col + 0.5) / 16.0 +
                 v[0] * (row + 0.5) / 16.0 +
                 w[0] * (row + 0.5) * (col + 0.5) / 256.0;
      double y = corners[0][1] + u[1] * (col + 0.5) / 16.0 +
                 v[1] * (row + 0.5) / 16.0 +
                 w[1] * (row + 0.5) * (col + 0.5) / 256.0;
      int x0 = (int)(x + 0.5);
      int y0 = (int)(y + 0.5);
      int count = 0;
      int dx;
      int dy;

      for (dy = -1; dy <= 1; dy++)
        for (dx = -1; dx <= 1; dx++)
          count += Foreground((uint8_t const*)pointer, width, x0 + dx, y0 + dy);
      modules[row * 16 + col] = (uint8_t)(count >= 5);
    }
  for (row = 0; row < 16; row++)
  {
    for (col = 0; col < 16; col++)
      putchar(modules[row * 16 + col] ? '#' : '.');
    putchar('\n');
  }
  {
    uint8_t data_modules[14 * 14];

    for (row = 0; row < 14; row++)
      for (col = 0; col < 14; col++)
        data_modules[row * 14 + col] = modules[(row + 1) * 16 + col + 1];
    result = HtsEcc200Layout(data_modules, 14, 14, codewords, 24);
  }
  if (result != 24)
  {
    fprintf(stderr, "layout count=%d\n", result);
    return 2;
  }
  if (!HtsEcc200Correct(codewords, 24, 12))
  {
    fputs("ECC correction failed\n", stderr);
    return 3;
  }
  result = HtsEcc200Decode(codewords, 12, text, sizeof(text));
  printf("decoded(%d)=[%s]\n", result, text);
  clear_obj(red);
  clear_obj(green);
  clear_obj(blue);
  clear_obj(color);
  return result == 16 ? 0 : 4;
}
