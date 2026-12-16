#include <stdio.h>
#include <string.h>

#include "ecc200.h"

static int Mul(int a, int b)
{
  int result = 0;

  while (b != 0)
  {
    if (b & 1)
      result ^= a;
    a <<= 1;
    if (a & 0x100)
      a ^= 0x12d;
    b >>= 1;
  }
  return result;
}

static int Power(int degree)
{
  int value = 1;
  int i;

  for (i = 0; i < degree; i++)
    value = Mul(value, 2);
  return value;
}

static int Encode(uint8_t const* data, int data_count, int ec, uint8_t* out)
{
  int generator[64] = { 1 };
  int degree = 0;
  uint8_t work[256] = { 0 };
  int i;
  int j;

  for (i = 1; i <= ec; i++)
  {
    int root = Power(i);

    for (j = degree + 1; j >= 0; j--)
      generator[j] ^= Mul(j > 0 ? generator[j - 1] : 0, root);
    degree++;
  }
  memcpy(work, data, (size_t)data_count);
  for (i = 0; i < data_count; i++)
  {
    int coefficient = work[i];

    if (coefficient == 0)
      continue;
    for (j = 0; j <= degree; j++)
      work[i + j] ^= (uint8_t)Mul(generator[j], coefficient);
  }
  memcpy(out, data, (size_t)data_count);
  memcpy(out + data_count, work + data_count, (size_t)ec);
  return HtsEcc200Correct(out, data_count + ec, ec);
}

static int Check16(void)
{
  uint8_t const expected[24] = {
      230, 48, 3, 190, 167, 97, 99, 163, 162, 45, 72, 254,
      230, 7, 194, 196, 47, 182, 221, 109, 29, 220, 109, 191
  };
  uint8_t words[24];

  memcpy(words, expected, sizeof(words));
  if (!HtsEcc200Correct(words, 24, 12))
    return 0;
  words[1] ^= 0x45;
  words[5] ^= 0x83;
  words[9] ^= 0x27;
  words[13] ^= 0x91;
  words[20] ^= 0x36;
  if (!HtsEcc200Correct(words, 24, 12) ||
      memcmp(words, expected, sizeof(words)) != 0)
    return 0;
  {
    uint8_t modules[14 * 14];
    uint8_t decoded[24];

    return HtsEcc200EncodeLayout(words, 24, 14, 14, modules) &&
           HtsEcc200Layout(modules, 14, 14, decoded, 24) == 24 &&
           memcmp(words, decoded, sizeof(words)) == 0;
  }
}

int main(void)
{
  static char const message[] = "3N6QG2BJ6M3535RC";
  static char const basic[] = "*** 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
  uint8_t data[62] = { 0 };
  uint8_t codewords[98];
  uint8_t original[98];
  uint8_t modules[28 * 28];
  uint8_t decoded[98];
  char text[128];
  int count = 0;
  int i;

  data[count++] = 230;
  for (i = 0; i < 15; i += 3)
  {
    int value = 1600 * (int)(strchr(basic, message[i]) - basic) +
                40 * (int)(strchr(basic, message[i + 1]) - basic) +
                (int)(strchr(basic, message[i + 2]) - basic) + 1;

    data[count++] = (uint8_t)(value >> 8);
    data[count++] = (uint8_t)value;
  }
  data[count++] = 254;
  data[count++] = (uint8_t)('C' + 1);
  data[count++] = 129;
  for (i = count + 1; i <= 62; i++)
  {
    int pad = 129 + (149 * i) % 253 + 1;

    data[i - 1] = (uint8_t)(pad <= 254 ? pad : pad - 254);
  }
  if (!Encode(data, 62, 36, codewords))
  {
    fputs("RS parity generation failed\n", stderr);
    return 1;
  }
  memcpy(original, codewords, sizeof(codewords));
  codewords[3] ^= 0x55;
  codewords[20] ^= 0x91;
  codewords[61] ^= 0x33;
  codewords[62] ^= 0x27;
  codewords[90] ^= 0xef;
  if (!HtsEcc200Correct(codewords, 98, 36) ||
      memcmp(codewords, original, sizeof(codewords)) != 0)
  {
    fputs("RS error correction failed\n", stderr);
    return 1;
  }
  if (!HtsEcc200EncodeLayout(codewords, 98, 28, 28, modules) ||
      HtsEcc200Layout(modules, 28, 28, decoded, 98) != 98 ||
      memcmp(decoded, codewords, sizeof(codewords)) != 0)
  {
    fputs("ECC200 placement round trip failed\n", stderr);
    return 1;
  }
  if (HtsEcc200Decode(decoded, 62, text, sizeof(text)) != 16 ||
      strcmp(text, message) != 0)
  {
    fprintf(stderr, "Full pipeline failed: [%s]\n", text);
    return 1;
  }
  if (!Check16())
  {
    fputs("16x16 RS probe failed\n", stderr);
    return 1;
  }
  puts("ECC200 layout and 5-error RS probes passed");
  return 0;
}
