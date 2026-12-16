#include "ecc200.h"

static int HtsEcc200Put(char* text, size_t capacity, int* length, int value)
{
  if ((size_t)*length + 1 >= capacity)
    return 0;
  text[*length] = (char)value;
  *length += 1;
  text[*length] = '\0';
  return 1;
}

static void HtsEcc200Triple(int a, int b, int values[3])
{
  int value = a * 256 + b - 1;

  values[0] = value / 1600;
  value -= values[0] * 1600;
  values[1] = value / 40;
  values[2] = value - values[1] * 40;
}

static int HtsEcc200C40(uint8_t const* data, int count, int* position,
                        int text_mode, char* text, size_t capacity, int* length)
{
  static char const basic_c40[] =
      "*** 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
  static char const basic_text[] =
      "*** 0123456789abcdefghijklmnopqrstuvwxyz";
  static char const shift2[] = "!\"#$%&'()*+,-./:;<=>?@[\\]^_";
  static char const shift3_text[] =
      "`ABCDEFGHIJKLMNOPQRSTUVWXYZ{|}~\x7f";
  int shift = 0;
  int upper = 0;

  while (*position < count)
  {
    int values[3];
    int first;
    int i;

    if (count - *position == 1)
      return 1;
    first = data[(*position)++];
    if (first == 254)
      return 1;
    if (*position >= count)
      return 0;
    HtsEcc200Triple(first, data[(*position)++], values);
    for (i = 0; i < 3; i++)
    {
      int value = values[i];
      int out;

      if (shift == 0)
      {
        char const* basic = text_mode ? basic_text : basic_c40;

        if (value < 3)
        {
          shift = value + 1;
          continue;
        }
        if (value >= 40)
          return 0;
        out = (unsigned char)basic[value];
      }
      else if (shift == 1)
      {
        out = value;
      }
      else if (shift == 2)
      {
        if (value < 27)
          out = (unsigned char)shift2[value];
        else if (value == 27)
          out = 29;
        else if (value == 30)
        {
          upper = 1;
          shift = 0;
          continue;
        }
        else
          return 0;
      }
      else
      {
        if (text_mode)
        {
          if (value >= 32)
            return 0;
          out = (unsigned char)shift3_text[value];
        }
        else
          out = value + 96;
      }
      if (upper)
      {
        out += shift == 3 && !text_mode ? 224 : 128;
        upper = 0;
      }
      if (!HtsEcc200Put(text, capacity, length, out))
        return 0;
      shift = 0;
    }
  }
  return 1;
}

static int HtsEcc200X12(uint8_t const* data, int count, int* position,
                        char* text, size_t capacity, int* length)
{
  while (*position < count)
  {
    int values[3];
    int first;
    int i;

    if (count - *position == 1)
      return 1;
    first = data[(*position)++];
    if (first == 254)
      return 1;
    if (*position >= count)
      return 0;
    HtsEcc200Triple(first, data[(*position)++], values);
    for (i = 0; i < 3; i++)
    {
      int value = values[i];
      int out;

      if (value == 0)
        out = '\r';
      else if (value == 1)
        out = '*';
      else if (value == 2)
        out = '>';
      else if (value == 3)
        out = ' ';
      else if (value < 14)
        out = value + 44;
      else if (value < 40)
        out = value + 51;
      else
        return 0;
      if (!HtsEcc200Put(text, capacity, length, out))
        return 0;
    }
  }
  return 1;
}

static int HtsEcc200Bits(uint8_t const* data, int count, int* bitpos, int width)
{
  int value = 0;
  int i;

  if (*bitpos < 0 || width < 0 || *bitpos + width > count * 8)
    return -1;
  for (i = 0; i < width; i++)
  {
    int pos = *bitpos + i;
    value = (value << 1) | ((data[pos / 8] >> (7 - pos % 8)) & 1);
  }
  *bitpos += width;
  return value;
}

static int HtsEcc200Edifact(uint8_t const* data, int count, int* position,
                            char* text, size_t capacity, int* length)
{
  int bitpos = *position * 8;

  while (count * 8 - bitpos > 16)
  {
    int i;
    for (i = 0; i < 4; i++)
    {
      int value = HtsEcc200Bits(data, count, &bitpos, 6);

      if (value < 0)
        return 0;
      if (value == 31)
      {
        bitpos = (bitpos + 7) & ~7;
        *position = bitpos / 8;
        return 1;
      }
      if ((value & 32) == 0)
        value |= 64;
      if (!HtsEcc200Put(text, capacity, length, value))
        return 0;
    }
  }
  *position = (bitpos + 7) / 8;
  return 1;
}

