#include <stdio.h>
#include <string.h>

#include "ecc200.h"

int main(void)
{
  static char const* rows[16] = {
      "#.#.#.#.###.#.#.", "#...#####.....##", "###.#.##..#.#.#.",
      "#...#...#.#.#.##", "#..####.....##..", "#.#..##..#..###",
      "##..#..#.##..#..", "#......#.#######", "####.##.#..#.#..",
      "##.#.#.......###", "##..#..####.....", "#.#.##.#.####.##",
      "####..##..#.....", "#.....###...#.#.", "###....#.#.#.#.#.",
      "################"
  };
  uint8_t rotated[14 * 14];
  uint8_t codewords[24];
  char text[128];
  int orientation;

  for (orientation = 0; orientation < 8; orientation++)
  {
    int r;
    int c;
    int result;

    for (r = 0; r < 14; r++)
      for (c = 0; c < 14; c++)
      {
        int sr = r + 1;
        int sc = c + 1;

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
        rotated[r * 14 + c] = (uint8_t)(rows[sr][sc] == '#');
      }
    if (HtsEcc200Layout(rotated, 14, 14, codewords, 24) != 24)
      return 1;
    printf("orientation=%d words=", orientation);
    for (r = 0; r < 24; r++)
      printf("%d,", codewords[r]);
    result = HtsEcc200Correct(codewords, 24, 12);
    printf(" rs=%d", result);
    if (result)
    {
      int length = HtsEcc200Decode(codewords, 12, text, sizeof(text));
      printf(" decoded(%d)=[%s]", length, text);
    }
    putchar('\n');
  }
  return 0;
}
