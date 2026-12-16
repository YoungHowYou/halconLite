/*****************************************************************************
 * dict.c -- HALCON dict container
 *****************************************************************************/

#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"
#include "hlib/DBNew.h"

#include "dict.h"

typedef char HtsDictSizeCheck[(sizeof(HtsDict) == 0x38) ? 1 : -1];
typedef char HtsDictHashCheck[(offsetof(HtsDict, hash) == 0x30) ? 1 : -1];
typedef char HtsDictTupleCheck[(offsetof(HtsDictEntry, tuple) == 0x20) ? 1 : -1];
typedef char HtsDictObjectCheck[(offsetof(HtsDictEntry, object) == 0x28) ? 1 : -1];

/* ---- entry helpers ------------------------------------------------------ */

/* Releasing an object entry drops one reference of every handle. The shipped
   dict does the same when an entry is overwritten, removed or the dict dies. */
static void HtsDictFreeObjects(Hkey* objects, INT4_8 num)
{
  INT4_8 i;

  if (objects == NULL)
    return;
  for (i = 0; i < num; i++)
    if (objects[i] != NULL)
      DBObjectRelease(NULL, objects[i]);
  free(objects);
}

extern Hproc_handle HTSProcHandle(void);
extern Herror HXAlloc(Hproc_handle proc, size_t size, void* out);
extern Herror HctCreateArray(Hproc_handle proc, HProcParam* t,
                             int elem_type, INT4_8 capacity, int memtype);
extern Herror HctSetL(Hproc_handle proc, HProcParam* t, INT4_8 idx,
                      INT4_8 value, Herror* err);
extern Herror HctSetD(Hproc_handle proc, HProcParam* t, INT4_8 idx,
                      double value, Herror* err);
extern Herror HctSetS(Hproc_handle proc, HProcParam* t, INT4_8 idx,
                      char const* value, Herror* err);
extern Herror HctSetH(Hproc_handle proc, HProcParam* t, INT4_8 idx,
                      void* value, Herror* err);
extern Hphandle HHandleCopy(Hphandle handle);
extern Herror HctFree(Hproc_handle proc, HProcParam* t);
extern Herror HctFreeArray(Hproc_handle proc, HProcParam* t);
extern Herror HctCopy(Hproc_handle proc, HProcParam** out,
                      HProcParam const* src, int memtype);

static HtsDictEntry* HtsDictEntryFromLink(HtsDictLink const* link)
{
  return (HtsDictEntry*)((char*)link - offsetof(HtsDictEntry, pred));
}

static HtsDictLink* HtsDictLinkOf(HtsDictEntry* e)
{
  return (HtsDictLink*)&e->pred;
}

static HtsDictLink* HtsDictSentinel(HtsDict const* dict)
{
  return (HtsDictLink*)&dict->root.head;
}

HtsDictEntry* HtsDictFirst(HtsDict const* dict)
{
  if (dict == NULL || dict->root.first == NULL)
    return NULL;
  return HtsDictEntryFromLink(dict->root.first);
}

HtsDictEntry* HtsDictNext(HtsDict const* dict, HtsDictEntry const* e)
{
  if (e == NULL || e->next == HtsDictSentinel(dict))
    return NULL;
  return HtsDictEntryFromLink(e->next);
}

static int HtsDictTupleType(HtsOutElem const* elems, INT4_8 num)
{
  static int const kinds[] = {1, 2, 4, 16};
  INT4_8 i;

  if (num == 0)
    return HPROC_PARAM_TYPE_MIXED;
  for (i = 1; i < num; i++)
    if (elems[i].kind != elems[0].kind)
      return HPROC_PARAM_TYPE_MIXED;
  return kinds[elems[0].kind];
}

static HProcParam* HtsDictTupleNew(HtsOutElem const* elems, INT4_8 num)
{
  HProcParam source;
  HProcParam* tuple = NULL;
  Herror err;
  INT4_8 i;

  memset(&source, 0, sizeof(source));
  source.elem.p = &source;
  err = HctCreateArray(HTSProcHandle(), &source, HtsDictTupleType(elems, num), num, 4);
  for (i = 0; err == H_MSG_OK && i < num; i++)
  {
    switch (elems[i].kind)
    {
      case 0: err = HctSetL(HTSProcHandle(), &source, i, elems[i].l, &err); break;
      case 1: err = HctSetD(HTSProcHandle(), &source, i, elems[i].d, &err); break;
      case 2: err = HctSetS(HTSProcHandle(), &source, i,
                            elems[i].s != NULL ? elems[i].s : "", &err); break;
      default: err = HctSetH(HTSProcHandle(), &source, i,
                             elems[i].h, &err); break;
    }
  }
  if (err == H_MSG_OK)
    err = HctCopy(HTSProcHandle(), &tuple, &source, 4);
  (void)HctFreeArray(HTSProcHandle(), &source);
  return err == H_MSG_OK ? tuple : NULL;
}

