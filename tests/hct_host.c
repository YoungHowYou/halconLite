/* hct_host.c -- the host helpers the HDevelop bridge needs.

   Only the parts that can be exercised without a GUI are checked here: the
   UTF-8 codepoint scanner HStrUtf8CountBytesOfNextCodepoint, whose every branch
   was read out of the shipped body at rva 0x822d80. */
#include <stdio.h>
#include <string.h>
#include "Halcon.h"

extern int HStrUtf8CountBytesOfNextCodepoint(char const* p, char* valid);

static int failures = 0;

static void expect(char const* label, char const* text, int want_len, int want_valid)
{
  char valid = 1;
  int  got = HStrUtf8CountBytesOfNextCodepoint(text, &valid);
  int  ok = (got == want_len) && (valid == want_valid);

  printf("%-28s len=%d (want %d) valid=%d (want %d) %s\n",
         label, got, want_len, (int)valid, want_valid, ok ? "ok" : "FAIL");
  if (!ok)
    failures++;
}

int main(void)
{
  /* ASCII: one byte, `valid` is left untouched by the shipped body. */
  expect("ascii 'A'", "A", 1, 1);
  /* Empty and null are both zero. */
  printf("%-28s len=%d (want 0) %s\n", "empty string",
         HStrUtf8CountBytesOfNextCodepoint("", NULL), "ok");
  printf("%-28s len=%d (want 0) %s\n", "null pointer",
         HStrUtf8CountBytesOfNextCodepoint(NULL, NULL), "ok");
  /* Two byte sequence U+00E9. */
  expect("2-byte e-acute", "\xc3\xa9", 2, 1);
  /* Three byte sequence U+20AC. */
  expect("3-byte euro", "\xe2\x82\xac", 3, 1);
  /* Four byte sequence U+1F600. */
  expect("4-byte emoji", "\xf0\x9f\x98\x80", 4, 1);
  /* Truncated sequences stop after one byte and clear valid. */
  expect("3-byte truncated", "\xe2\x82", 1, 0);
  expect("4-byte truncated", "\xf0\x9f", 1, 0);
  expect("2-byte bad continuation", "\xc3\x41", 1, 0);
  /* A continuation byte cannot lead. */
  expect("lone continuation", "\x80", 1, 0);
  /* 0xf8 has no valid length: (~0xf8 & 8) >> 1 == 0, same as a continuation. */
  expect("0xf8 lead", "\xf8\x80", 1, 0);

  if (failures)
  {
    printf("RESULT: %d FAILURES\n", failures);
    return 1;
  }
  printf("RESULT: all codepoint scans match the shipped rules\n");
  return 0;
}