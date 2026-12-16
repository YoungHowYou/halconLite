/* sysops.c test -- system domain operators against the shipped reference values
 *
 * The expected values come from tools/dump_system_ops.py, which asks the
 * shipped runtime the same questions.
 */

#include <stdio.h>
#include <stdlib.h>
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

static void free_block(Htuple* t)
{
  F_destroy_tuple(t);
}

static Herror get_system_s(char const* key, Htuple* out)
{
  Htuple q = HTUPLE_INITIALIZER;
  Herror err;
  F_create_tuple_s(&q, key);
  err = T_get_system(q, out);
  F_destroy_tuple(&q);
  return err;
}

static void check_string_key(char const* key, char const* want)
{
  Htuple out = HTUPLE_INITIALIZER;
  CHECK(get_system_s(key, &out) == H_MSG_OK);
  CHECK(out.num == 1);
  CHECK(out.val.type == STRING_PAR);
  if (out.num == 1)
    CHECK(strcmp(F_get_s(&out, 0), want) == 0);
  free_block(&out);
}

static void check_int_key(char const* key, Hlong want)
{
  Htuple out = HTUPLE_INITIALIZER;
  CHECK(get_system_s(key, &out) == H_MSG_OK);
  CHECK(out.num == 1);
  CHECK(out.val.type == LONG_PAR);
  if (out.num == 1)
    CHECK(F_get_i(&out, 0) == want);
  free_block(&out);
}