static int HtsEcc200Unrandomize(int value, int position)
{
  int random = (149 * position) % 255 + 1;

  value -= random;
  return value < 0 ? value + 256 : value;
}

int HtsEcc200Decode(uint8_t const* codewords, int count, char* text,
                    size_t capacity)
{
  enum { ASCII, C40, TEXT, X12, EDIFACT, BASE256, PAD, ECI } mode = ASCII;
  int position = 0;
  int length = 0;
  int upper = 0;
  int macro_trailer = 0;

  if (codewords == NULL || text == NULL || count < 1 || capacity < 1)
    return -1;
  text[0] = '\0';
  while (position < count && mode != PAD)
  {
    if (mode == C40 || mode == TEXT)
    {
      if (!HtsEcc200C40(codewords, count, &position, mode == TEXT, text,
                        capacity, &length))
        return -1;
      mode = ASCII;
      continue;
    }
    if (mode == X12)
    {
      if (!HtsEcc200X12(codewords, count, &position, text, capacity, &length))
        return -1;
      mode = ASCII;
      continue;
    }
    if (mode == EDIFACT)
    {
      if (!HtsEcc200Edifact(codewords, count, &position, text, capacity,
                            &length))
        return -1;
      mode = ASCII;
      continue;
    }
    if (mode == BASE256)
    {
      int code_position = position + 1;
      int size;
      int i;

      if (position >= count)
        return -1;
      size = HtsEcc200Unrandomize(codewords[position++], code_position++);
      if (size == 0)
        size = count - position;
      else if (size >= 250)
      {
        if (position >= count)
          return -1;
        size = 250 * (size - 249) +
               HtsEcc200Unrandomize(codewords[position++], code_position++);
      }
      if (size < 0 || position + size > count)
        return -1;
      for (i = 0; i < size; i++)
        if (!HtsEcc200Put(text, capacity, &length,
                          HtsEcc200Unrandomize(codewords[position++],
                                               code_position++)))
          return -1;
      mode = ASCII;
      continue;
    }
    if (mode == ECI)
    {
      if (codewords[position++] > 127)
        return -1;
      mode = ASCII;
      continue;
    }
    {
      int value = codewords[position++];

      if (value >= 1 && value <= 128)
      {
        if (!HtsEcc200Put(text, capacity, &length,
                          value - 1 + (upper ? 128 : 0)))
          return -1;
      }
      else if (value == 129)
        mode = PAD;
      else if (value >= 130 && value <= 229)
      {
        int number = value - 130;

        if (number < 10 && !HtsEcc200Put(text, capacity, &length, '0'))
          return -1;
        if (number >= 10 && !HtsEcc200Put(text, capacity, &length, '0' + number / 10))
          return -1;
        if (!HtsEcc200Put(text, capacity, &length, '0' + number % 10))
          return -1;
      }
      else if (value == 230)
        mode = C40;
      else if (value == 231)
        mode = BASE256;
      else if (value == 232)
      {
        if (!HtsEcc200Put(text, capacity, &length, 29))
          return -1;
      }
      else if (value == 233 || value == 234)
        ;
      else if (value == 235)
        upper = 1;
      else if (value == 236 || value == 237)
      {
        int const macro[] = { '[', ')', '>', 30, '0', value == 237 ? '6' : '5', 29 };
        int i;

        for (i = 0; i < 7; i++)
          if (!HtsEcc200Put(text, capacity, &length, macro[i]))
            return -1;
        macro_trailer = 1;
      }
      else if (value == 238)
        mode = X12;
      else if (value == 239)
        mode = TEXT;
      else if (value == 240)
        mode = EDIFACT;
      else if (value == 241)
        mode = ECI;
      else if (value != 254 || position != count)
        return -1;
    }
  }
  if (macro_trailer &&
      (!HtsEcc200Put(text, capacity, &length, 30) ||
       !HtsEcc200Put(text, capacity, &length, 4)))
    return -1;
  return length;
}
