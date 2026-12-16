/*****************************************************************************
 * dictops.c -- dict and generic handle operators (halcon.dll)
 *****************************************************************************
 *
 * Reference behaviour from the shipped runtime (tools/dump_dict_ops.py):
 *
 *   create_dict()                        -> h (HANDLE_PAR, 1 element)
 *   set_dict_tuple(D, "k", (1,-2,3))     -> ok
 *   get_dict_tuple(D, "k")               -> mixed:1|-2|3
 *   get_dict_tuple(D, "k") after (7)     -> i:7
 *   get_dict_tuple(D, "s") after "halcon"-> s:halcon
 *   set_dict_tuple_at(D,"k",1,(9))       -> k becomes (1,9,3)
 *   remove_dict_key(D,"k")               -> ok (a missing key is an error)
 *   get_dict_tuple(D,"sub") for a nested dict -> the dict handle
 *   handle_to_integer / integer_to_handle round trip the same handle
 *   clear_handle(D)                      -> tuple_is_valid_handle = i:0
 *   get_handle_param(D,"keys")           -> empty tuple
 *
 * The shipped runtime leaves the process on an invalid argument (missing key,
 * unknown GenParamName); HalconLite reports a failed call instead.
 *
 *****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"

#include "tuple_op.h"
#include "opdispatch.h"
#include "handle.h"
#include "dict.h"
#include "dict_file.h"
#include "objparam.h"

__declspec(dllimport) unsigned long __stdcall GetCurrentProcessId(void);

/* Control parameter errors the shipped dict operators raise.
   Values confirmed with bin/hrun.exe (see the header comment). */
#define HTS_ERR_WRONG_NUM_CTRL_PAR 1402 /* wrong number of values            */
#define HTS_ERR_WRONG_CTRL_PAR     1302 /* wrong value of a control param    */

/* ---- input helpers ------------------------------------------------------ */

static void* HtsHandleOf(HProcParam const* p)
{
  if (p == NULL || p->num != 1)
    return NULL;
  if (p->capacity == 0)
    return p->value.p;
  return p->elem.p != NULL ? ((void**)p->elem.p)[0] : NULL;
}

static Herror HtsDictHandleDestroy(Hproc_handle ph, void* data)
{
  (void)ph;
  HtsDictDestroy(data);
  return H_MSG_OK;
}

HLibExport const HHandleInfo g_dict_type = HANDLE_INFO_INITIALIZER(
    (INT4_8)0xFFFFFFFEBEEB0023ULL, "dict", NULL, NULL, "HDICTIONARY",
    HtsDictHandleDestroy, NULL, NULL);

static HtsDict* HtsInDict(Hproc_handle proc_handle, int par)
{
  HtsDict* dict = NULL;
  if (HPGetPElemH(proc_handle, par + 1, &g_dict_type, 1, (void**)&dict, NULL,
                  false) != H_MSG_OK)
    return NULL;
  return dict;
}

static bool HtsKeyIsLong(HProcParam const* p, INT4_8 i);

static Herror HtsDictKey(Hproc_handle ph, int par, char* key, size_t size,
                         bool* key_is_int)
{
  HProcParam const* p = HtsInCtrl(ph, par - 1);
  char const* text;

  if (p == NULL || p->num != 1)
    return HTS_ERR_WRONG_NUM_CTRL_PAR;
  if (HtsElemIsString(p, 0))
  {
    if (key_is_int != NULL)
      *key_is_int = false;
    text = HtsElemString(p, 0);
    snprintf(key, size, "%s", text != NULL ? text : "");
    return H_MSG_OK;
  }
  if (!HtsKeyIsLong(p, 0))
  {
    return HTS_ERR_WRONG_CTRL_PAR;
  }
  if (key_is_int != NULL)
    *key_is_int = true;
  snprintf(key, size, "%lld", (long long)HtsElemLong(p, 0));
  return H_MSG_OK;
}