static bool HtsDictInitKey(HtsDictEntry* e, char const* key, bool key_is_int)
{
  size_t len = strlen(key) + 1;

  e->key = (char*)malloc(len);
  if (e->key == NULL)
    return false;
  memcpy(e->key, key, len);
  e->key_is_int = key_is_int;
  e->key_view.type = key_is_int ? HPROC_PARAM_TYPE_LONG : HPROC_PARAM_TYPE_STRING;
  e->key_view.par.l = key_is_int ? (INT4_8)_strtoi64(key, NULL, 10)
                                 : (INT4_8)e->key;
  return true;
}

static void HtsDictClearValue(HtsDictEntry* e)
{
  if (e->tuple != NULL)
    (void)HctFree(HTSProcHandle(), e->tuple);
  e->tuple = NULL;
  e->num = 0;
  HtsDictFreeObjects(e->objects, e->num_objects);
  if (e->num_objects > 1 && e->object != NULL)
    (void)DBDelTuple(NULL, e->object);
  e->objects = NULL;
  e->num_objects = 0;
  e->object = NULL;
}

static void HtsDictFreeEntry(HtsDictEntry* e)
{
  HtsDictClearValue(e);
  free(e->key);
  free(e);
}

static void HtsDictAppend(HtsDict* dict, HtsDictEntry* e)
{
  e->pred = dict->root.head;
  e->next = HtsDictSentinel(dict);
  dict->root.tail->next = HtsDictLinkOf(e);
  dict->root.head = HtsDictLinkOf(e);
  dict->root.tail = HtsDictLinkOf(e);
  dict->count++;
}

HtsDict* HtsDictNew(void)
{
  HtsDict* dict = (HtsDict*)calloc(1, sizeof(HtsDict));

  if (dict != NULL)
  {
    dict->root.head = (HtsDictLink*)&dict->root.first;
    dict->root.tail = HtsDictSentinel(dict);
  }
  return dict;
}

void HtsDictDestroy(void* data)
{
  HtsDict*      dict = (HtsDict*)data;
  HtsDictEntry* e;

  if (dict == NULL)
    return;
  e = HtsDictFirst(dict);
  while (e != NULL)
  {
    HtsDictEntry* next = HtsDictNext(dict, e);
    HtsDictFreeEntry(e);
    e = next;
  }
  free(dict);
}

HtsDictEntry* HtsDictFind(HtsDict* dict, char const* key)
{
  HtsDictEntry* e;

  if (dict == NULL || key == NULL)
    return NULL;
  for (e = HtsDictFirst(dict); e != NULL; e = HtsDictNext(dict, e))
    if (strcmp(e->key, key) == 0)
      return e;
  return NULL;
}

bool HtsDictSetTuple(HtsDict* dict, char const* key, HtsOutElem const* elems,
                     INT4_8 num)
{
  return HtsDictSetTupleKind(dict, key, false, elems, num);
}

static bool HtsDictStoreTuple(HtsDict* dict, char const* key, bool key_is_int,
                              HProcParam* tuple)
{
  HtsDictEntry* e;

  e = HtsDictFind(dict, key);
  if (e != NULL)
  {
    HtsDictClearValue(e);
    e->tuple = tuple;
    e->kind = HTS_DICT_ENTRY_TUPLE;
    e->num = tuple->num;
    e->key_is_int = key_is_int;
    e->key_view.type = key_is_int ? HPROC_PARAM_TYPE_LONG : HPROC_PARAM_TYPE_STRING;
    return true;
  }
  e = (HtsDictEntry*)calloc(1, sizeof(HtsDictEntry));
  if (e == NULL || !HtsDictInitKey(e, key, key_is_int))
  {
    free(e);
    (void)HctFree(HTSProcHandle(), tuple);
    return false;
  }
  e->tuple = tuple;
  e->kind = HTS_DICT_ENTRY_TUPLE;
  e->num = tuple->num;
  HtsDictAppend(dict, e);
  return true;
}

bool HtsDictSetTupleKind(HtsDict* dict, char const* key, bool key_is_int,
                         HtsOutElem const* elems, INT4_8 num)
{
  HProcParam* tuple;

  if (dict == NULL || key == NULL)
    return false;
  tuple = HtsDictTupleNew(elems, num);
  if (tuple == NULL)
    return false;
  return HtsDictStoreTuple(dict, key, key_is_int, tuple);
}

