/* tuple_smoke.c -- L3 behaviour check for the Htuple C layer.
 *
 * Exercises the layer the way an application does: through the published
 * HALCON/C macros (the checked M* front end) and the Hctuple layout in
 * include/HBase.h. Build and run with:
 *
 *   cl /nologo /W4 /I include tests\tuple_smoke.c ^
 *      /link out\lib\Release\halconc.lib
 *
 * The resulting exe needs halconc.dll (and the halcon.dll it links against)
 * next to it.
 */

#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <string.h>

#include "HalconC.h"

static int failures = 0;

#define CHECK(cond)                                                           \
  do                                                                          \
  {                                                                           \
    if (!(cond))                                                              \
    {                                                                         \
      printf("FAIL line %d: %s\n", __LINE__, #cond);                          \
      failures++;                                                             \
    }                                                                         \
  } while (0)

int main(void)
{
  Htuple t;
  Htuple u;
  char   buf[32];

  /* scalar fast path */
  create_tuple_i(&t, 42);
  CHECK(length_tuple(t) == 1);
  CHECK(get_i(t, 0) == 42);
  destroy_tuple(t);

  create_tuple_d(&t, 2.5);
  CHECK(get_i(t, 0) == 3); /* round half away from zero */
  CHECK(get_d(t, 0) == 2.5);
  destroy_tuple(t);

  create_tuple_s(&t, "abc");
  CHECK(strcmp(get_s(t, 0), "abc") == 0);
  /* get_i on a string tuple is a fatal error in the checked M* path, so the
     unchecked F* entry point is used to probe the converter instead. */
  CHECK(F_get_i(&t, 0) == 0);
  destroy_tuple(t);

  /* empty tuple */
  create_tuple(&t, 0);
  CHECK(length_tuple(t) == 0);
  destroy_tuple(t);

  /* per-element typing with automatic growth */
  create_tuple(&t, 3);
  set_i(t, 7, 0);
  set_d(t, 2.5, 1);
  set_s(t, "abc", 2);
  CHECK(length_tuple(t) == 3);
  CHECK(get_i(t, 0) == 7);
  CHECK(get_d(t, 1) == 2.5);
  CHECK(strcmp(get_s(t, 2), "abc") == 0);
  CHECK(get_type(t, 1) == DOUBLE_PAR);
  CHECK(get_type(t, 2) == STRING_PAR);
  set_i(t, 9, 5); /* implicit resize to 6 */
  CHECK(length_tuple(t) == 6);
  CHECK(get_i(t, 5) == 9);
  destroy_tuple(t);

  /* homogeneous array stays homogeneous and keeps its values */
  create_tuple_type(&t, 3, LONG_PAR);
  set_i(t, 11, 0);
  set_i(t, 12, 1);
  set_i(t, 13, 2);
  resize_tuple(&t, 5);
  CHECK(length_tuple(t) == 5);
  CHECK(get_i(t, 0) == 11 && get_i(t, 2) == 13);
  CHECK(get_type(t, 0) == LONG_PAR);
  destroy_tuple(t);

  /* copy shares storage until one side writes (copy on write) */
  create_tuple(&t, 3);
  set_i(t, 1, 0);
  set_i(t, 2, 1);
  set_i(t, 3, 2);
  copy_tuple(t, &u);
  CHECK(get_i(u, 0) == 1);
  set_i(u, 99, 0);
  CHECK(get_i(t, 0) == 1);
  CHECK(get_i(u, 0) == 99);
  destroy_tuple(u);
  CHECK(get_i(t, 0) == 1);
  destroy_tuple(t);

  /* attach moves the value out of the source tuple */
  create_tuple(&t, 2);
  set_i(t, 5, 0);
  set_i(t, 6, 1);
  create_tuple_i(&u, 0);
  attach_tuple(t, &u);
  CHECK(length_tuple(u) == 2);
  CHECK(get_i(u, 1) == 6);
  destroy_tuple(u);
  /* attach hands the element array over to u: the shipped implementation
     leaves t pointing at the same array, so t must not be destroyed any
     more. HalconLite clears t instead, which makes a stray destroy harmless,
     but the portable behaviour is to drop t here. */

  /* strings are copied into the tuple */
  {
    char src[8];
    strcpy(src, "hello");
    create_tuple_s(&t, src);
    strcpy(src, "WORLD");
    CHECK(strcmp(get_s(t, 0), "hello") == 0);
    destroy_tuple(t);
  }

  /* wide and narrow accessors agree */
  create_tuple_s(&t, "hallo");
  CHECK(get_s_to_utf8(buf, sizeof buf, t, 0) == 5);
  CHECK(strcmp(buf, "hallo") == 0);
  destroy_tuple(t);

  if (failures == 0)
  {
    printf("tuple_smoke: OK\n");
    return 0;
  }
  printf("tuple_smoke: %d failure(s)\n", failures);
  return 1;
}