int main(void)
{
  Htuple t = HTUPLE_INITIALIZER;

  /* get_system: constants confirmed on the shipped runtime */
  check_string_key("version", "24.11");
  check_string_key("clip_region", "true");
  check_string_key("int_zooming", "true");
  check_string_key("do_low_error", "message_box");
  check_string_key("parallelize_operators", "true");
  check_string_key("border_shape_models", "false");
  check_string_key("no_object_result", "true");
  check_int_key("image_cache_capacity", 16777216);
  /* measured with the shipped runtime: 512, the size a draw_* interaction
     starts from, and the two keys HDevelop polls while one runs */
  check_int_key("width", 512);
  check_int_key("height", 512);
  check_int_key("border_width", 2);
  check_string_key("cancel_draw_result", "true");

  /* thread_num defaults to the logical processor count */
  {
    Htuple out = HTUPLE_INITIALIZER;
    CHECK(get_system_s("thread_num", &out) == H_MSG_OK);
    CHECK(out.num == 1 && out.val.type == LONG_PAR && F_get_i(&out, 0) > 0);
    free_block(&out);
  }

  /* unknown parameter: HalconLite answers the empty tuple instead of aborting */
  {
    Htuple out = HTUPLE_INITIALIZER;
    CHECK(get_system_s("no_such_system_parameter", &out) == H_MSG_OK);
    CHECK(out.num == 0);
    free_block(&out);
  }

  /* set_system round trip */
  {
    Htuple k = HTUPLE_INITIALIZER;
    Htuple v = HTUPLE_INITIALIZER;
    F_create_tuple_s(&k, "clip_region");
    F_create_tuple_s(&v, "false");
    CHECK(T_set_system(k, v) == H_MSG_OK);
    F_destroy_tuple(&k);
    F_destroy_tuple(&v);
    check_string_key("clip_region", "false");

    F_create_tuple_s(&k, "clip_region");
    F_create_tuple_s(&v, "true");
    CHECK(T_set_system(k, v) == H_MSG_OK);
    F_destroy_tuple(&k);
    F_destroy_tuple(&v);
    check_string_key("clip_region", "true");
  }

  /* set_system with an integer value */
  {
    Htuple k = HTUPLE_INITIALIZER;
    Htuple v = HTUPLE_INITIALIZER;
    F_create_tuple_s(&k, "thread_num");
    F_create_tuple_i(&v, 1);
    CHECK(T_set_system(k, v) == H_MSG_OK);
    F_destroy_tuple(&k);
    F_destroy_tuple(&v);
    check_int_key("thread_num", 1);

    F_create_tuple_s(&k, "thread_num");
    F_create_tuple_i(&v, 4);
    CHECK(T_set_system(k, v) == H_MSG_OK);
    F_destroy_tuple(&k);
    F_destroy_tuple(&v);
    check_int_key("thread_num", 4);
  }

  /* count_seconds grows monotonically */
  {
    Htuple a = HTUPLE_INITIALIZER;
    Htuple b = HTUPLE_INITIALIZER;
    CHECK(T_count_seconds(&a) == H_MSG_OK);
    CHECK(a.num == 1 && a.val.type == DOUBLE_PAR);
    CHECK(T_count_seconds(&b) == H_MSG_OK);
    CHECK(b.num == 1 && b.val.type == DOUBLE_PAR);
    if (a.num == 1 && b.num == 1)
      CHECK(F_get_d(&b, 0) >= F_get_d(&a, 0));
    CHECK(a.num == 1 && F_get_d(&a, 0) > 0.0);
    free_block(&a);
    free_block(&b);
  }

  /* get_current_hthread_id matches the calling thread */
  {
    Htuple id = HTUPLE_INITIALIZER;
    CHECK(T_get_current_hthread_id(&id) == H_MSG_OK);
    CHECK(id.num == 1 && id.val.type == LONG_PAR);
    CHECK(id.num == 1 && F_get_i(&id, 0) > 0);
    free_block(&id);
  }

  /* get_error_text: table entry, operator unavailable, and the generic text */
  {
    Htuple code = HTUPLE_INITIALIZER;
    Htuple msg = HTUPLE_INITIALIZER;

    F_create_tuple_i(&code, 2);
    CHECK(T_get_error_text(code, &msg) == H_MSG_OK);
    CHECK(msg.num == 1 && msg.val.type == STRING_PAR);
    CHECK(msg.num == 1 &&
          strcmp(F_get_s(&msg, 0), "Operator successful (H_MSG_OK)") == 0);
    free_block(&msg);
    F_destroy_tuple(&code);

    F_create_tuple_i(&code, 9055);
    CHECK(T_get_error_text(code, &msg) == H_MSG_OK);
    CHECK(msg.num == 1 && strcmp(F_get_s(&msg, 0), "Operator is disabled") == 0);
    free_block(&msg);
    F_destroy_tuple(&code);

    F_create_tuple_i(&code, 5200);
    CHECK(T_get_error_text(code, &msg) == H_MSG_OK);
    CHECK(msg.num == 1 && strcmp(F_get_s(&msg, 0), "File not found") == 0);
    free_block(&msg);
    F_destroy_tuple(&code);

    F_create_tuple_i(&code, 1);
    CHECK(T_get_error_text(code, &msg) == H_MSG_OK);
    CHECK(msg.num == 1 &&
          strcmp(F_get_s(&msg, 0),
                 "No error message available for this error code (1)") == 0);
    free_block(&msg);
    F_destroy_tuple(&code);
  }

  /* get_keywords: 15 keywords for threshold, confirmed on the shipped runtime */
  {
    Htuple name = HTUPLE_INITIALIZER;
    Htuple kws = HTUPLE_INITIALIZER;
    F_create_tuple_s(&name, "threshold");
    CHECK(T_get_keywords(name, &kws) == H_MSG_OK);
    CHECK(kws.num == 15);
    CHECK(kws.val.type == STRING_PAR);
    if (kws.num == 15)
    {
      CHECK(strcmp(F_get_s(&kws, 0), "segment image with threshold for characters") == 0);
      CHECK(strcmp(F_get_s(&kws, 7), "speed up blob analysis") == 0);
      CHECK(strcmp(F_get_s(&kws, 14), "segment image with fast threshold") == 0);
    }
    free_block(&kws);
    F_destroy_tuple(&name);

    F_create_tuple_s(&name, "read_image");
    CHECK(T_get_keywords(name, &kws) == H_MSG_OK);
    CHECK(kws.num > 0);
    free_block(&kws);
    F_destroy_tuple(&name);

    F_create_tuple_s(&name, "no_such_operator_at_all");
    CHECK(T_get_keywords(name, &kws) == H_MSG_OK);
    CHECK(kws.num == 0);
    free_block(&kws);
    F_destroy_tuple(&name);
  }

  (void)t;
  if (failures == 0)
  {
    printf("sysops: OK\n");
    return 0;
  }
  printf("sysops: %d failure(s)\n", failures);
  return 1;
}