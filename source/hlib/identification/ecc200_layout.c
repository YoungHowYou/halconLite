#include <stdlib.h>

#include "ecc200.h"

static void HtsEcc200Module(int row, int col, int pos, int bit, int rows,
                            int cols, short* positions, unsigned char* bits)
{
  if (row < 0)
  {
    row += rows;
    col += 4 - ((rows + 4) % 8);
  }
  if (col < 0)
  {
    col += cols;
    row += 4 - ((cols + 4) % 8);
  }
  positions[row * cols + col] = (short)pos;
  bits[row * cols + col] = (unsigned char)(bit - 1);
}

static void HtsEcc200Utah(int row, int col, int pos, int rows, int cols,
                          short* positions, unsigned char* bits)
{
  HtsEcc200Module(row - 2, col - 2, pos, 1, rows, cols, positions, bits);
  HtsEcc200Module(row - 2, col - 1, pos, 2, rows, cols, positions, bits);
  HtsEcc200Module(row - 1, col - 2, pos, 3, rows, cols, positions, bits);
  HtsEcc200Module(row - 1, col - 1, pos, 4, rows, cols, positions, bits);
  HtsEcc200Module(row - 1, col, pos, 5, rows, cols, positions, bits);
  HtsEcc200Module(row, col - 2, pos, 6, rows, cols, positions, bits);
  HtsEcc200Module(row, col - 1, pos, 7, rows, cols, positions, bits);
  HtsEcc200Module(row, col, pos, 8, rows, cols, positions, bits);
}

static int HtsEcc200LayoutPositions(int rows, int cols, short* positions,
                                    unsigned char* bits)
{
  int row = 4;
  int col = 0;
  int pos = 0;
  int i;

  for (i = 0; i < rows * cols; i++)
    positions[i] = -1;
  do
  {
    if (row == rows && col == 0)
    {
      HtsEcc200Module(rows - 1, 0, pos, 1, rows, cols, positions, bits);
      HtsEcc200Module(rows - 1, 1, pos, 2, rows, cols, positions, bits);
      HtsEcc200Module(rows - 1, 2, pos, 3, rows, cols, positions, bits);
      HtsEcc200Module(0, cols - 2, pos, 4, rows, cols, positions, bits);
      HtsEcc200Module(0, cols - 1, pos, 5, rows, cols, positions, bits);
      HtsEcc200Module(1, cols - 1, pos, 6, rows, cols, positions, bits);
      HtsEcc200Module(2, cols - 1, pos, 7, rows, cols, positions, bits);
      HtsEcc200Module(3, cols - 1, pos, 8, rows, cols, positions, bits);
      pos++;
    }
    if (row == rows - 2 && col == 0 && cols % 4 != 0)
    {
      HtsEcc200Module(rows - 3, 0, pos, 1, rows, cols, positions, bits);
      HtsEcc200Module(rows - 2, 0, pos, 2, rows, cols, positions, bits);
      HtsEcc200Module(rows - 1, 0, pos, 3, rows, cols, positions, bits);
      HtsEcc200Module(0, cols - 4, pos, 4, rows, cols, positions, bits);
      HtsEcc200Module(0, cols - 3, pos, 5, rows, cols, positions, bits);
      HtsEcc200Module(0, cols - 2, pos, 6, rows, cols, positions, bits);
      HtsEcc200Module(0, cols - 1, pos, 7, rows, cols, positions, bits);
      HtsEcc200Module(1, cols - 1, pos, 8, rows, cols, positions, bits);
      pos++;
    }
    if (row == rows - 2 && col == 0 && cols % 8 == 4)
    {
      HtsEcc200Module(rows - 3, 0, pos, 1, rows, cols, positions, bits);
      HtsEcc200Module(rows - 2, 0, pos, 2, rows, cols, positions, bits);
      HtsEcc200Module(rows - 1, 0, pos, 3, rows, cols, positions, bits);
      HtsEcc200Module(0, cols - 2, pos, 4, rows, cols, positions, bits);
      HtsEcc200Module(0, cols - 1, pos, 5, rows, cols, positions, bits);
      HtsEcc200Module(1, cols - 1, pos, 6, rows, cols, positions, bits);
      HtsEcc200Module(2, cols - 1, pos, 7, rows, cols, positions, bits);
      HtsEcc200Module(3, cols - 1, pos, 8, rows, cols, positions, bits);
      pos++;
    }
    if (row == rows + 4 && col == 2 && cols % 8 == 0)
    {
      HtsEcc200Module(rows - 1, 0, pos, 1, rows, cols, positions, bits);
      HtsEcc200Module(rows - 1, cols - 1, pos, 2, rows, cols, positions, bits);
      HtsEcc200Module(0, cols - 3, pos, 3, rows, cols, positions, bits);
      HtsEcc200Module(0, cols - 2, pos, 4, rows, cols, positions, bits);
      HtsEcc200Module(0, cols - 1, pos, 5, rows, cols, positions, bits);
      HtsEcc200Module(1, cols - 3, pos, 6, rows, cols, positions, bits);
      HtsEcc200Module(1, cols - 2, pos, 7, rows, cols, positions, bits);
      HtsEcc200Module(1, cols - 1, pos, 8, rows, cols, positions, bits);
      pos++;
    }
    do
    {
      if (row < rows && col >= 0 && positions[row * cols + col] < 0)
        HtsEcc200Utah(row, col, pos++, rows, cols, positions, bits);
      row -= 2;
      col += 2;
    } while (row >= 0 && col < cols);
    row++;
    col += 3;
    do
    {
      if (row >= 0 && col < cols && positions[row * cols + col] < 0)
        HtsEcc200Utah(row, col, pos++, rows, cols, positions, bits);
      row += 2;
      col -= 2;
    } while (row < rows && col >= 0);
    row += 3;
    col++;
  } while (row < rows || col < cols);
  return pos;
}

