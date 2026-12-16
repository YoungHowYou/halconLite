#define _CRT_SECURE_NO_WARNINGS

/* dict_object.c -- dict / message entries that hold iconic objects
 *
 * Every expectation below was established with the shipped runtime: the
 * decompiled bodies CGetDictObject @0xd67880 / CSetDictObject @0xd67600 and
 * black box runs through bin/hrun.exe. In particular
 *
 *   key_data_type            "object" for such an entry, "tuple" otherwise
 *   get_dict_object on tuple  1302 "Specified key does not map to an object"
 *   get_dict_object missing   1302 "Specified key not found"
 *   get_dict_tuple on object  1302 "Specified key does not map to a tuple"
 *   set_dict_object 2 keys    1402 wrong number of values
 *   set_dict_object real key  1302 wrong value
 *   overwriting a key         set_dict_object replaces a tuple entry and
 *                             set_dict_tuple replaces an object entry
 *   lifetime                  the entry keeps its own reference (the shipped
 *                             0x76f500 helper re-stores region and images), so
 *                             it stays usable after the caller clears its own
 *                             handle
 *   dict_to_json              refuses a dict with object entries with 1301
 *
 * The shipped runtime serialises an object entry in write_dict by writing the
 * region data of the object (build/probe/mix.hdict shows the bytes); HalconLite
 * has no object serialiser yet, so write_dict fails instead. That is asserted
 * here as well, so the limitation cannot regress silently.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "HalconC.h"
#include "hlib/DBNew.h"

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

static char const* as_string(Htuple const* t)
{
  if (t->num != 1 || t->val.type != STRING_PAR)
    return NULL;
  return t->elem.s != NULL ? t->elem.s[0] : NULL;
}

static void mk_long(Htuple* t, Hlong v)
{
  F_create_tuple_i(t, v);
}

static void mk_str(Htuple* t, char const* v)
{
  F_create_tuple_s(t, v);
}

/* number of runs of the region behind an object, -1 when it cannot be read */
static long region_runs(Hobject obj)
{
  Hkey      region_id = NULL;
  Hkey*     images    = NULL;
  int       num       = 0;
  DBRegion* node;

  if (DBFetchObject(NULL, obj, &region_id, &images, &num) != H_MSG_OK)
    return -1;
  if (region_id == NULL)
    return -1;
  node = (DBRegion*)region_id;
  if (node->region == NULL)
    return -1;
  return (long)node->region->num;
}

static INT4_8 region_refs(Hobject obj)
{
  Hkey  region_id = NULL;
  Hkey* images    = NULL;
  int   num       = 0;

  if (DBFetchObject(NULL, obj, &region_id, &images, &num) != H_MSG_OK)
    return -1;
  if (region_id == NULL)
    return -1;
  return ((DBRegion*)region_id)->counter;
}

