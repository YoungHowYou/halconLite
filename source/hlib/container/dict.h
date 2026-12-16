/*****************************************************************************
 * dict.h -- HALCON dict container (the "container" domain of P4.1)
 *****************************************************************************
 *
 * Reference behaviour taken from the shipped runtime (tools/dump_dict_ops.py):
 *
 *   create_dict()                       -> h (HANDLE_PAR, 1 element)
 *   set_dict_tuple(Dict, "k", (1,-2,3)) -> ok
 *   get_dict_tuple(Dict, "k")           -> mixed:1|-2|3   (several elements)
 *   get_dict_tuple(Dict, "k")           -> i:7             (single long)
 *   get_dict_tuple(Dict, "s")           -> s:halcon       (single string)
 *   set_dict_tuple_at(Dict,"k",1,(9))   -> k becomes (1,9,3)
 *   remove_dict_key(Dict, "k")          -> ok; a missing key is an error
 *   set_dict_tuple(Dict,"sub",InnerDict)-> get_dict_tuple returns the handle
 *   handle_to_integer / integer_to_handle round trip the same handle
 *   clear_handle(Dict)                  -> tuple_is_valid_handle becomes 0
 *
 *****************************************************************************/

#ifndef HALCONLITE_DICT_H
#define HALCONLITE_DICT_H

#include "Halcon.h"

#include "tuple_op.h"
#include "handle.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A dict entry holds either a tuple or iconic objects -- the shipped
   runtime distinguishes them and answers "tuple" / "object" from
   get_dict_param(D,"key_data_type",...). get_dict_tuple rejects an object
   entry with 1302 "Specified key does not map to a tuple"; get_dict_object
   rejects a tuple entry with 1302 "Specified key does not map to an object".
   Writing a key with the other operator simply replaces the kind. */
typedef enum
{
  HTS_DICT_ENTRY_TUPLE  = 0,
  HTS_DICT_ENTRY_OBJECT = 1
} HtsDictEntryKind;

typedef struct HtsDictLink HtsDictLink;

typedef struct HtsDictEntry
{
  Hcpar                key_view; /* shipped key at +0x00                  */
  HtsDictLink*         pred;     /* +0x10                                 */
  HtsDictLink*         next;     /* +0x18                                 */
  HProcParam*          tuple;    /* +0x20: monitor-compatible tuple       */
  Hkey                 object;   /* +0x28: monitor-compatible object      */
  char*                key;      /* always the decimal text of the key     */
  bool                 key_is_int; /* true when the caller wrote an integer */
  HtsDictEntryKind     kind;
  INT4_8               num;
  Hkey*                objects;  /* owned references, kind == OBJECT        */
  INT4_8               num_objects;
} HtsDictEntry;

struct HtsDictLink
{
  HtsDictLink* pred;
  HtsDictLink* next;
};

typedef struct HtsDictRoot
{
  HtsDictLink* head; /* +0x18: last link, or &first when empty        */
  HtsDictLink* first;/* +0x20: first link                            */
  HtsDictLink* tail; /* +0x28: last link, or &head when empty        */
} HtsDictRoot;

typedef struct HtsDict
{
  void*         reserved0;
  uint64_t      lock;
  INT4_8        count;
  HtsDictRoot   root;
  void*         hash;
} HtsDict;

HtsDict* HtsDictNew(void);

/* Payload destructor used by the handle layer. */
void HtsDictDestroy(void* data);

HLibExport HtsDictEntry* HtsDictFind(HtsDict* dict, char const* key);
HLibExport HtsDictEntry* HtsDictFirst(HtsDict const* dict);
HLibExport HtsDictEntry* HtsDictNext(HtsDict const* dict, HtsDictEntry const* e);

/* Replace (or insert) one entry from a tuple element vector. */
HLibExport bool HtsDictSetTuple(HtsDict* dict, char const* key, HtsOutElem const* elems,
                     INT4_8 num);

/* Same, but remembers that the key was given as an integer. The HDICT format
   stores the key kind (1 long / 4 string), so this has to survive a round trip. */
bool HtsDictSetTupleKind(HtsDict* dict, char const* key, bool key_is_int,
                         HtsOutElem const* elems, INT4_8 num);
bool HtsDictSetHctuple(HtsDict* dict, char const* key, bool key_is_int,
                       HProcParam const* source);
bool HtsDictTupleElem(HProcParam const* tuple, INT4_8 index,
                      HtsOutElem* value);
Herror HtsDictEmitTuple(Hproc_handle proc_handle, int par,
                        HtsDictEntry const* entry);

/* Replace element `index` of an existing entry. */
bool HtsDictSetElemAt(HtsDict* dict, char const* key, INT4_8 index,
                      HtsOutElem const* value);

/* Store iconic objects under `key`. The dict takes one reference of every
   handle (DBRetainObject), so the caller keeps ownership of `objects`. */
HLibExport bool HtsDictSetObjects(HtsDict* dict, char const* key, bool key_is_int,
                       Hkey const* objects, INT4_8 num);

/* "tuple" or "object", the text get_dict_param answers for key_data_type. */
char const* HtsDictEntryDataType(HtsDictEntry const* entry);

/* True when at least one entry holds iconic objects. The HDICT writer and the
   JSON export refuse such a dict: the shipped serialiser writes the region
   data of the objects (see build/probe/mix.hdict) and
   dict_to_json answers 1301, neither of which HalconLite implements yet. */
bool HtsDictHasObjects(HtsDict const* dict);

bool HtsDictRemoveKey(HtsDict* dict, char const* key);

/* Sorted key list, newly allocated; the caller frees it with free(). */
char** HtsDictKeyList(HtsDict const* dict, INT4_8* count);
Herror HtsDictEmitKeys(Hproc_handle proc_handle, int par, HtsDict const* dict);

/* Deep copy, restricted to `keys` when keys != NULL. */
HtsDict* HtsDictCopy(HtsDict const* dict, char const* const* keys, INT4_8 nkeys);

/* JSON text, newly allocated. */
char* HtsDictToJson(HtsDict const* dict, bool pretty);

/* JSON arrays become a tuple (0), a dict with the indices as keys (1), or a
   tuple whenever possible (2) -- the shipped runtime offers these three
   'convert_json_arrays_to' values. */
typedef enum
{
  HTS_JSON_ARRAY_TUPLE = 0,
  HTS_JSON_ARRAY_DICT = 1,
  HTS_JSON_ARRAY_TUPLE_IF_POSSIBLE = 2
} HtsJsonArrayMode;

/* Parse JSON text into a new dict; NULL when the text is not an object. */
HtsDict* HtsDictFromJson(char const* text, HtsJsonArrayMode mode);

#ifdef __cplusplus
}
#endif

#endif /* HALCONLITE_DICT_H */