static void HtsKeyText(HProcParam const* p, char* buf, size_t size)
{
  char const* s;

  buf[0] = '\0';
  if (p == NULL || p->num == 0)
    return;
  if (HtsElemIsString(p, 0))
  {
    s = HtsElemString(p, 0);
    snprintf(buf, size, "%s", s != NULL ? s : "");
    return;
  }
  snprintf(buf, size, "%lld", (long long)HtsElemLong(p, 0));
}

/* True when element i of the slot is a long (not a double, string or handle).
   The key of a dict entry has to be a long or a string, so set_dict_object
   needs to tell a real apart from a long. */
static bool HtsKeyIsLong(HProcParam const* p, INT4_8 i)
{
  Hcpar const* e;

  if (p == NULL || i < 0 || i >= p->num)
    return false;
  if (p->type == HPROC_PARAM_TYPE_LONG)
    return true;
  if (p->type == 8)
  {
    e = ((Hcpar const*)p->elem.p) + i;
    return e->type == HPROC_PARAM_TYPE_LONG;
  }
  return false;
}

/* Element view of one tuple slot. */
/* HtsInElems lives in the tuple domain now (tuple_op.c): the dict, the
   message and tuple_concat all need the same long/double/string/handle view. */

/* ---- create / set / get ------------------------------------------------- */

static Herror HtsCreateDict(Hproc_handle ph)
{
  HtsDict* dict = HtsDictNew();
  void** handle_data = NULL;
  Herror err;

  if (dict == NULL)
    return H_MSG_FAIL;
  err = HAllocOutputHandle(ph, 1, &handle_data, &g_dict_type);
  if (err != H_MSG_OK)
  {
    HtsDictDestroy(dict);
    return err;
  }
  *handle_data = dict;
  return H_MSG_OK;
}

void HtsOpCreateDict(Hproc_handle ph) { HProcFail(ph, HtsCreateDict(ph)); }

static Herror HtsSetDictTuple(Hproc_handle ph)
{
  HtsDict* dict = HtsInDict(ph, 0);
  HProcParam* source;
  char key[256];
  bool key_is_int = false;
  Herror err;

  if (dict == NULL)
    return H_MSG_FAIL;
  err = HtsDictKey(ph, 2, key, sizeof(key), &key_is_int);
  if (err != H_MSG_OK)
    return err;
  source = HtsInCtrl(ph, 2);
  if (source == NULL)
    return H_MSG_FAIL;
  return HtsDictSetHctuple(dict, key, key_is_int, source) ? H_MSG_OK : H_MSG_FAIL;
}

void HtsOpSetDictTuple(Hproc_handle ph) { HProcFail(ph, HtsSetDictTuple(ph)); }

static Herror HtsGetDictTuple(Hproc_handle ph)
{
  HtsDict* dict = HtsInDict(ph, 0);
  HtsDictEntry* e;
  char key[256];
  Herror err;

  if (dict == NULL)
    return H_MSG_FAIL;
  err = HtsDictKey(ph, 2, key, sizeof(key), NULL);
  if (err != H_MSG_OK)
    return err;
  e = HtsDictFind(dict, key);
  if (e == NULL)
    return HtsOutLongs(ph, 0, NULL, 0);
  /* Confirmed with hrun: an object entry answers 1302 "Specified key does not
     map to a tuple: 'o1'". */
  return HtsDictEmitTuple(ph, 0, e);
}

void HtsOpGetDictTuple(Hproc_handle ph) { HProcFail(ph, HtsGetDictTuple(ph)); }

void HtsOpRemoveDictKey(Hproc_handle proc_handle)
{
  HtsDict* dict = HtsInDict(proc_handle, 0);
  char     key[256];

  if (dict == NULL)
    return;
  HtsKeyText(HtsInCtrl(proc_handle, 1), key, sizeof(key));
  HtsDictRemoveKey(dict, key);
}