bool HtsDictSetHctuple(HtsDict* dict, char const* key, bool key_is_int,
                       HProcParam const* source)
{
  HProcParam* tuple = NULL;

  if (dict == NULL || key == NULL || source == NULL)
    return false;
  if (HctCopy(HTSProcHandle(), &tuple, source, 4) != H_MSG_OK)
    return false;
  return HtsDictStoreTuple(dict, key, key_is_int, tuple);
}

bool HtsDictTupleElem(HProcParam const* tuple, INT4_8 index,
                      HtsOutElem* value)
{
  void const* raw;
  int type;

  if (tuple == NULL || value == NULL || index < 0 || index >= tuple->num)
    return false;
  memset(value, 0, sizeof(*value));
  type = tuple->type;
  raw = tuple->capacity == 0 ? (void const*)&tuple->value : tuple->elem.p;
  if (type == HPROC_PARAM_TYPE_MIXED)
  {
    Hcpar const* mixed = (Hcpar const*)raw + index;
    type = mixed->type;
    raw = &mixed->par;
  }
  else if (tuple->capacity != 0)
    raw = (char const*)raw + index * sizeof(INT4_8);
  switch (type)
  {
    case HPROC_PARAM_TYPE_DOUBLE:
      value->kind = 1;
      value->d = *(double const*)raw;
      break;
    case HPROC_PARAM_TYPE_STRING:
      value->kind = 2;
      value->s = *(char* const*)raw;
      break;
    case HPROC_PARAM_TYPE_HANDLE:
      value->kind = 3;
      value->h = *(void* const*)raw;
      break;
    default:
      value->kind = 0;
      value->l = *(INT4_8 const*)raw;
      break;
  }
  return true;
}

Herror HtsDictEmitTuple(Hproc_handle proc_handle, int par,
                        HtsDictEntry const* entry)
{
  extern Herror HctCopyArray(Hproc_handle proc, HProcParam* dst,
                             HProcParam* src, int mode);
  extern Herror HctConvert2Mixed(Hproc_handle proc, HProcParam* t, int mode);
  HProcParam* slot;
  Herror err;

  if (entry == NULL || entry->kind != HTS_DICT_ENTRY_TUPLE)
    return 1302;
  slot = HtsOutCtrl(proc_handle, par);
  if (slot == NULL)
    return H_MSG_FAIL;
  err = HctCopyArray(proc_handle, slot, entry->tuple, 1);
  if (err == H_MSG_OK && slot->num > 1)
    err = HctConvert2Mixed(proc_handle, slot, 1);
  return err;
}

/* Store iconic objects under `key`. Every handle gains one reference through
   DBRetainObject (the shipped 0x76f500 helper), so both the dict and the
   caller own the object. */
bool HtsDictSetObjects(HtsDict* dict, char const* key, bool key_is_int,
                       Hkey const* objects, INT4_8 num)
{
  HtsDictEntry* e;
  Hkey*         refs;
  Hkey          object = NULL;
  INT4_8        i;

  if (dict == NULL || key == NULL || num < 0)
    return false;

  refs = NULL;
  if (num > 0)
  {
    refs = (Hkey*)calloc((size_t)num, sizeof(Hkey));
    if (refs == NULL)
      return false;
    for (i = 0; i < num; i++)
    {
      if (DBObjectRetain(NULL, objects[i], &refs[i]) != H_MSG_OK)
      {
        HtsDictFreeObjects(refs, i);
        return false;
      }
    }
    if (num == 1)
      object = refs[0];
    else if (DBStoreTuple(NULL, refs, num, &object) != H_MSG_OK)
    {
      HtsDictFreeObjects(refs, num);
      return false;
    }
  }

  e = HtsDictFind(dict, key);
  if (e != NULL)
  {
    HtsDictClearValue(e);
    e->kind = HTS_DICT_ENTRY_OBJECT;
    e->objects = refs;
    e->num_objects = num;
    e->object = object;
    e->key_is_int = key_is_int;
    e->key_view.type = key_is_int ? HPROC_PARAM_TYPE_LONG : HPROC_PARAM_TYPE_STRING;
    return true;
  }

  e = (HtsDictEntry*)calloc(1, sizeof(HtsDictEntry));
  if (e == NULL || !HtsDictInitKey(e, key, key_is_int))
  {
    free(e);
    HtsDictFreeObjects(refs, num);
    if (num > 1 && object != NULL)
      (void)DBDelTuple(NULL, object);
    return false;
  }
  e->kind = HTS_DICT_ENTRY_OBJECT;
  e->objects = refs;
  e->num_objects = num;
  e->object = object;
  HtsDictAppend(dict, e);
  return true;
}

char const* HtsDictEntryDataType(HtsDictEntry const* entry)
{
  if (entry == NULL)
    return "";
  return entry->kind == HTS_DICT_ENTRY_OBJECT ? "object" : "tuple";
}

