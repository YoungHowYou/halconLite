#include <stdio.h>
#include <string.h>

#include "HalconC.h"
#include "handle.h"

extern Herror HctSetH(Hproc_handle proc, Htuple* t, INT4_8 idx,
                      void* value, Herror* err);
extern Herror HctFreeArray(Hproc_handle proc, Htuple* t);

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

static HtsHandle* handle_at(Htuple const* t, Hlong idx)
{
  return (HtsHandle*)F_get_h(t, idx);
}

static void check_refs(Htuple const* t, long expected, int line)
{
  HtsHandle* h = handle_at(t, 0);
  if (h == NULL || h->refcount != expected)
  {
    printf("FAIL line %d: refs=%ld expected=%ld\n", line,
           h != NULL ? h->refcount : -1L, expected);
    failures++;
  }
}

#define CHECK_REFS(t, expected) check_refs(&(t), (expected), __LINE__)

static void make_string(Htuple* t, char const* value)
{
  F_create_tuple_s(t, value);
}

int main(void)
{
  Htuple dict = HTUPLE_INITIALIZER;
  Htuple alias = HTUPLE_INITIALIZER;
  Htuple host;

  setvbuf(stdout, NULL, _IONBF, 0);
  CHECK(T_create_dict(&dict) == H_MSG_OK);
  CHECK_REFS(dict, 1);

  F_copy_tuple(&dict, &alias);
  CHECK_REFS(dict, 2);
  F_destroy_tuple(&alias);
  CHECK_REFS(dict, 1);

  F_create_tuple_h(&alias, F_get_h(&dict, 0));
  CHECK_REFS(dict, 2);
  F_destroy_tuple(&alias);
  CHECK_REFS(dict, 1);

  memset(&host, 0, sizeof(host));
  host.elem.cpar = &host.val;
  CHECK(HctSetH(NULL, &host, 0, F_get_h(&dict, 0), NULL) == H_MSG_OK);
  CHECK_REFS(dict, 2);
  CHECK(HctSetH(NULL, &host, 0, F_get_h(&dict, 0), NULL) == H_MSG_OK);
  CHECK_REFS(dict, 2);
  CHECK(HctSetH(NULL, &host, 1, F_get_h(&dict, 0), NULL) == H_MSG_OK);
  CHECK_REFS(dict, 3);
  CHECK(HctSetH(NULL, &host, 1, NULL, NULL) == H_MSG_OK);
  CHECK_REFS(dict, 2);
  CHECK(HctFreeArray(NULL, &host) == H_MSG_OK);
  CHECK_REFS(dict, 1);
  F_destroy_tuple(&dict);

  {
    Htuple store = HTUPLE_INITIALIZER;
    Htuple item = HTUPLE_INITIALIZER;
    Htuple pair = HTUPLE_INITIALIZER;
    Htuple out = HTUPLE_INITIALIZER;
    Htuple out2 = HTUPLE_INITIALIZER;
    Htuple key = HTUPLE_INITIALIZER;

    CHECK(T_create_dict(&store) == H_MSG_OK);
    CHECK(T_create_dict(&item) == H_MSG_OK);
    CHECK_REFS(item, 1);
    F_create_tuple_type(&pair, 2, HANDLE_PAR);
    F_set_h(&pair, F_get_h(&item, 0), 0);
    F_set_h(&pair, F_get_h(&item, 0), 1);
    CHECK_REFS(item, 3);
    make_string(&key, "pair");
    CHECK(T_set_dict_tuple(store, key, pair) == H_MSG_OK);
    CHECK_REFS(item, 5);
    F_destroy_tuple(&pair);
    CHECK_REFS(item, 3);

    CHECK(T_get_dict_tuple(store, key, &out) == H_MSG_OK);
    CHECK(out.num == 2 && out.val.type == MIXED_PAR);
    CHECK_REFS(item, 5);
    F_copy_tuple(&out, &out2);
    CHECK_REFS(item, 7);
    CHECK(T_remove_dict_key(store, key) == H_MSG_OK);
    CHECK_REFS(item, 5);
    F_destroy_tuple(&item);
    CHECK_REFS(out, 4);
    F_destroy_tuple(&out);
    CHECK_REFS(out2, 2);
    F_destroy_tuple(&out2);
    F_destroy_tuple(&key);
    F_destroy_tuple(&store);
  }

  {
    Htuple source = HTUPLE_INITIALIZER;
    Htuple copied = HTUPLE_INITIALIZER;
    Htuple gen = HTUPLE_INITIALIZER;
    Htuple val = HTUPLE_INITIALIZER;

    CHECK(T_create_dict(&source) == H_MSG_OK);
    make_string(&gen, "keys");
    make_string(&val, "");
    CHECK(T_copy_dict(source, gen, val, &copied) == H_MSG_OK);
    CHECK_REFS(source, 1);
    CHECK_REFS(copied, 1);
    F_destroy_tuple(&copied);
    F_destroy_tuple(&source);
    F_destroy_tuple(&gen);
    F_destroy_tuple(&val);
  }

  {
    Htuple queue = HTUPLE_INITIALIZER;
    Htuple msg = HTUPLE_INITIALIZER;
    Htuple got = HTUPLE_INITIALIZER;
    Htuple gen = HTUPLE_INITIALIZER;
    Htuple val = HTUPLE_INITIALIZER;

    CHECK(T_create_message(&msg) == H_MSG_OK);
    CHECK_REFS(msg, 1);
    CHECK(T_create_message_queue(&queue) == H_MSG_OK);
    make_string(&gen, "timeout");
    make_string(&val, "infinite");
    CHECK(T_enqueue_message(queue, msg, gen, val) == H_MSG_OK);
    CHECK_REFS(msg, 1);
    CHECK(T_dequeue_message(queue, gen, val, &got) == H_MSG_OK);
    CHECK_REFS(msg, 1);
    CHECK_REFS(got, 1);
    CHECK(F_get_h(&got, 0) != F_get_h(&msg, 0));
    F_destroy_tuple(&msg);
    CHECK_REFS(got, 1);
    F_destroy_tuple(&got);
    F_destroy_tuple(&queue);
    F_destroy_tuple(&gen);
    F_destroy_tuple(&val);
  }

  {
    Htuple queue = HTUPLE_INITIALIZER;
    Htuple msg = HTUPLE_INITIALIZER;
    Htuple got = HTUPLE_INITIALIZER;
    Htuple key = HTUPLE_INITIALIZER;
    Htuple value = HTUPLE_INITIALIZER;
    Htuple out = HTUPLE_INITIALIZER;
    Htuple gen = HTUPLE_INITIALIZER;
    Htuple timeout = HTUPLE_INITIALIZER;
    int i;

    CHECK(T_create_message_queue(&queue) == H_MSG_OK);
    make_string(&key, "n");
    make_string(&gen, "timeout");
    make_string(&timeout, "infinite");
    for (i = 0; i < 10; i++)
    {
      CHECK(T_create_message(&msg) == H_MSG_OK);
      CHECK_REFS(msg, 1);
      F_create_tuple_i(&value, i);
      CHECK(T_set_message_tuple(msg, key, value) == H_MSG_OK);
      CHECK(T_enqueue_message(queue, msg, gen, timeout) == H_MSG_OK);
      CHECK(T_clear_message(msg) == H_MSG_OK);
      CHECK(T_dequeue_message(queue, gen, timeout, &got) == H_MSG_OK);
      CHECK(T_get_message_tuple(got, key, &out) == H_MSG_OK);
      CHECK(out.num == 1 && F_get_i(&out, 0) == i);
      CHECK(T_clear_message(got) == H_MSG_OK);
      F_destroy_tuple(&value);
      F_destroy_tuple(&out);
    }
    F_destroy_tuple(&queue);
    F_destroy_tuple(&msg);
    F_destroy_tuple(&got);
    F_destroy_tuple(&key);
    F_destroy_tuple(&gen);
    F_destroy_tuple(&timeout);
  }

  {
    Htuple original = HTUPLE_INITIALIZER;
    Htuple other = HTUPLE_INITIALIZER;
    Htuple valid = HTUPLE_INITIALIZER;

    CHECK(T_create_dict(&original) == H_MSG_OK);
    F_copy_tuple(&original, &other);
    CHECK_REFS(original, 2);
    CHECK(T_clear_handle(other) == H_MSG_OK);
    CHECK(T_tuple_is_valid_handle(original, &valid) == H_MSG_OK);
    CHECK(valid.num == 1 && F_get_i(&valid, 0) == 0);
    F_destroy_tuple(&valid);
    CHECK(T_tuple_is_valid_handle(other, &valid) == H_MSG_OK);
    CHECK(valid.num == 1 && F_get_i(&valid, 0) == 0);
    F_destroy_tuple(&valid);
    F_destroy_tuple(&other);
    F_destroy_tuple(&original);
  }

  if (failures == 0)
  {
    printf("handle_ownership: OK\n");
    return 0;
  }
  printf("handle_ownership: %d failure(s)\n", failures);
  return 1;
}