void HtsOpSetDictTupleAt(Hproc_handle proc_handle)
{
  HtsDict*    dict = HtsInDict(proc_handle, 0);
  HtsOutElem* elems;
  INT4_8      num = 0;
  INT4_8      index;
  char        key[256];

  if (dict == NULL)
    return;
  HtsKeyText(HtsInCtrl(proc_handle, 1), key, sizeof(key));
  index = HtsElemLong(HtsInCtrl(proc_handle, 2), 0);
  elems = HtsInElems(HtsInCtrl(proc_handle, 3), &num);
  if (elems == NULL || num != 1)
  {
    free(elems);
    return;
  }
  HtsDictSetElemAt(dict, key, index, &elems[0]);
  free(elems);
}

/* copy_dict(DictHandle, GenParamName, GenParamValue, CopiedDictHandle)
 *
 * op_strings.py shows the shipped body comparing "low_level" with "true"/"false"
 * (and reaching the file helpers), but every black box attempt leaves the
 * process, so which parameter combination it demands is still unknown. The copy
 * itself is well defined (a deep copy of every entry), the 'keys' selection
 * follows dict semantics; anything else is rejected. */
void HtsOpCopyDict(Hproc_handle proc_handle)
{
  HtsDict*   dict = HtsInDict(proc_handle, 0);
  char       gen[128];
  HtsOutElem* elems;
  INT4_8     num = 0;
  char**     keys = NULL;
  INT4_8     nkeys = 0;
  HtsDict*   copy;
  HtsHandle* h;

  if (dict == NULL)
    return;
  HtsKeyText(HtsInCtrl(proc_handle, 1), gen, sizeof(gen));
  if (_stricmp(gen, "keys") == 0)
  {
    elems = HtsInElems(HtsInCtrl(proc_handle, 2), &num);
    if (elems != NULL && num > 0)
    {
      INT4_8 i;
      keys = (char**)malloc((size_t)num * sizeof(char*));
      if (keys != NULL)
      {
        for (i = 0; i < num; i++)
          keys[i] = (char*)(elems[i].kind == 2 ? elems[i].s : "");
        nkeys = num;
      }
    }
    free(elems);
  }
  copy = HtsDictCopy(dict, (char const* const*)keys, nkeys);
  free(keys);
  if (copy == NULL)
    return;
  h = HtsHandleNew(HTS_HANDLE_DICT, "dict", "dict", copy);
  if (h == NULL)
  {
    HtsDictDestroy(copy);
    return;
  }
  {
    void* value = h;
    HtsOutOwnedHandles(proc_handle, 0, &value, 1);
  }
}

/* ---- dict queries ------------------------------------------------------- */

/* get_dict_param(DictHandle, GenParamName, Key, GenParamValue)
 *
 * Verified on the shipped runtime (tools/dump_dict_ops.py):
 *   'key_exists'    -> i:1 for a present key, i:0 for a missing one
 *   'key_data_type' -> s:tuple  (also for a nested dict, which is stored as a
 *                                handle inside the tuple)
 * The parameter order is (DictHandle, GenParamName, Key) -- the generic name
 * comes second, see HProto.h. Any other name makes the shipped runtime leave
 * the process; HalconLite answers the empty tuple. */
void HtsOpGetDictParam(Hproc_handle proc_handle)
{
  HtsDict*      dict = HtsInDict(proc_handle, 0);
  HtsDictEntry* e;
  char          gen[128];
  char          key[256];

  if (dict == NULL)
    return;
  HtsKeyText(HtsInCtrl(proc_handle, 1), gen, sizeof(gen));
  HtsKeyText(HtsInCtrl(proc_handle, 2), key, sizeof(key));
  /* Measured with the shipped runtime: 'keys' answers every key in insertion
     order and makes KeyGenParam irrelevant; anything outside these three names
     is #1302, not an empty answer. */
  if (_stricmp(gen, "keys") == 0)
  {
    HProcFail(proc_handle, HtsDictEmitKeys(proc_handle, 0, dict));
    return;
  }
  e = HtsDictFind(dict, key);
  if (_stricmp(gen, "key_exists") == 0)
  {
    INT4_8 v = (e != NULL) ? 1 : 0;
    HtsOutLongs(proc_handle, 0, &v, 1);
    return;
  }
  if (_stricmp(gen, "key_data_type") == 0)
  {
    char const* name = HtsDictEntryDataType(e);
    HtsOutStrings(proc_handle, 0, &name, 1);
    return;
  }
  HProcFail(proc_handle, 1302);
}