bool HtsDictHasObjects(HtsDict const* dict)
{
  HtsDictEntry const* e;

  if (dict == NULL)
    return false;
  for (e = HtsDictFirst(dict); e != NULL; e = HtsDictNext(dict, e))
    if (e->kind == HTS_DICT_ENTRY_OBJECT)
      return true;
  return false;
}

bool HtsDictSetElemAt(HtsDict* dict, char const* key, INT4_8 index,
                      HtsOutElem const* value)
{
  HtsDictEntry* e = HtsDictFind(dict, key);
  Herror err = H_MSG_OK;

  if (e == NULL || e->kind != HTS_DICT_ENTRY_TUPLE || e->tuple == NULL ||
      index < 0 || index >= e->num || value == NULL)
    return false;
  switch (value->kind)
  {
    case 1:
      err = HctSetD(HTSProcHandle(), e->tuple, index, value->d, &err);
      break;
    case 2:
      err = HctSetS(HTSProcHandle(), e->tuple, index,
                    value->s != NULL ? value->s : "", &err);
      break;
    case 3:
      err = HctSetH(HTSProcHandle(), e->tuple, index, value->h, &err);
      break;
    default:
      err = HctSetL(HTSProcHandle(), e->tuple, index, value->l, &err);
      break;
  }
  return err == H_MSG_OK;
}

bool HtsDictRemoveKey(HtsDict* dict, char const* key)
{
  HtsDictEntry* e;

  if (dict == NULL || key == NULL)
    return false;
  e = HtsDictFind(dict, key);
  if (e == NULL)
    return false;
  if (e->pred == (HtsDictLink*)&dict->root.first)
    dict->root.first = e->next;
  else
    e->pred->next = e->next;
  e->next->pred = e->pred;
  if (dict->root.tail == HtsDictLinkOf(e))
    dict->root.tail = e->next == HtsDictSentinel(dict) ? e->pred : e->next;
  HtsDictFreeEntry(e);
  dict->count--;
  if (dict->count == 0)
  {
    dict->root.head = (HtsDictLink*)&dict->root.first;
    dict->root.first = NULL;
    dict->root.tail = HtsDictSentinel(dict);
  }
  return true;
}

char** HtsDictKeyList(HtsDict const* dict, INT4_8* count)
{
  char**        list;
  HtsDictEntry* e;
  INT4_8        i = 0;

  if (count != NULL)
    *count = 0;
  if (dict == NULL || dict->count == 0)
    return NULL;
  list = (char**)malloc((size_t)dict->count * sizeof(char*));
  if (list == NULL)
    return NULL;
  for (e = HtsDictFirst(dict); e != NULL; e = HtsDictNext(dict, e))
    list[i++] = e->key;
  if (count != NULL)
    *count = i;
  return list;
}

Herror HtsDictEmitKeys(Hproc_handle proc_handle, int par, HtsDict const* dict)
{
  HProcParam* slot = HtsOutCtrl(proc_handle, par);
  HtsDictEntry const* e;
  INT4_8 i = 0;
  int type = HPROC_PARAM_TYPE_LONG;
  Herror err;

  if (slot == NULL || dict == NULL)
    return H_MSG_FAIL;
  for (e = HtsDictFirst(dict); e != NULL; e = HtsDictNext(dict, e))
  {
    int key_type = e->key_is_int ? HPROC_PARAM_TYPE_LONG : HPROC_PARAM_TYPE_STRING;
    if (i == 0)
      type = key_type;
    else if (type != key_type)
      type = HPROC_PARAM_TYPE_MIXED;
    i++;
  }
  if (dict->count > 1)
    type = HPROC_PARAM_TYPE_MIXED;
  err = HctCreateArray(proc_handle, slot, type, dict->count, 1);
  for (i = 0, e = HtsDictFirst(dict); err == H_MSG_OK && e != NULL;
       i++, e = HtsDictNext(dict, e))
  {
    if (e->key_is_int)
      err = HctSetL(proc_handle, slot, i, e->key_view.par.l, &err);
    else
      err = HctSetS(proc_handle, slot, i, e->key, &err);
  }
  return err;
}

static void HtsDictCopyEntry(HtsDict* copy, HtsDictEntry const* e)
{
  if (e->kind == HTS_DICT_ENTRY_OBJECT)
    HtsDictSetObjects(copy, e->key, e->key_is_int, e->objects, e->num_objects);
  else
    HtsDictSetHctuple(copy, e->key, e->key_is_int, e->tuple);
}

