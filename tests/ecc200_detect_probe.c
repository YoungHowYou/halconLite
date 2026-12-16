#include <stdio.h>
#include <stdlib.h>

#include "HalconC.h"
#include "ecc200.h"

int main(void)
{
  Hobject color = 0, red = 0, green = 0, blue = 0;
  Hlong pointer = 0, width = 0, height = 0;
  char type[32];
  HtsEcc200Symbol symbol;
  int i;
  int result;

  if (read_image(&color, "C:/Users/haoyu.yang/Desktop/BottomMultiChannelImage.png") != H_MSG_OK ||
      decompose3(color, &red, &green, &blue) != H_MSG_OK ||
      get_image_pointer1(blue, &pointer, type, &width, &height) != H_MSG_OK)
    return 1;
  result = HtsEcc200Detect((uint8_t const*)pointer + 3240 * width + 1120,
                           (int)width, 220, 1, &symbol);
  printf("detect=%d size=%d text=[%s]\n", result, symbol.size,
         symbol.text != NULL ? symbol.text : "");
  if (result)
    for (i = 0; i < 5; i++)
      printf("point %d row=%.6g col=%.6g\n", i, symbol.rows[i], symbol.cols[i]);
  free(symbol.text);
  clear_obj(red);
  clear_obj(green);
  clear_obj(blue);
  clear_obj(color);
  return result ? 0 : 2;
}