/* dict_to_json(DictHandle, GenParamName, GenParamValue, JsonString)
 *
 * Verified: GenParamName is "compact_json"; "true" answers {"k":[1,-2,3]} and
 * "false" the tab indented form. An empty GenParamName makes the shipped
 * runtime leave the process, so it is treated as a failed call here. */
void HtsOpDictToJson(Hproc_handle proc_handle)
{
  HtsDict*    dict = HtsInDict(proc_handle, 0);
  char        gen[128];
  char        val[128];
  char*       json;
  bool        pretty = true;
  char const* out;

  if (dict == NULL)
    return;
  /* Confirmed with hrun: a dict holding object entries answers 1301 "Wrong
     value of control parameter 1", i.e. JSON cannot carry iconic objects. */
  if (HtsDictHasObjects(dict))
  {
    HProcFail(proc_handle, 1301);
    return;
  }
  HtsKeyText(HtsInCtrl(proc_handle, 1), gen, sizeof(gen));
  HtsKeyText(HtsInCtrl(proc_handle, 2), val, sizeof(val));
  if (_stricmp(gen, "compact_json") != 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  if (_stricmp(val, "true") == 0)
    pretty = false;
  else if (_stricmp(val, "false") == 0)
    pretty = true;
  else
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  json = HtsDictToJson(dict, pretty);
  if (json == NULL)
    return;
  out = json;
  HtsOutStrings(proc_handle, 0, &out, 1);
  free(json);
}

/* read_dict(FileName, GenParamName, GenParamValue, DictHandle) and
 * write_dict(DictHandle, FileName, GenParamName, GenParamValue).
 *
 * op_strings.py shows the shipped implementations switching on
 * 'file_type' (auto/hdict/json) and writing a '.hdict' or '.json' file, but the
 * '.hdict' container layout is not recovered yet. Until it is, both operators
 * report a failed call instead of writing a file HalconLite could not read
 * back. */
/* write_dict(DictHandle, FileName, GenParamName, GenParamValue)
 *
 * GenParamName "file_type" accepts "auto" (binary, the default), "hdict" and
 * "json"; the binary layout is byte compatible with the shipped runtime, see
 * dict_file.c. */
static bool HtsFileTypeIsJson(HProcParam const* gen, HProcParam const* val)
{
  char g[64];
  char v[64];

  HtsKeyText(gen, g, sizeof(g));
  HtsKeyText(val, v, sizeof(v));
  if (g[0] == '\0')
    return false;
  if (_stricmp(g, "file_type") != 0)
    return false;
  return _stricmp(v, "json") == 0;
}

static bool HtsWriteTextFile(char const* path, char const* text)
{
  FILE* f = fopen(path, "wb");
  size_t len;

  if (f == NULL)
    return false;
  len = strlen(text);
  if (len > 0 && fwrite(text, 1, len, f) != len)
  {
    fclose(f);
    return false;
  }
  return fclose(f) == 0;
}

static bool HtsFileExists(char const* path)
{
  FILE* f = fopen(path, "rb");

  if (f == NULL)
    return false;
  fclose(f);
  return true;
}

static char* HtsReadWholeFile(char const* path)
{
  FILE* f;
  long  size;
  char* text;

  f = fopen(path, "rb");
  if (f == NULL)
    return NULL;
  if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0)
  {
    fclose(f);
    return NULL;
  }
  rewind(f);
  text = (char*)malloc((size_t)size + 1);
  if (text == NULL)
  {
    fclose(f);
    return NULL;
  }
  if (size > 0 && fread(text, 1, (size_t)size, f) != (size_t)size)
  {
    free(text);
    fclose(f);
    return NULL;
  }
  fclose(f);
  text[size] = '\0';
  return text;
}