HtsDict* HtsDictCopy(HtsDict const* dict, char const* const* keys, INT4_8 nkeys)
{
  HtsDict*      copy;
  HtsDictEntry* e;

  copy = HtsDictNew();
  if (copy == NULL || dict == NULL)
    return copy;
  if (keys == NULL || nkeys <= 0)
  {
    for (e = HtsDictFirst(dict); e != NULL; e = HtsDictNext(dict, e))
      HtsDictCopyEntry(copy, e);
    return copy;
  }
  {
    INT4_8 i;
    for (i = 0; i < nkeys; i++)
    {
      e = HtsDictFind((HtsDict*)dict, keys[i]);
      if (e != NULL)
        HtsDictCopyEntry(copy, e);
    }
  }
  return copy;
}

/* ---- JSON ---------------------------------------------------------------- *
 *
 * Verified character for character on the shipped runtime
 * (tools/dump_dict_ops.py, dict_to_json(Dict, 'compact_json', 'true'|'false')):
 *
 *   compact  {"k":[1,-2,3],"s":"hi"}        {"e":[]}      {}
 *   pretty   {\n\t"k":\t[1, -2, 3],\n\t"s":\t"hi"\n}      {\n}
 *   nested   {"sub":{"x":5}}   pretty {\n\t"sub":\t{\n\t\t"x":\t5\n\t}\n}
 *   numbers  %.15g of the double value, so 3.0 -> 3, 0.1+0.2 -> 0.3 and a long
 *            above 2^53 -> 9.00719925474099e+15
 *   keys     insertion order
 *
 ****************************************************************************/

typedef struct
{
  char*  buf;
  size_t used;
  size_t cap;
} HtsJson;

static void HtsJsonPut(HtsJson* js, char const* text)
{
  size_t len = strlen(text);

  if (js->used + len + 1 > js->cap)
  {
    size_t cap = js->cap != 0 ? js->cap : 256;
    char*  buf;
    while (cap < js->used + len + 1)
      cap *= 2;
    buf = (char*)realloc(js->buf, cap);
    if (buf == NULL)
      return;
    js->buf = buf;
    js->cap = cap;
  }
  memcpy(js->buf + js->used, text, len);
  js->used += len;
  js->buf[js->used] = '\0';
}

static void HtsJsonIndent(HtsJson* js, int depth)
{
  int i;

  for (i = 0; i < depth; i++)
    HtsJsonPut(js, "\t");
}

static void HtsJsonString(HtsJson* js, char const* text)
{
  char const* p;

  HtsJsonPut(js, "\"");
  for (p = text; p != NULL && *p != '\0'; p++)
  {
    char one[3];
    switch (*p)
    {
      case '"':
        HtsJsonPut(js, "\\\"");
        break;
      case '\\':
        HtsJsonPut(js, "\\\\");
        break;
      case '\n':
        HtsJsonPut(js, "\\n");
        break;
      case '\r':
        HtsJsonPut(js, "\\r");
        break;
      case '\t':
        HtsJsonPut(js, "\\t");
        break;
      default:
        one[0] = *p;
        one[1] = '\0';
        HtsJsonPut(js, one);
        break;
    }
  }
  HtsJsonPut(js, "\"");
}

static void HtsJsonNumber(HtsJson* js, HtsOutElem const* v)
{
  char num[64];

  if (v->kind == 1)
    snprintf(num, sizeof(num), "%.15g", v->d);
  else if (v->kind == 3)
    snprintf(num, sizeof(num), "null");
  else
    snprintf(num, sizeof(num), "%.15g", (double)v->l);
  HtsJsonPut(js, num);
}

static void HtsJsonValue(HtsJson* js, HtsOutElem const* v, bool pretty,
                         int depth);

static void HtsJsonDictBody(HtsJson* js, HtsDict const* dict, bool pretty,
                            int depth)
{
  HtsDictEntry const* e;

  HtsJsonPut(js, "{");
  for (e = HtsDictFirst(dict); e != NULL; e = HtsDictNext(dict, e))
  {
    HtsOutElem value;
    INT4_8 i;

    if (pretty)
    {
      HtsJsonPut(js, "\n");
      HtsJsonIndent(js, depth);
    }
    else if (e != HtsDictFirst(dict))
      HtsJsonPut(js, ",");
    HtsJsonString(js, e->key);
    HtsJsonPut(js, pretty ? ":\t" : ":");
    if (e->num == 1)
    {
      if (HtsDictTupleElem(e->tuple, 0, &value))
        HtsJsonValue(js, &value, pretty, depth);
      continue;
    }
    HtsJsonPut(js, "[");
    for (i = 0; i < e->num; i++)
    {
      if (i > 0)
        HtsJsonPut(js, pretty ? ", " : ",");
      if (HtsDictTupleElem(e->tuple, i, &value))
        HtsJsonValue(js, &value, pretty, depth);
    }
    HtsJsonPut(js, "]");
    if (pretty && HtsDictNext(dict, e) != NULL)
      HtsJsonPut(js, ",");
  }
  if (pretty)
  {
    HtsJsonPut(js, "\n");
    HtsJsonIndent(js, depth > 0 ? depth - 1 : 0);
  }
  HtsJsonPut(js, "}");
}

