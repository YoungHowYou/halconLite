/* matrixhandle_probe.c -- HCheckMatrixHandle rejects everything that is not a
   matrix handle.

   This tree has no matrix handle kind, so the interesting cases are the ones that
   must answer zero: a null pointer, a zeroed structure, and an object whose first
   word is not the matrix class descriptor. */
#include <stdio.h>
#include <string.h>
#include "Halcon.h"

extern HLibExport int32_t HCheckMatrixHandle(Hproc_handle proc, void** handle);

int main(void)
{
  void* words[4];

  setvbuf(stdout, NULL, _IONBF, 0);

  printf("null=%d\n", (int)HCheckMatrixHandle(NULL, NULL));

  memset(words, 0, sizeof words);
  printf("zeroed=%d\n", (int)HCheckMatrixHandle(NULL, words));

  words[0] = words;   /* first word points at itself, payload still null */
  printf("self_ref=%d\n", (int)HCheckMatrixHandle(NULL, words));

  words[1] = words;   /* payload non-null, first word not the class marker */
  printf("payload_only=%d\n", (int)HCheckMatrixHandle(NULL, words));

  return 0;
}