int HtsEcc200EncodeLayout(uint8_t const* codewords, int count, int rows,
                          int cols, uint8_t* modules)
{
  short* positions;
  unsigned char* bits;
  int result;
  int i;

  if (codewords == NULL || modules == NULL || rows < 8 || cols < 8 ||
      count < 1 || rows > 200 || cols > 200)
    return 0;
  positions = (short*)malloc((size_t)rows * (size_t)cols * sizeof(short));
  bits = (unsigned char*)malloc((size_t)rows * (size_t)cols);
  if (positions == NULL || bits == NULL)
  {
    free(positions);
    free(bits);
    return 0;
  }
  result = HtsEcc200LayoutPositions(rows, cols, positions, bits);
  if (result != count)
  {
    free(positions);
    free(bits);
    return 0;
  }
  for (i = 0; i < rows * cols; i++)
  {
    int pos = positions[i];
    int bit = bits[i];

    modules[i] = pos >= 0 && pos < count
                     ? (uint8_t)((codewords[pos] >> (7 - bit)) & 1)
                     : (uint8_t)(i == rows * cols - 1 || i == rows * cols - cols - 2);
  }
  free(positions);
  free(bits);
  return 1;
}

int HtsEcc200Layout(uint8_t const* modules, int rows, int cols, uint8_t* out,
                    int capacity)
{
  short* positions;
  unsigned char* bits;
  int count;
  int i;

  if (modules == NULL || out == NULL || rows < 8 || cols < 8 || capacity < 1 ||
      rows > 200 || cols > 200)
    return -1;
  positions = (short*)malloc((size_t)rows * (size_t)cols * sizeof(short));
  bits = (unsigned char*)malloc((size_t)rows * (size_t)cols);
  if (positions == NULL || bits == NULL)
  {
    free(positions);
    free(bits);
    return -1;
  }
  count = HtsEcc200LayoutPositions(rows, cols, positions, bits);
  if (count > capacity)
  {
    free(positions);
    free(bits);
    return -1;
  }
  for (i = 0; i < count; i++)
    out[i] = 0;
  for (i = 0; i < rows * cols; i++)
  {
    int pos = positions[i];
    int bit = bits[i];

    if (pos >= 0 && pos < count)
      out[pos] |= (uint8_t)((modules[i] & 1) << (7 - bit));
  }
  free(positions);
  free(bits);
  return count;
}
