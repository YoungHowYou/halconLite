#include <stdio.h>
#include <string.h>

#include "ecc200.h"

static int Check(uint8_t const* data, int count, char const* expected,
                 char const* name)
{
  char text[256];
  int length = HtsEcc200Decode(data, count, text, sizeof(text));

  if (length != (int)strlen(expected) || memcmp(text, expected, (size_t)length) != 0)
  {
    fprintf(stderr, "%s failed: length=%d text=[%s] expected=[%s]\n",
            name, length, text, expected);
    return 0;
  }
  return 1;
}

int main(void)
{
  static char const message[] = "3N6QG2BJ6M3535RC";
  static char const basic[] = "*** 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
  static uint8_t const ascii[] = { 66, 135, 66, 129 };
  static uint8_t const base256[] = { 231, 45, 65 };
  static uint8_t const macro[] = { 236, 129 };
  static char const macro_text[] = "[)>\x1e" "05\x1d\x1e\x04";
  uint8_t c40[16];
  int count = 0;
  int i;
  char base_expected[] = { (char)(unsigned char)128, 0 };

  c40[count++] = 230;
  for (i = 0; i < 15; i += 3)
  {
    int value = 1600 * (int)(strchr(basic, message[i]) - basic) +
                40 * (int)(strchr(basic, message[i + 1]) - basic) +
                (int)(strchr(basic, message[i + 2]) - basic) + 1;

    c40[count++] = (uint8_t)(value >> 8);
    c40[count++] = (uint8_t)value;
  }
  c40[count++] = 254;
  c40[count++] = (uint8_t)('C' + 1);
  c40[count++] = 129;
  if (!Check(ascii, 4, "A05A", "ASCII") ||
      !Check(c40, count, message, "C40") ||
      !Check(base256, 3, base_expected, "Base256") ||
      !Check(macro, 2, macro_text, "Macro"))
    return 1;
  puts("ECC200 decode probes passed");
  return 0;
}