void HtsOpWriteDict(Hproc_handle proc_handle)
{
  HtsDict* dict = HtsInDict(proc_handle, 0);
  char     path[512];

  if (dict == NULL)
    return;
  HtsKeyText(HtsInCtrl(proc_handle, 1), path, sizeof(path));
  if (path[0] == '\0')
    return;
  if (HtsFileTypeIsJson(HtsInCtrl(proc_handle, 2), HtsInCtrl(proc_handle, 3)))
  {
    char* text;

    if (HtsDictHasObjects(dict))
    {
      HProcFail(proc_handle, 1301);
      return;
    }
    text = HtsDictToJson(dict, false);
    if (text == NULL)
      return;
    HtsWriteTextFile(path, text);
    free(text);
    return;
  }
  /* The shipped writer serialises object entries by writing the region data of
     every object (build/probe/mix.hdict shows the layout); HalconLite has no
     object serialiser yet, so writing such a dict fails instead of producing a
     file whose object entries would read back as empty tuples. */
  if (HtsDictHasObjects(dict))
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  if (HtsDictWriteFile(dict, path, false) != H_MSG_OK)
    HProcFail(proc_handle, H_MSG_FAIL);
}

/* read_dict(DictHandle, FileName, GenParamName, GenParamValue)
 *
 * Failure codes as reported by the shipped runtime (bin/hrun.exe, build/p5m):
 *   no file at all (after the ".hdict" append)  -> 5200
 *   a file the reader cannot decode             -> 5238
 * Reading a message container as a dict succeeds, the two layouts share
 * everything but the magic. */
void HtsOpReadDict(Hproc_handle proc_handle)
{
  char      name[512];
  char      path[512];
  HtsDict*  dict = NULL;
  HtsHandle* handle;
  void*     value;

  HtsKeyText(HtsInCtrl(proc_handle, 0), name, sizeof(name));
  if (name[0] == '\0')
    return;
  if (HtsFileTypeIsJson(HtsInCtrl(proc_handle, 1), HtsInCtrl(proc_handle, 2)))
  {
    char* text = HtsReadWholeFile(name);
    if (text == NULL)
    {
      HProcFail(proc_handle, H_ERR_FNF);
      return;
    }
    dict = HtsDictFromJson(text, HTS_JSON_ARRAY_TUPLE);
    free(text);
    if (dict == NULL)
    {
      HProcFail(proc_handle, H_ERR_WFF);
      return;
    }
  }
  else
  {
    HtsContainerReadPath(name, "hdict", path, sizeof(path));
    dict = HtsDictReadFile(path, NULL);
    if (dict == NULL)
    {
      HProcFail(proc_handle, HtsFileExists(path) ? H_ERR_WFF : H_ERR_FNF);
      return;
    }
  }
  handle = HtsHandleNew(HTS_HANDLE_DICT, "dict", "dict", dict);
  if (handle == NULL)
  {
    HtsDictDestroy(dict);
    return;
  }
  value = handle;
  HtsOutOwnedHandles(proc_handle, 0, &value, 1);
}

/* json_to_dict(JsonString, GenParamName, GenParamValue, DictHandle)
 *
 * Verified: GenParamName is "convert_json_arrays_to" and the accepted values
 * are "tuple", "dict" and "tuple_if_possible" (json_to_dict({...}) answers a
 * handle in all three cases). */