int main(void)
{
  Htuple  D = HTUPLE_INITIALIZER;
  Htuple  M = HTUPLE_INITIALIZER;
  Htuple  key = HTUPLE_INITIALIZER;
  Htuple  gen = HTUPLE_INITIALIZER;
  Htuple  val = HTUPLE_INITIALIZER;
  Htuple  out = HTUPLE_INITIALIZER;
  Htuple  r1 = HTUPLE_INITIALIZER;
  Htuple  c1 = HTUPLE_INITIALIZER;
  Htuple  r2 = HTUPLE_INITIALIZER;
  Htuple  c2 = HTUPLE_INITIALIZER;
  Hobject R = NULL;
  Hobject A = NULL;
  INT4_8  refs0;

  setvbuf(stdout, NULL, _IONBF, 0);

  /* --- a plain region object in a dict ---------------------------------- */
  CHECK(T_create_dict(&D) == H_MSG_OK);
  mk_long(&r1, 10);
  mk_long(&c1, 10);
  mk_long(&r2, 50);
  mk_long(&c2, 50);
  CHECK(T_gen_rectangle1(&R, r1, c1, r2, c2) == H_MSG_OK);
  CHECK(R != NULL);
  CHECK(region_runs(R) == 41); /* 41 rows, one run each */
  refs0 = region_refs(R);
  CHECK(refs0 >= 1);

  mk_str(&key, "o1");
  CHECK(T_set_dict_object(R, D, key) == H_MSG_OK);
  CHECK(region_refs(R) == refs0 + 1); /* the dict took a reference */

  /* --- get_dict_param(D,'key_data_type',key) ---------------------------- */
  mk_str(&gen, "key_data_type");
  out = (Htuple)HTUPLE_INITIALIZER;
  CHECK(T_get_dict_param(D, gen, key, &out) == H_MSG_OK);
  CHECK(as_string(&out) != NULL && strcmp(as_string(&out), "object") == 0);

  /* --- get_dict_object hands out a node of its own ---------------------- */
  CHECK(T_get_dict_object(&A, D, key) == H_MSG_OK);
  CHECK(A != NULL);
  CHECK(A != R);
  CHECK(region_runs(A) == 41);
  CHECK(region_refs(R) == refs0 + 2);

  /* --- get_dict_tuple refuses an object entry (1302) ------------------- */
  out = (Htuple)HTUPLE_INITIALIZER;
  CHECK(T_get_dict_tuple(D, key, &out) == 1302);

  /* --- asking for an object under a tuple key (1302) ------------------- */
  mk_str(&key, "n");
  mk_long(&val, 5);
  CHECK(T_set_dict_tuple(D, key, val) == H_MSG_OK);
  mk_str(&gen, "key_data_type");
  out = (Htuple)HTUPLE_INITIALIZER;
  CHECK(T_get_dict_param(D, gen, key, &out) == H_MSG_OK);
  CHECK(as_string(&out) != NULL && strcmp(as_string(&out), "tuple") == 0);
  A = NULL;
  CHECK(T_get_dict_object(&A, D, key) == 1302);

  /* --- overwriting in both directions ---------------------------------- */
  mk_str(&key, "o1");
  {
    INT4_8 before = region_refs(R);
    CHECK(T_set_dict_tuple(D, key, val) == H_MSG_OK); /* object -> tuple */
    /* the dropped entry released exactly its own reference */
    CHECK(region_refs(R) == before - 1);
  }
  mk_str(&gen, "key_data_type");
  out = (Htuple)HTUPLE_INITIALIZER;
  CHECK(T_get_dict_param(D, gen, key, &out) == H_MSG_OK);
  CHECK(as_string(&out) != NULL && strcmp(as_string(&out), "tuple") == 0);
  CHECK(T_set_dict_object(R, D, key) == H_MSG_OK); /* tuple -> object */
  out = (Htuple)HTUPLE_INITIALIZER;
  CHECK(T_get_dict_param(D, gen, key, &out) == H_MSG_OK);
  CHECK(as_string(&out) != NULL && strcmp(as_string(&out), "object") == 0);

  /* --- missing key (1302) ---------------------------------------------- */
  mk_str(&key, "nokey");
  A = NULL;
  CHECK(T_get_dict_object(&A, D, key) == 1302);

  /* --- a key that is not a single long or string ----------------------- */
  {
    Htuple k2 = HTUPLE_INITIALIZER;
    F_create_tuple_i(&k2, 1);
    F_resize_tuple(&k2, 2);
    F_set_i(&k2, 2, 1);
    CHECK(k2.num == 2);
    CHECK(T_set_dict_object(R, D, k2) == 1402); /* wrong number of values */

    {
      Htuple kr = HTUPLE_INITIALIZER;
      F_create_tuple_d(&kr, 1.5);
      CHECK(T_set_dict_object(R, D, kr) == 1302); /* wrong value */
    }
  }

  /* --- JSON cannot carry objects (1301) -------------------------------- */
  {
    Htuple jgen = HTUPLE_INITIALIZER;
    Htuple jval = HTUPLE_INITIALIZER;
    Htuple js   = HTUPLE_INITIALIZER;
    mk_str(&jgen, "compact_json");
    mk_str(&jval, "true");
    CHECK(T_dict_to_json(D, jgen, jval, &js) == 1301);
  }

  /* --- write_dict: the object serialiser is not implemented ------------ */
  {
    Htuple fname = HTUPLE_INITIALIZER;
    Htuple none  = HTUPLE_INITIALIZER;
    FILE*  f;
    mk_str(&fname, "dict_object_out.hdict");
    f = fopen("dict_object_out.hdict", "rb");
    if (f != NULL)
    {
      fclose(f);
      remove("dict_object_out.hdict");
    }
    CHECK(T_write_dict(D, fname, none, none) != H_MSG_OK);
    f = fopen("dict_object_out.hdict", "rb");
    CHECK(f == NULL); /* nothing was written */
    if (f != NULL)
      fclose(f);
  }

  /* --- messages are the same container -------------------------------- */
  CHECK(T_create_message(&M) == H_MSG_OK);
  mk_str(&key, "mo");
  CHECK(T_set_message_obj(R, M, key) == H_MSG_OK);
  mk_str(&gen, "key_data_type");
  out = (Htuple)HTUPLE_INITIALIZER;
  CHECK(T_get_message_param(M, gen, key, &out) == H_MSG_OK);
  CHECK(as_string(&out) != NULL && strcmp(as_string(&out), "object") == 0);
  A = NULL;
  CHECK(T_get_message_obj(&A, M, key) == H_MSG_OK);
  CHECK(A != NULL && A != R);
  CHECK(region_runs(A) == 41);
  {
    Htuple empty = HTUPLE_INITIALIZER;
    mk_str(&gen, "message_keys");
    out = (Htuple)HTUPLE_INITIALIZER;
    CHECK(T_get_message_param(M, gen, empty, &out) == H_MSG_OK);
    CHECK(out.num == 1);
    CHECK(as_string(&out) != NULL && strcmp(as_string(&out), "mo") == 0);
  }

  /* --- remove_dict_key drops the object reference --------------------- */
  mk_str(&key, "o1");
  {
    INT4_8 before = region_refs(R);
    CHECK(T_remove_dict_key(D, key) == H_MSG_OK);
    CHECK(region_refs(R) == before - 1);
  }
  A = NULL;
  CHECK(T_get_dict_object(&A, D, key) == 1302);

  /* --- dropping the containers ---------------------------------------- */
  CHECK(T_clear_handle(D) == H_MSG_OK);
  CHECK(T_clear_handle(M) == H_MSG_OK);

  if (failures == 0)
    printf("dict_object: all checks passed\n");
  else
    printf("dict_object: %d FAILURES\n", failures);
  return failures != 0;
}