static void HtsJsonValue(HtsJson* js, HtsOutElem const* v, bool pretty,
                         int depth)
{
  if (v->kind == 2)
  {
    HtsJsonString(js, v->s != NULL ? v->s : "");
    return;
  }
  if (v->kind == 3)
  {
    HtsDict const* sub = (HtsDict const*)HtsHandleData(v->h, HTS_HANDLE_DICT);
    if (sub != NULL)
    {
      HtsJsonDictBody(js, sub, pretty, depth + 1);
      return;
    }
  }
  HtsJsonNumber(js, v);
}

char* HtsDictToJson(HtsDict const* dict, bool pretty)
{
  HtsJson js;

  memset(&js, 0, sizeof(js));
  if (dict == NULL)
  {
    HtsJsonPut(&js, pretty ? "{\n}" : "{}");
    return js.buf;
  }
  HtsJsonDictBody(&js, dict, pretty, 1);
  return js.buf;
}

/* ---- JSON parsing ------------------------------------------------------- */

typedef struct
{
  char const* p;
  bool        ok;
  HtsJsonArrayMode mode;
} HtsJsonReader;

static void HtsJsonSkipWs(HtsJsonReader* r)
{
  while (*r->p == ' ' || *r->p == '\t' || *r->p == '\n' || *r->p == '\r')
    r->p++;
}

static bool HtsJsonParseValue(HtsJsonReader* r, HtsOutElem* out);

static char* HtsJsonReadString(HtsJsonReader* r)
{
  HtsJson buf;
  char    one[2];

  memset(&buf, 0, sizeof(buf));
  HtsJsonPut(&buf, "");
  if (*r->p != '"')
  {
    r->ok = false;
    return buf.buf;
  }
  r->p++;
  while (*r->p != '\0' && *r->p != '"')
  {
    char c = *r->p++;

    if (c == '\\')
    {
      char e = *r->p++;
      switch (e)
      {
        case 'n':
          c = '\n';
          break;
        case 't':
          c = '\t';
          break;
        case 'r':
          c = '\r';
          break;
        case 'b':
          c = '\b';
          break;
        case 'f':
          c = '\f';
          break;
        case 'u':
        {
          int i;
          for (i = 0; i < 4 && *r->p != '\0'; i++)
            r->p++;
          c = '?';
          break;
        }
        case '\0':
          r->ok = false;
          return buf.buf;
        default:
          c = e;
          break;
      }
    }
    one[0] = c;
    one[1] = '\0';
    HtsJsonPut(&buf, one);
  }
  if (*r->p != '"')
  {
    r->ok = false;
    return buf.buf;
  }
  r->p++;
  return buf.buf;
}

static HtsDict* HtsJsonParseObject(HtsJsonReader* r);

static bool HtsJsonParseArray(HtsJsonReader* r, HtsOutElem* out)
{
  HtsOutElem* elems = NULL;
  INT4_8      num = 0;
  INT4_8      cap = 0;

  r->p++; /* '[' */
  HtsJsonSkipWs(r);
  while (*r->p != '\0' && *r->p != ']')
  {
    HtsOutElem v;
    if (!HtsJsonParseValue(r, &v))
    {
      free(elems);
      return false;
    }
    if (num == cap)
    {
      INT4_8      ncap = cap != 0 ? cap * 2 : 8;
      HtsOutElem* np = (HtsOutElem*)realloc(elems, (size_t)ncap * sizeof(HtsOutElem));
      if (np == NULL)
      {
        free(elems);
        r->ok = false;
        return false;
      }
      elems = np;
      cap = ncap;
    }
    elems[num++] = v;
    HtsJsonSkipWs(r);
    if (*r->p == ',')
    {
      r->p++;
      HtsJsonSkipWs(r);
    }
  }
  if (*r->p != ']')
  {
    free(elems);
    r->ok = false;
    return false;
  }
  r->p++;

  if (r->mode == HTS_JSON_ARRAY_DICT)
  {
    HtsDict*  sub = HtsDictNew();
    INT4_8    i;
    char      key[32];
    if (sub != NULL)
    {
      for (i = 0; i < num; i++)
      {
        snprintf(key, sizeof(key), "%lld", (long long)i);
        HtsDictSetTuple(sub, key, &elems[i], 1);
        if (elems[i].kind == 3)
          HtsHandleReleaseHandle((HtsHandle*)elems[i].h);
      }
    }
    free(elems);
    if (sub == NULL)
    {
      r->ok = false;
      return false;
    }
    out->kind = 3;
    out->h = HtsHandleNew(HTS_HANDLE_DICT, "dict", "dict", sub);
    return true;
  }
  {
    HtsOutElem* copy = (HtsOutElem*)calloc((size_t)(num > 0 ? num : 1),
                                           sizeof(HtsOutElem));
    INT4_8 i;
    if (copy == NULL)
    {
      free(elems);
      r->ok = false;
      return false;
    }
    for (i = 0; i < num; i++)
    {
      copy[i] = elems[i];
      if (elems[i].kind == 2 && elems[i].s != NULL)
      {
        size_t len = strlen(elems[i].s) + 1;
        char*  dup = (char*)malloc(len);
        if (dup != NULL)
          memcpy(dup, elems[i].s, len);
        copy[i].s = dup;
      }
      else if (elems[i].kind == 3)
        copy[i] = elems[i];
    }
    free(elems);
    out->kind = 4; /* element vector carried by the caller */
    out->l = 0;
    out->d = (double)num;
    out->s = NULL;
    out->h = copy;
    return true;
  }
}