void HtsOpJsonToDict(Hproc_handle proc_handle)
{
  char        text[4096];
  char        gen[128];
  char        val[128];
  HtsJsonArrayMode mode = HTS_JSON_ARRAY_TUPLE_IF_POSSIBLE;
  HtsDict*    dict;
  HtsHandle*  h;

  HtsKeyText(HtsInCtrl(proc_handle, 0), text, sizeof(text));
  HtsKeyText(HtsInCtrl(proc_handle, 1), gen, sizeof(gen));
  HtsKeyText(HtsInCtrl(proc_handle, 2), val, sizeof(val));
  if (_stricmp(gen, "convert_json_arrays_to") != 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  if (_stricmp(val, "tuple") == 0)
    mode = HTS_JSON_ARRAY_TUPLE;
  else if (_stricmp(val, "dict") == 0)
    mode = HTS_JSON_ARRAY_DICT;
  else if (_stricmp(val, "tuple_if_possible") == 0)
    mode = HTS_JSON_ARRAY_TUPLE_IF_POSSIBLE;
  else
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  dict = HtsDictFromJson(text, mode);
  if (dict == NULL)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  h = HtsHandleNew(HTS_HANDLE_DICT, "dict", "dict", dict);
  if (h == NULL)
  {
    HtsDictDestroy(dict);
    return;
  }
  {
    void* value = h;
    HtsOutOwnedHandles(proc_handle, 0, &value, 1);
  }
}

/* get_dict_object(Object, DictHandle, Key) / set_dict_object(Object,
 * DictHandle, Key)
 *
 * Recovered from halcon.dll CGetDictObject @0xd67880 / CSetDictObject
 * @0xd67600 plus black box runs with bin/hrun.exe:
 *
 *   key             exactly one element, kind long or string. A tuple of two
 *                   keys answers 1402, a real answers 1302 ("Specified
 *                   dictionary key is not a string or an integer, but a real").
 *   missing key     1302, extended "Specified key not found: '%s'"
 *   tuple entry     1302, extended "Specified key does not map to an object"
 *   object entry    1302 for get_dict_tuple ("does not map to a tuple")
 *   key_data_type   answers "object" for these entries
 *   overwriting     set_dict_object replaces a tuple entry and vice versa
 *   lifetime        the entry keeps its objects alive after clear_obj, so a
 *                   reference is taken on store and handed out on load
 *
 * A dict entry holds ONE Hobject handle, which may itself stand for an object
 * tuple (set_dict_object(Two,...) with Two built by concat_obj, then
 * count_obj(get_dict_object(...)) answers 2).
 */
static Herror HtsGetDictObject(Hproc_handle ph)
{
  HtsDict* dict = HtsInDict(ph, 0);
  HtsDictEntry* e;
  char key[256];
  Hkey out = NULL;
  Herror err;

  if (dict == NULL)
    return H_MSG_FAIL;
  err = HtsDictKey(ph, 2, key, sizeof(key), NULL);
  if (err != H_MSG_OK)
    return err;
  e = HtsDictFind(dict, key);
  if (e == NULL || e->kind != HTS_DICT_ENTRY_OBJECT || e->num_objects != 1)
    return HTS_ERR_WRONG_CTRL_PAR;
  err = DBObjectRetain(ph, e->objects[0], &out);
  if (err != H_MSG_OK || out == NULL)
    return HTS_ERR_WRONG_CTRL_PAR;
  err = HProcSetOutObjHandle(ph, 1, out);
  if (err != H_MSG_OK)
    DBObjectRelease(ph, out);
  return err;
}

void HtsOpGetDictObject(Hproc_handle ph) { HProcFail(ph, HtsGetDictObject(ph)); }

static Herror HtsSetDictObject(Hproc_handle ph)
{
  HtsDict* dict = HtsInDict(ph, 0);
  HProcInstance* inst = (HProcInstance*)ph;
  char key[256];
  bool key_is_int;
  Hkey obj;
  Herror err;

  if (dict == NULL || inst == NULL || inst->ctx == NULL)
    return H_MSG_FAIL;
  err = HtsDictKey(ph, 2, key, sizeof(key), &key_is_int);
  if (err != H_MSG_OK)
    return err;
  obj = HProcInObjHandle(inst->ctx, 1);
  if (obj == NULL)
    return HTS_ERR_WRONG_CTRL_PAR;
  return HtsDictSetObjects(dict, key, key_is_int, &obj, 1) ? H_MSG_OK : H_MSG_FAIL;
}

void HtsOpSetDictObject(Hproc_handle ph) { HProcFail(ph, HtsSetDictObject(ph)); }

/* ---- generic handle operators ------------------------------------------- */

void HtsOpClearHandle(Hproc_handle proc_handle)
{
  HProcParam* slot = HtsInCtrl(proc_handle, 0);
  void*       h    = HtsHandleOf(slot);

  if (slot == NULL || h == NULL)
    return;
  HtsHandleForceDestroy((HtsHandle*)h);
  HtsHandleReleaseHandle((HtsHandle*)h);

  /* clear_handle empties the caller's variable in place. The tuple arrives by
     value but its elem pointer still addresses the caller's storage, so the
     cleared pointer has to be written through elem as well. */
  if (slot->capacity == 0)
  {
    slot->value.p = NULL;
    if (slot->elem.p != NULL)
      ((Hcpar*)slot->elem.p)->par.h = NULL;
  }
  else if (slot->elem.p != NULL)
  {
    ((void**)slot->elem.p)[0] = NULL;
  }
}

void HtsOpHandleToInteger(Hproc_handle proc_handle)
{
  void*  h = HtsHandleOf(HtsInCtrl(proc_handle, 0));
  INT4_8 v;

  if (h == NULL)
    return;
  v = HtsHandleToInt(h);
  HtsOutLongs(proc_handle, 0, &v, 1);
}

void HtsOpIntegerToHandle(Hproc_handle proc_handle)
{
  INT4_8 v;
  void*  h;

  v = HtsElemLong(HtsInCtrl(proc_handle, 0), 0);
  h = HtsHandleFromInt(v);
  if (h == NULL)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  HtsOutHandles(proc_handle, 0, &h, 1);
}

void HtsOpTupleIsValidHandle(Hproc_handle proc_handle)
{
  HProcParam* p = HtsInCtrl(proc_handle, 0);
  INT4_8      n;
  INT4_8      i;
  INT4_8*     out;

  if (p == NULL)
    return;
  n = p->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  out = (INT4_8*)malloc((size_t)n * sizeof(INT4_8));
  if (out == NULL)
    return;
  for (i = 0; i < n; i++)
  {
    void* h = (p->type == 16)
                  ? ((p->capacity == 0) ? p->value.p : ((void**)p->elem.p)[i])
                  : NULL;
    out[i] = HtsHandleValid(h) ? 1 : 0;
  }
  HtsOutLongs(proc_handle, 0, out, n);
  free(out);
}

typedef struct HtsSerializedItem
{
  unsigned char* data;
  size_t         size;
} HtsSerializedItem;

void HtsSerializedDestroy(void* data)
{
  HtsSerializedItem* item = (HtsSerializedItem*)data;

  if (item == NULL)
    return;
  free(item->data);
  free(item);
}

static void HtsSerializedTempPath(char* out, size_t size)
{
  static unsigned long counter;

  counter++;
  snprintf(out, size, "hts-serialized-%lu-%lu.tmp",
           (unsigned long)GetCurrentProcessId(), counter);
}

void HtsOpSerializeHandle(Hproc_handle proc_handle)
{
  void*         handle = HtsHandleOf(HtsInCtrl(proc_handle, 0));
  HtsDict const* dict = (HtsDict const*)HtsHandleDictData(handle);
  char           path[128];
  FILE*          fp;
  HtsSerializedItem* item;
  HtsHandle*     out;

  if (dict == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  HtsSerializedTempPath(path, sizeof path);
  if (HtsDictWriteFile(dict, path,
                       HtsHandleKindOf((HtsHandle*)handle) == HTS_HANDLE_MESSAGE) !=
      H_MSG_OK)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  item = (HtsSerializedItem*)calloc(1, sizeof(*item));
  fp = fopen(path, "rb");
  if (item == NULL || fp == NULL)
  {
    free(item);
    if (fp != NULL) fclose(fp);
    remove(path);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  fseek(fp, 0, SEEK_END);
  item->size = (size_t)ftell(fp);
  fseek(fp, 0, SEEK_SET);
  item->data = (unsigned char*)malloc(item->size);
  if (item->data == NULL || fread(item->data, 1, item->size, fp) != item->size)
  {
    HtsSerializedDestroy(item);
    fclose(fp);
    remove(path);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  fclose(fp);
  remove(path);
  out = HtsHandleNew(HTS_HANDLE_SERIALIZED_ITEM, "serialized_item",
                     "serialized_item", item);
  if (out == NULL)
  {
    HtsSerializedDestroy(item);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  {
    void* value = out;
    HtsOutOwnedHandles(proc_handle, 0, &value, 1);
  }
}

void HtsOpDeserializeHandle(Hproc_handle proc_handle)
{
  void*            handle = HtsHandleOf(HtsInCtrl(proc_handle, 0));
  HtsSerializedItem* item = (HtsSerializedItem*)HtsHandleData(
      handle, HTS_HANDLE_SERIALIZED_ITEM);
  char             path[128];
  FILE*            fp;
  HtsDict*         dict;
  bool             is_message = false;
  HtsHandle*       out;

  if (item == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  HtsSerializedTempPath(path, sizeof path);
  fp = fopen(path, "wb");
  if (fp == NULL || fwrite(item->data, 1, item->size, fp) != item->size)
  {
    if (fp != NULL) fclose(fp);
    remove(path);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  fclose(fp);
  dict = HtsDictReadFile(path, &is_message);
  remove(path);
  if (dict == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  out = HtsHandleNew(is_message ? HTS_HANDLE_MESSAGE : HTS_HANDLE_DICT,
                     is_message ? "message" : "dict", is_message ? "message" : "dict",
                     dict);
  if (out == NULL)
  {
    HtsDictDestroy(dict);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  {
    void* value = out;
    HtsOutOwnedHandles(proc_handle, 0, &value, 1);
  }
}

/* get_handle_param(Handle, GenParamName, Key, GenParamValue)
 *
 * The generic form of get_dict_param. HDevelop's handle inspector uses 'keys'
 * to enumerate a dict, then 'key_data_type' and get_handle_tuple/object for
 * each entry. */
void HtsOpGetHandleParam(Hproc_handle proc_handle)
{
  void*  handle = HtsHandleOf(HtsInCtrl(proc_handle, 0));
  char   gen[128];
  char   key[256];

  if (handle == NULL)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  HtsKeyText(HtsInCtrl(proc_handle, 1), gen, sizeof(gen));
  HtsKeyText(HtsInCtrl(proc_handle, 2), key, sizeof(key));
  {
    HtsDict*      dict = (HtsDict*)HtsHandleData(handle, HTS_HANDLE_DICT);
    HtsDictEntry* e = (dict != NULL) ? HtsDictFind(dict, key) : NULL;

    if (_stricmp(gen, "keys") == 0)
    {
      if (dict == NULL)
        HtsOutLongs(proc_handle, 0, NULL, 0);
      else
        HProcFail(proc_handle, HtsDictEmitKeys(proc_handle, 0, dict));
      return;
    }
    if (_stricmp(gen, "key_exists") == 0)
    {
      INT4_8 v = (e != NULL) ? 1 : 0;
      HtsOutLongs(proc_handle, 0, &v, 1);
      return;
    }
    if (_stricmp(gen, "key_data_type") == 0)
    {
      char const* name = HtsDictEntryDataType(e);
      HtsOutStrings(proc_handle, 0, &name, 1);
      return;
    }
  }
  HtsOutLongs(proc_handle, 0, NULL, 0);
}

/* get_handle_tuple(Handle, Key, Tuple): the generic form of get_dict_tuple and
 * verified to answer the same mixed:1|-2|3 for a dict entry. */
void HtsOpGetHandleTuple(Hproc_handle proc_handle)
{
  HtsDict*      dict = HtsInDict(proc_handle, 0);
  HtsDictEntry* e;
  char          key[256];

  if (dict == NULL)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  HtsKeyText(HtsInCtrl(proc_handle, 1), key, sizeof(key));
  e = HtsDictFind(dict, key);
  if (e == NULL)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  /* confirmed with hrun: an object entry answers 1302 here as well */
  if (e->kind != HTS_DICT_ENTRY_TUPLE)
  {
    HProcFail(proc_handle, HTS_ERR_WRONG_CTRL_PAR);
    return;
  }
  HProcFail(proc_handle, HtsDictEmitTuple(proc_handle, 0, e));
}

void HtsOpGetHandleObject(Hproc_handle proc_handle)
{
  HProcFail(proc_handle, HtsGetDictObject(proc_handle));
}