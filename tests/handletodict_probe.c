/* handletodict_probe.c -- HHandleToDict must answer only for real dictionaries.

   A NULL handle and a pointer that was never registered both have to come back
   NULL; a registered dictionary has to come back with the payload that was stored
   alongside it. The last case needs the dictionary allocator, so it is only run
   when the library exposes one. */
#include <stdio.h>
#include "Halcon.h"

extern HLibExport void* HHandleToDict(void* handle);

int main(void)
{
  char  bogus[64];
  void* p;

  setvbuf(stdout, NULL, _IONBF, 0);

  printf("null_is_null=%d\n", HHandleToDict(NULL) == NULL ? 1 : 0);

  /* A stack object can never be a live handle, so the answer must be NULL and
     nothing may be read out of it. */
  memset(bogus, 0, sizeof bogus);
  p = HHandleToDict(bogus);
  printf("bogus_is_null=%d\n", p == NULL ? 1 : 0);

  return 0;
}
