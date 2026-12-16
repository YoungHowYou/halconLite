/* dict.c test -- dict and handle containers against the shipped reference values
 *
 * Every expectation below was captured from the shipped runtime with
 * tools/dump_dict_ops.py; the JSON strings are compared character for
 * character.
 *
 * An Htuple never travels by value: its elem member points at the tuple itself,
 * so the helpers below fill a caller slot instead of returning a copy.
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

static void release(Htuple* t)
{
  F_destroy_tuple(t);
}

static void mk_i3(Htuple* t)
{
  F_create_tuple_i(t, 1);
  F_resize_tuple(t, 3);
  F_set_i(t, 1, 0);
  F_set_i(t, -2, 1);
  F_set_i(t, 3, 2);
}

static void mk_s(Htuple* t, char const* s)
{
  F_create_tuple_s(t, s);
}

static void mk_i(Htuple* t, Hlong v)
{
  F_create_tuple_i(t, v);
}

int main(void)
{
  Htuple dict = HTUPLE_INITIALIZER;
  Htuple key = HTUPLE_INITIALIZER;
  Htuple val = HTUPLE_INITIALIZER;
  Htuple out = HTUPLE_INITIALIZER;

  setvbuf(stdout, NULL, _IONBF, 0);

  /* create_dict answers one handle element */
  CHECK(T_create_dict(&dict) == H_MSG_OK);
  CHECK(dict.num == 1);
  CHECK(dict.val.type == HANDLE_PAR);

  /* set_dict_tuple / get_dict_tuple: several elements come back as MIXED */
  mk_s(&key, "k");
  mk_i3(&val);
  CHECK(T_set_dict_tuple(dict, key, val) == H_MSG_OK);
  F_destroy_tuple(&val);
  CHECK(T_get_dict_tuple(dict, key, &out) == H_MSG_OK);
  CHECK(out.num == 3);
  CHECK(out.val.type == MIXED_PAR);
  if (out.num == 3 && out.val.type == MIXED_PAR)
  {
    Hcpar const* cpar = (Hcpar const*)out.elem.cpar;
    CHECK(cpar[0].type == LONG_PAR && cpar[0].par.l == 1);
    CHECK(cpar[1].type == LONG_PAR && cpar[1].par.l == -2);
    CHECK(cpar[2].type == LONG_PAR && cpar[2].par.l == 3);
  }
  release(&out);

  /* a single long element keeps LONG */
  {
    Htuple nk = HTUPLE_INITIALIZER;
    Htuple nv = HTUPLE_INITIALIZER;
    mk_s(&nk, "n");
    mk_i(&nv, 7);
    CHECK(T_set_dict_tuple(dict, nk, nv) == H_MSG_OK);
    CHECK(T_get_dict_tuple(dict, nk, &out) == H_MSG_OK);
    CHECK(out.num == 1 && out.val.type == LONG_PAR && F_get_i(&out, 0) == 7);
    release(&out);
    F_destroy_tuple(&nk);
    F_destroy_tuple(&nv);
  }

  /* a single string element keeps STRING */
  {
    Htuple sk = HTUPLE_INITIALIZER;
    Htuple sv = HTUPLE_INITIALIZER;
    mk_s(&sk, "s");
    mk_s(&sv, "halcon");
    CHECK(T_set_dict_tuple(dict, sk, sv) == H_MSG_OK);
    CHECK(T_get_dict_tuple(dict, sk, &out) == H_MSG_OK);
    CHECK(out.num == 1 && out.val.type == STRING_PAR);
    if (out.num == 1 && out.val.type == STRING_PAR)
      CHECK(strcmp(F_get_s(&out, 0), "halcon") == 0);
    release(&out);
    F_destroy_tuple(&sk);
    F_destroy_tuple(&sv);
  }

  /* set_dict_tuple_at replaces one element: (1,-2,3) index 1 -> (1,9,3) */
  {
    Htuple ik = HTUPLE_INITIALIZER;
    Htuple idx = HTUPLE_INITIALIZER;
    Htuple v9 = HTUPLE_INITIALIZER;
    mk_s(&ik, "k");
    mk_i(&idx, 1);
    mk_i(&v9, 9);
    CHECK(T_set_dict_tuple_at(dict, ik, idx, v9) == H_MSG_OK);
    CHECK(T_get_dict_tuple(dict, ik, &out) == H_MSG_OK);
    CHECK(out.num == 3);
    if (out.num == 3 && out.val.type == MIXED_PAR)
    {
      Hcpar const* cpar = (Hcpar const*)out.elem.cpar;
      CHECK(cpar[0].par.l == 1 && cpar[1].par.l == 9 && cpar[2].par.l == 3);
    }
    release(&out);
    F_destroy_tuple(&ik);
    F_destroy_tuple(&idx);
    F_destroy_tuple(&v9);
  }

  /* get_dict_param / get_handle_param: 'key_exists' and 'key_data_type' */
  {
    Htuple gen = HTUPLE_INITIALIZER;
    Htuple k = HTUPLE_INITIALIZER;
    Htuple missing = HTUPLE_INITIALIZER;

    mk_s(&gen, "key_exists");
    mk_s(&k, "s");
    mk_s(&missing, "nope");
    CHECK(T_get_dict_param(dict, gen, k, &out) == H_MSG_OK);
    CHECK(out.num == 1 && F_get_i(&out, 0) == 1);
    release(&out);
    CHECK(T_get_dict_param(dict, gen, missing, &out) == H_MSG_OK);
    CHECK(out.num == 1 && F_get_i(&out, 0) == 0);
    release(&out);
    CHECK(T_get_handle_param(dict, gen, k, &out) == H_MSG_OK);
    CHECK(out.num == 1 && F_get_i(&out, 0) == 1);
    release(&out);
    F_destroy_tuple(&gen);

    mk_s(&gen, "key_data_type");
    CHECK(T_get_dict_param(dict, gen, k, &out) == H_MSG_OK);
    CHECK(out.num == 1 && out.val.type == STRING_PAR);
    if (out.num == 1 && out.val.type == STRING_PAR)
      CHECK(strcmp(F_get_s(&out, 0), "tuple") == 0);
    release(&out);
    CHECK(T_get_handle_param(dict, gen, k, &out) == H_MSG_OK);
    CHECK(out.num == 1 && out.val.type == STRING_PAR);
    if (out.num == 1 && out.val.type == STRING_PAR)
      CHECK(strcmp(F_get_s(&out, 0), "tuple") == 0);
    release(&out);
    F_destroy_tuple(&gen);
    F_destroy_tuple(&k);
    F_destroy_tuple(&missing);
  }

  /* HDevelop's inspector enumerates these keys in insertion order. */
  {
    Htuple gen = HTUPLE_INITIALIZER;
    Htuple empty = HTUPLE_INITIALIZER;

    mk_s(&gen, "keys");
    CHECK(T_get_handle_param(dict, gen, empty, &out) == H_MSG_OK);
    CHECK(out.num == 3 && out.val.type == MIXED_PAR);
    if (out.num == 3 && out.val.type == MIXED_PAR)
    {
      Hcpar const* cpar = (Hcpar const*)out.elem.cpar;
      CHECK(cpar[0].type == STRING_PAR && strcmp(cpar[0].par.s, "k") == 0);
      CHECK(cpar[1].type == STRING_PAR && strcmp(cpar[1].par.s, "n") == 0);
      CHECK(cpar[2].type == STRING_PAR && strcmp(cpar[2].par.s, "s") == 0);
    }
    release(&out);
    F_destroy_tuple(&gen);
  }

  /* get_handle_tuple is the generic form of get_dict_tuple */
  {
    Htuple k = HTUPLE_INITIALIZER;
    mk_s(&k, "s");
    CHECK(T_get_handle_tuple(dict, k, &out) == H_MSG_OK);
    CHECK(out.num == 1 && out.val.type == STRING_PAR);
    if (out.num == 1 && out.val.type == STRING_PAR)
      CHECK(strcmp(F_get_s(&out, 0), "halcon") == 0);
    release(&out);
    F_destroy_tuple(&k);
  }

  /* handle_to_integer / integer_to_handle round trip */
  {
    Htuple as_int = HTUPLE_INITIALIZER;
    Htuple back = HTUPLE_INITIALIZER;
    Htuple k = HTUPLE_INITIALIZER;
    mk_s(&k, "s");
    CHECK(T_handle_to_integer(dict, &as_int) == H_MSG_OK);
    CHECK(as_int.num == 1 && as_int.val.type == LONG_PAR);
    CHECK(T_integer_to_handle(as_int, &back) == H_MSG_OK);
    CHECK(back.num == 1 && back.val.type == HANDLE_PAR);
    CHECK(T_get_handle_tuple(back, k, &out) == H_MSG_OK);
    CHECK(out.num == 1 && strcmp(F_get_s(&out, 0), "halcon") == 0);
    release(&out);
    release(&as_int);
    release(&back);
    F_destroy_tuple(&k);
  }

  /* tuple_is_valid_handle: 1 while the handle lives, 0 after clear_handle */
  {
    Htuple valid = HTUPLE_INITIALIZER;
    Htuple copy = HTUPLE_INITIALIZER;
    Htuple dict2 = HTUPLE_INITIALIZER;
    CHECK(T_create_dict(&dict2) == H_MSG_OK);
    CHECK(T_tuple_is_valid_handle(dict2, &valid) == H_MSG_OK);
    CHECK(valid.num == 1 && F_get_i(&valid, 0) == 1);
    release(&valid);
    F_copy_tuple(&dict2, &copy);
    CHECK(T_clear_handle(copy) == H_MSG_OK);
    CHECK(T_tuple_is_valid_handle(copy, &valid) == H_MSG_OK);
    CHECK(valid.num == 1 && F_get_i(&valid, 0) == 0);
    release(&valid);
    CHECK(T_tuple_is_valid_handle(dict2, &valid) == H_MSG_OK);
    CHECK(valid.num == 1 && F_get_i(&valid, 0) == 0);
    release(&valid);
    release(&copy);
    F_destroy_tuple(&dict2);
  }

  /* dict_to_json: compact and pretty, verified character for character.
     A fresh dict keeps the JSON free of the keys used above. */
  {
    Htuple fresh = HTUPLE_INITIALIZER;
    Htuple gen = HTUPLE_INITIALIZER;
    Htuple k = HTUPLE_INITIALIZER;
    Htuple s = HTUPLE_INITIALIZER;
    Htuple v3 = HTUPLE_INITIALIZER;
    Htuple vs = HTUPLE_INITIALIZER;
    Htuple compact = HTUPLE_INITIALIZER;
    Htuple pretty = HTUPLE_INITIALIZER;

    mk_s(&gen, "compact_json");
    mk_s(&k, "k");
    mk_s(&s, "s");
    mk_i3(&v3);
    mk_s(&vs, "hi");
    mk_s(&compact, "true");
    mk_s(&pretty, "false");

    CHECK(T_create_dict(&fresh) == H_MSG_OK);
    CHECK(T_set_dict_tuple(fresh, k, v3) == H_MSG_OK);
    CHECK(T_set_dict_tuple(fresh, s, vs) == H_MSG_OK);

    CHECK(T_dict_to_json(fresh, gen, compact, &out) == H_MSG_OK);
    CHECK(out.num == 1 && out.val.type == STRING_PAR);
    if (out.num == 1 && out.val.type == STRING_PAR)
      CHECK(strcmp(F_get_s(&out, 0), "{\"k\":[1,-2,3],\"s\":\"hi\"}") == 0);
    release(&out);

    CHECK(T_dict_to_json(fresh, gen, pretty, &out) == H_MSG_OK);
    if (out.num == 1 && out.val.type == STRING_PAR)
      CHECK(strcmp(F_get_s(&out, 0),
                   "{\n\t\"k\":\t[1, -2, 3],\n\t\"s\":\t\"hi\"\n}") == 0);
    release(&out);

    F_destroy_tuple(&gen);
    F_destroy_tuple(&k);
    F_destroy_tuple(&s);
    F_destroy_tuple(&v3);
    F_destroy_tuple(&vs);
    F_destroy_tuple(&compact);
    F_destroy_tuple(&pretty);
    release(&fresh);
  }

  /* json_to_dict: arrays become a tuple */
  {
    Htuple js = HTUPLE_INITIALIZER;
    Htuple gen = HTUPLE_INITIALIZER;
    Htuple mode = HTUPLE_INITIALIZER;
    Htuple parsed = HTUPLE_INITIALIZER;
    Htuple ka = HTUPLE_INITIALIZER;
    Htuple kb = HTUPLE_INITIALIZER;

    mk_s(&js, "{\"a\": 1, \"b\": [1, 2]}");
    mk_s(&gen, "convert_json_arrays_to");
    mk_s(&mode, "tuple");
    mk_s(&ka, "a");
    mk_s(&kb, "b");

    CHECK(T_json_to_dict(js, gen, mode, &parsed) == H_MSG_OK);
    CHECK(parsed.num == 1 && parsed.val.type == HANDLE_PAR);
    CHECK(T_get_dict_tuple(parsed, ka, &out) == H_MSG_OK);
    CHECK(out.num == 1 && out.val.type == LONG_PAR && F_get_i(&out, 0) == 1);
    release(&out);
    CHECK(T_get_dict_tuple(parsed, kb, &out) == H_MSG_OK);
    CHECK(out.num == 2);
    release(&out);

    F_destroy_tuple(&js);
    F_destroy_tuple(&gen);
    F_destroy_tuple(&mode);
    F_destroy_tuple(&ka);
    F_destroy_tuple(&kb);
    release(&parsed);
  }

  /* remove_dict_key */
  {
    Htuple k = HTUPLE_INITIALIZER;
    Htuple g = HTUPLE_INITIALIZER;
    mk_s(&k, "k");
    mk_s(&g, "key_exists");
    CHECK(T_remove_dict_key(dict, k) == H_MSG_OK);
    CHECK(T_get_dict_param(dict, g, k, &out) == H_MSG_OK);
    CHECK(out.num == 1 && F_get_i(&out, 0) == 0);
    release(&out);
    F_destroy_tuple(&k);
    F_destroy_tuple(&g);
  }

  /* A dict owns its nested handles after the source variable is released. */
  {
    Htuple inner = HTUPLE_INITIALIZER;
    Htuple outer = HTUPLE_INITIALIZER;
    Htuple nested = HTUPLE_INITIALIZER;
    Htuple valid = HTUPLE_INITIALIZER;

    CHECK(T_create_dict(&inner) == H_MSG_OK);
    CHECK(T_create_dict(&outer) == H_MSG_OK);
    mk_s(&key, "inner");
    CHECK(T_set_dict_tuple(outer, key, inner) == H_MSG_OK);
    F_destroy_tuple(&inner);
    CHECK(T_get_dict_tuple(outer, key, &nested) == H_MSG_OK);
    CHECK(T_tuple_is_valid_handle(nested, &valid) == H_MSG_OK);
    CHECK(valid.num == 1 && F_get_i(&valid, 0) == 1);
    release(&valid);
    CHECK(T_clear_handle(outer) == H_MSG_OK);
    CHECK(T_tuple_is_valid_handle(nested, &valid) == H_MSG_OK);
    CHECK(valid.num == 1 && F_get_i(&valid, 0) == 1);
    release(&valid);
    release(&nested);
  }

  F_destroy_tuple(&key);
  release(&dict);

  if (failures == 0)
  {
    printf("dict: OK\n");
    return 0;
  }
  printf("dict: %d failure(s)\n", failures);
  return 1;
}