static HtsDict* HtsJsonParseObject(HtsJsonReader* r)
{
  HtsDict* dict = HtsDictNew();

  if (dict == NULL)
    return NULL;
  r->p++; /* '{' */
  HtsJsonSkipWs(r);
  while (*r->p != '\0' && *r->p != '}')
  {
    char*      key = HtsJsonReadString(r);
    HtsOutElem v;

    if (!r->ok || key == NULL)
    {
      free(key);
      HtsDictDestroy(dict);
      r->ok = false;
      return NULL;
    }
    HtsJsonSkipWs(r);
    if (*r->p != ':')
    {
      free(key);
      HtsDictDestroy(dict);
      r->ok = false;
      return NULL;
    }
    r->p++;
    HtsJsonSkipWs(r);
    if (!HtsJsonParseValue(r, &v))
    {
      free(key);
      HtsDictDestroy(dict);
      return NULL;
    }
    if (v.kind == 4)
    {
      INT4_8 num = (INT4_8)v.d;
      HtsDictSetTuple(dict, key, (HtsOutElem const*)v.h, num);
      {
        INT4_8 i;
        HtsOutElem* arr = (HtsOutElem*)v.h;
        for (i = 0; i < num; i++)
        {
          if (arr[i].kind == 2)
            free((void*)arr[i].s);
          else if (arr[i].kind == 3)
            HtsHandleReleaseHandle((HtsHandle*)arr[i].h);
        }
        free(arr);
      }
    }
    else
      HtsDictSetTuple(dict, key, &v, 1);
    if (v.kind == 2)
      free((void*)v.s);
    else if (v.kind == 3)
      HtsHandleReleaseHandle((HtsHandle*)v.h);
    free(key);
    HtsJsonSkipWs(r);
    if (*r->p == ',')
    {
      r->p++;
      HtsJsonSkipWs(r);
    }
  }
  if (*r->p != '}')
  {
    HtsDictDestroy(dict);
    r->ok = false;
    return NULL;
  }
  r->p++;
  return dict;
}

static bool HtsJsonParseValue(HtsJsonReader* r, HtsOutElem* out)
{
  memset(out, 0, sizeof(*out));
  HtsJsonSkipWs(r);
  switch (*r->p)
  {
    case '{':
    {
      HtsDict* sub = HtsJsonParseObject(r);
      if (sub == NULL)
        return false;
      out->kind = 3;
      out->h = HtsHandleNew(HTS_HANDLE_DICT, "dict", "dict", sub);
      if (out->h == NULL)
      {
        HtsDictDestroy(sub);
        r->ok = false;
        return false;
      }
      return true;
    }
    case '[':
      return HtsJsonParseArray(r, out);
    case '"':
    {
      char* s = HtsJsonReadString(r);
      if (!r->ok)
      {
        free(s);
        return false;
      }
      out->kind = 2;
      out->s = s;
      return true;
    }
    case 't':
      if (strncmp(r->p, "true", 4) == 0)
      {
        r->p += 4;
        out->kind = 0;
        out->l = 1;
        return true;
      }
      break;
    case 'f':
      if (strncmp(r->p, "false", 5) == 0)
      {
        r->p += 5;
        out->kind = 0;
        out->l = 0;
        return true;
      }
      break;
    case 'n':
      if (strncmp(r->p, "null", 4) == 0)
      {
        r->p += 4;
        out->kind = 2;
        out->s = NULL;
        return true;
      }
      break;
    default:
      break;
  }
  {
    char*  end = NULL;
    double d = strtod(r->p, &end);
    bool   integral = true;
    char const* q;
    if (end == r->p)
    {
      r->ok = false;
      return false;
    }
    for (q = r->p; q < end; q++)
      if (*q == '.' || *q == 'e' || *q == 'E')
        integral = false;
    if (integral)
    {
      out->kind = 0;
      out->l = (INT4_8)_strtoi64(r->p, NULL, 10);
    }
    else
    {
      out->kind = 1;
      out->d = d;
    }
    r->p = end;
    return true;
  }
}

HtsDict* HtsDictFromJson(char const* text, HtsJsonArrayMode mode)
{
  HtsJsonReader r;

  memset(&r, 0, sizeof(r));
  r.p = text;
  r.ok = true;
  r.mode = mode;
  HtsJsonSkipWs(&r);
  if (*r.p != '{')
    return NULL;
  {
    HtsDict* dict = HtsJsonParseObject(&r);
    if (!r.ok)
    {
      HtsDictDestroy(dict);
      return NULL;
    }
    return dict;
  }
}

/* ------------------------------------------------------------------------- */
/* text form                                                                 */
/* ------------------------------------------------------------------------- */

/* HDictToString @0xD6ED80.

   Renders a dictionary as text in the shape the shipped runtime produces: the
   whole thing is wrapped in "dict{...}", one entry per key, and the entries are
   separated by ", " while a key and its value are separated by ": ". A value is
   the tuple form of the entry: brackets around the elements, then each element
   spelled by its own type -- %I64d for a long, %.5g for a double, '%s' for a
   string and H%p for a handle. The format strings come from the shipped image
   (", ", "dict{", "}", "[", "%I64d, ", "%.5g, ", "'%s', ", "H%p, ").

   The shipped body also understands a custom format string and an extra
   parameter, and clips output with "%s... %I64d more" once the buffer runs out.
   Neither is exercised by halcon.dll's own callers, so both are left out here and
   the result is simply truncated at the buffer end.

   Returns the number of characters written, excluding the terminator, and writes
   an empty string when there is nothing to render. */
typedef struct
{
  char*  buf;
  INT4_8 cap;
  INT4_8 pos;
} HtsDictText;

static void HtsDictTextPut(HtsDictText* t, char const* s)
{
  while (*s != '\0')
  {
    if (t->pos + 1 >= t->cap)
      return;                     /* truncated: keep what fits, stay terminated */
    t->buf[t->pos++] = *s++;
  }
  t->buf[t->pos] = '\0';
}

static void HtsDictTextPutElem(HtsDictText* t, HtsOutElem const* e)
{
  char tmp[64];

  switch (e->kind)
  {
  case 1:
    (void)_snprintf_s(tmp, sizeof tmp, _TRUNCATE, "%.5g", e->d);
    HtsDictTextPut(t, tmp);
    break;
  case 2:
    HtsDictTextPut(t, "'");
    HtsDictTextPut(t, e->s != NULL ? e->s : "");
    HtsDictTextPut(t, "'");
    break;
  case 3:
    (void)_snprintf_s(tmp, sizeof tmp, _TRUNCATE, "H%p", e->h);
    HtsDictTextPut(t, tmp);
    break;
  default:
    /* The shipped format is "%I64d"; the MSVC spelling of that length prefix is
       ll, so %lld produces the same digits. */
    (void)_snprintf_s(tmp, sizeof tmp, _TRUNCATE, "%lld", (long long)e->l);
    HtsDictTextPut(t, tmp);
    break;
  }
}

HLibExport INT4_8 HDictToString(HtsDict const* dict, char* buf, INT4_8 cap,
                                char const* fmt, void* extra)
{
  HtsDictText t;
  HtsDictEntry const* e;

  (void)fmt;
  (void)extra;

  if (buf == NULL || cap <= 0)
    return 0;
  buf[0] = '\0';
  if (dict == NULL)
    return 0;

  t.buf = buf;
  t.cap = cap;
  t.pos = 0;

  HtsDictTextPut(&t, "dict{");
  for (e = HtsDictFirst(dict); e != NULL; e = HtsDictNext(dict, e))
  {
    INT4_8 i;

    if (e != HtsDictFirst(dict))
      HtsDictTextPut(&t, ", ");
    HtsDictTextPut(&t, e->key);

    if (e->kind == HTS_DICT_ENTRY_OBJECT)
    {
      /* Iconic data has no tuple text; the shipped serialiser writes the region
         blob instead, which this tree does not reproduce. */
      HtsDictTextPut(&t, ": <object>");
      continue;
    }

    HtsDictTextPut(&t, ": [");
    for (i = 0; i < e->num; i++)
    {
      HtsOutElem value;
      if (i != 0)
        HtsDictTextPut(&t, ", ");
      if (HtsDictTupleElem(e->tuple, i, &value))
        HtsDictTextPutElem(&t, &value);
    }
    HtsDictTextPut(&t, "]");
  }
  HtsDictTextPut(&t, "}");

  return t.pos;
}
