/*****************************************************************************
 * messageops.c -- message and message queue operators (halcon.dll)
 *****************************************************************************
 *
 * Evidence:
 *   - tools/op_strings.py: the message accessors live in the same
 *     source/hlib/container/CDict.c as the dict operators, and
 *     get_message_tuple references "Specified key not found: %s" which the dict
 *     variant does not -- it is the dict accessor plus strict key reporting.
 *   - tools/dump_message_ops.py (black box):
 *       create_message()                              -> h
 *       set_message_tuple(Msg,"k",(1,2))              -> ok
 *       enqueue_message(Q,Msg,"timeout","infinite")   -> ok
 *       get_message_tuple / get_message_param / dequeue_message leave the
 *       process, so their success path could not be observed.
 *
 * HalconLite therefore reuses the dict storage for the message payload (which
 * is what the shipped source split says) and never terminates the host: a
 * missing key answers the empty tuple instead of aborting. Queue nodes own
 * independent copies of those payloads, as in the shipped default enqueue path.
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
#include "message.h"
#include "objparam.h"

/* ---- input helpers ------------------------------------------------------ */

static bool HtsFileExists(char const* path)
{
  FILE* f = fopen(path, "rb");

  if (f == NULL)
    return false;
  fclose(f);
  return true;
}

static void* HtsHandleOf(HProcParam const* p)
{
  if (p == NULL || p->num != 1)
    return NULL;
  if (p->capacity == 0)
    return p->value.p;
  return p->elem.p != NULL ? ((void**)p->elem.p)[0] : NULL;
}

static Herror HtsMessageHandleDestroy(Hproc_handle ph, void* data)
{
  (void)ph;
  HtsMessageDestroy(data);
  return H_MSG_OK;
}

static Herror HtsQueueHandleDestroy(Hproc_handle ph, void* data)
{
  (void)ph;
  HtsMessageQueueDestroy(data);
  return H_MSG_OK;
}

const HHandleInfo g_message_type = HANDLE_INFO_INITIALIZER(
    (INT4_8)0xFFFFFFFEBEEB0021ULL, "message", NULL, NULL, "HMESSAGE",
    HtsMessageHandleDestroy, NULL, NULL);
const HHandleInfo g_queue_type = HANDLE_INFO_INITIALIZER(
    (INT4_8)0xFFFFFFFEBEEB0022ULL, "message_queue", NULL, NULL, NULL,
    HtsQueueHandleDestroy, NULL, NULL);

static HtsDict* HtsInMessage(Hproc_handle proc_handle, int par)
{
  HtsDict* dict = NULL;
  if (HPGetPElemH(proc_handle, par + 1, &g_message_type, 1, (void**)&dict, NULL,
                  false) != H_MSG_OK)
    return NULL;
  return dict;
}

static HtsMsgQueue* HtsInQueue(Hproc_handle proc_handle, int par)
{
  HtsMsgQueue* queue = NULL;
  if (HPGetPElemH(proc_handle, par + 1, &g_queue_type, 1, (void**)&queue, NULL,
                  false) != H_MSG_OK)
    return NULL;
  return queue;
}

static Herror HtsMessageKey(Hproc_handle ph, int par, char* key, size_t size,
                            bool* key_is_int)
{
  HProcParam const* p = HtsInCtrl(ph, par - 1);
  char const* text;
  bool is_long;

  if (p == NULL || p->num != 1)
    return 1402;
  is_long = p->type == HPROC_PARAM_TYPE_LONG;
  if (p->type == HPROC_PARAM_TYPE_MIXED)
    is_long = ((Hcpar const*)p->elem.p)[0].type == HPROC_PARAM_TYPE_LONG;
  if (HtsElemIsString(p, 0))
  {
    if (key_is_int != NULL)
      *key_is_int = false;
    text = HtsElemString(p, 0);
    snprintf(key, size, "%s", text != NULL ? text : "");
    return H_MSG_OK;
  }
  if (!is_long)
    return 1302;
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

/* HtsInElems lives in the tuple domain now (tuple_op.c): the dict, the
   message and tuple_concat all need the same long/double/string/handle view. */

static Herror HtsOutMessageHandle(Hproc_handle proc_handle, HtsHandle* h)
{
  void* value = h;

  return HtsOutOwnedHandles(proc_handle, 0, &value, 1);
}

/* ---- message ------------------------------------------------------------ */

/* create_message(MessageHandle) -- a fresh, empty message (a tagged dict). */
static Herror HtsCreateMessage(Hproc_handle ph)
{
  HtsDict* dict = HtsDictNew();
  void** handle_data = NULL;
  Herror err;

  if (dict == NULL)
    return H_MSG_FAIL;
  err = HAllocOutputHandle(ph, 1, &handle_data, &g_message_type);
  if (err != H_MSG_OK)
  {
    HtsDictDestroy(dict);
    return err;
  }
  *handle_data = dict;
  return H_MSG_OK;
}

void HtsOpCreateMessage(Hproc_handle ph) { HProcFail(ph, HtsCreateMessage(ph)); }

void HtsOpClearMessage(Hproc_handle proc_handle)
{
  HProcParam* slot = HtsInCtrl(proc_handle, 0);
  void*       h    = HtsHandleOf(slot);

  if (slot == NULL || h == NULL)
    return;
  HtsHandleForceDestroy((HtsHandle*)h);
  HtsHandleReleaseHandle((HtsHandle*)h);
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

static Herror HtsSetMessageTuple(Hproc_handle ph)
{
  HtsDict* dict = HtsInMessage(ph, 0);
  HProcParam* source;
  char key[256];
  Herror err;

  if (dict == NULL)
    return H_MSG_FAIL;
  err = HtsMessageKey(ph, 2, key, sizeof(key), NULL);
  if (err != H_MSG_OK)
    return err;
  source = HtsInCtrl(ph, 2);
  if (source == NULL)
    return H_MSG_FAIL;
  return HtsDictSetHctuple(dict, key, false, source) ? H_MSG_OK : H_MSG_FAIL;
}

void HtsOpSetMessageTuple(Hproc_handle ph) { HProcFail(ph, HtsSetMessageTuple(ph)); }

/* get_message_tuple is the dict accessor with strict key reporting; HalconLite
 * answers the empty tuple for a missing key instead of aborting the host. */
static Herror HtsGetMessageTuple(Hproc_handle ph)
{
  HtsDict* dict = NULL;
  HtsDictEntry* e;
  char key[256];
  Herror err;

  err = HPGetPElemH(ph, 1, &g_message_type, 1, (void**)&dict, NULL, false);
  if (err != H_MSG_OK)
    return err;
  err = HtsMessageKey(ph, 2, key, sizeof(key), NULL);
  if (err != H_MSG_OK)
    return err;
  e = HtsDictFind(dict, key);
  if (e == NULL)
    return HtsOutLongs(ph, 0, NULL, 0);
  /* confirmed with hrun: 1302 "Specified key does not map to a tuple" */
  return HtsDictEmitTuple(ph, 0, e);
}

void HtsOpGetMessageTuple(Hproc_handle ph) { HProcFail(ph, HtsGetMessageTuple(ph)); }

/* get_message_param / set_message_param: the dict parameter names. */
void HtsOpGetMessageParam(Hproc_handle proc_handle)
{
  HtsDict*      dict = HtsInMessage(proc_handle, 0);
  HtsDictEntry* e;
  char          gen[128];
  char          key[256];

  if (dict == NULL)
    return;
  HtsKeyText(HtsInCtrl(proc_handle, 1), gen, sizeof(gen));
  HtsKeyText(HtsInCtrl(proc_handle, 2), key, sizeof(key));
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
  /* "message_keys" answers the key list in insertion order; confirmed with
     hrun -d: a message holding 'a' then 'bb' answers ["a", "bb"]. */
  if (_stricmp(gen, "message_keys") == 0)
  {
    HProcFail(proc_handle, HtsDictEmitKeys(proc_handle, 0, dict));
    return;
  }
  HtsOutLongs(proc_handle, 0, NULL, 0);
}

void HtsOpSetMessageParam(Hproc_handle proc_handle)
{
  HtsDict*    dict = HtsInMessage(proc_handle, 0);
  HtsOutElem* elems;
  INT4_8      num = 0;
  char        gen[128];
  char        key[256];

  if (dict == NULL)
    return;
  HtsKeyText(HtsInCtrl(proc_handle, 1), gen, sizeof(gen));
  HtsKeyText(HtsInCtrl(proc_handle, 2), key, sizeof(key));
  elems = HtsInElems(HtsInCtrl(proc_handle, 3), &num);
  if (elems == NULL)
    return;
  /* 'key' writes the entry itself; the remaining names are not recovered and
   * are ignored rather than guessed. */
  if (_stricmp(gen, "key") == 0)
    HtsDictSetTuple(dict, key, elems, num);
  free(elems);
}

/* get_message_obj / set_message_obj
 *
 * A message is the same container as a dict (both live in the shipped
 * source/hlib/container/CDict.c), and the two bodies share the key contract
 * of get_dict_object / set_dict_object:
 *
 *   key             exactly one element, long or string
 *   key_data_type   "object" for these entries (confirmed with hrun)
 *   get on a tuple  1302 "Specified key does not map to a tuple" for the tuple
 *                   accessor, "does not map to an object" for this one
 *   lifetime        the message keeps the objects alive
 *
 * Verified with hrun: set_message_obj(R,M,'mo') -> get_message_obj answers an
 * object with count_obj == 1 and get_message_param(M,'message_keys',[]) still
 * lists "mo".
 */
static Herror HtsGetMessageObj(Hproc_handle ph)
{
  HtsDict* dict = HtsInMessage(ph, 0);
  HtsDictEntry* e;
  char key[256];
  Hkey out = NULL;
  Herror err;

  if (dict == NULL)
    return H_MSG_FAIL;
  err = HtsMessageKey(ph, 2, key, sizeof(key), NULL);
  if (err != H_MSG_OK)
    return err;
  e = HtsDictFind(dict, key);
  if (e == NULL || e->kind != HTS_DICT_ENTRY_OBJECT || e->num_objects != 1)
    return 1302;
  err = DBObjectRetain(ph, e->objects[0], &out);
  if (err != H_MSG_OK || out == NULL)
    return 1302;
  err = HProcSetOutObjHandle(ph, 1, out);
  if (err != H_MSG_OK)
    DBObjectRelease(ph, out);
  return err;
}

void HtsOpGetMessageObj(Hproc_handle ph) { HProcFail(ph, HtsGetMessageObj(ph)); }

static Herror HtsSetMessageObj(Hproc_handle ph)
{
  HtsDict* dict = HtsInMessage(ph, 0);
  HProcInstance* inst = (HProcInstance*)ph;
  char key[256];
  bool key_is_int;
  Hkey obj;
  Herror err;

  if (dict == NULL || inst == NULL || inst->ctx == NULL)
    return H_MSG_FAIL;
  err = HtsMessageKey(ph, 2, key, sizeof(key), &key_is_int);
  if (err != H_MSG_OK)
    return err;
  obj = HProcInObjHandle(inst->ctx, 1);
  if (obj == NULL)
    return 1302;
  return HtsDictSetObjects(dict, key, key_is_int, &obj, 1) ? H_MSG_OK : H_MSG_FAIL;
}

void HtsOpSetMessageObj(Hproc_handle ph) { HProcFail(ph, HtsSetMessageObj(ph)); }

/* read_message / write_message
 *
 * The container is the same as the dict one with a different magic: the
 * decompiled serialiser at halcon.dll rva 0xd5f880 takes a "message" flag that
 * switches the 11 byte "HDICTIONARY" magic for the 8 byte "HMESSAGE" and the
 * reversed-magic trailer for the fixed "PSNMSGQS" marker. Everything between is
 * shared, so the implementation lives in dict_file.c.
 *
 * GenParamName accepts "file_type" ("auto"/"hmsg"/"json") plus
 * "raise_error_if_content_not_serializable" and "low_level" (both true/false);
 * the last two only change error reporting and reference behaviour, so they are
 * accepted and ignored here.
 *
 * The file name gets ".hmsg" appended when the literal name does not open, see
 * HtsContainerReadPath.  Failure codes from bin/hrun.exe (build/p5m): a missing
 * file is 5200, a file that is not a message container - including a plain
 * HDICT - is 2893. */
void HtsOpReadMessage(Hproc_handle proc_handle)
{
  char       name[512];
  char       path[512];
  HtsDict*   dict = NULL;
  HtsHandle* handle;
  void*      value;
  bool       is_message = false;

  HtsKeyText(HtsInCtrl(proc_handle, 0), name, sizeof(name));
  if (name[0] == '\0')
    return;
  HtsContainerReadPath(name, "hmsg", path, sizeof(path));
  dict = HtsDictReadFile(path, &is_message);
  if (dict == NULL || !is_message)
  {
    bool found = (dict != NULL) || HtsFileExists(path);

    if (dict != NULL)
      HtsDictDestroy(dict);
    HProcFail(proc_handle, found ? H_ERR_M_WRFILE : H_ERR_FNF);
    return;
  }
  handle = HtsHandleNew(HTS_HANDLE_MESSAGE, "message", "message", dict);
  if (handle == NULL)
  {
    HtsDictDestroy(dict);
    return;
  }
  value = handle;
  HtsOutOwnedHandles(proc_handle, 0, &value, 1);
}

void HtsOpWriteMessage(Hproc_handle proc_handle)
{
  HtsDict* dict = HtsInMessage(proc_handle, 0);
  char     path[512];

  if (dict == NULL)
    return;
  HtsKeyText(HtsInCtrl(proc_handle, 1), path, sizeof(path));
  if (path[0] == '\0')
    return;
  /* Same limitation as write_dict: an object entry needs the object
     serialiser, which HalconLite does not have yet. */
  if (HtsDictHasObjects(dict))
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  if (HtsDictWriteFile(dict, path, true) != H_MSG_OK)
    HProcFail(proc_handle, H_MSG_FAIL);
}

/* ---- message queue ------------------------------------------------------ */

void HtsOpCreateMessageQueue(Hproc_handle proc_handle)
{
  HtsMsgQueue* q = HtsMsgQueueNew();
  HtsHandle*   h;

  if (q == NULL)
    return;
  h = HtsHandleNew(HTS_HANDLE_MESSAGE_QUEUE, "message_queue", "message_queue", q);
  if (h == NULL)
  {
    HtsMsgQueueClear(q);
    return;
  }
  HtsOutMessageHandle(proc_handle, h);
}

void HtsOpClearMessageQueue(Hproc_handle proc_handle)
{
  HtsMsgQueue* q = HtsInQueue(proc_handle, 0);

  if (q == NULL)
    return;
  HtsMsgQueueClear(q);
}

/* enqueue_message(Queue, Message, "timeout", "infinite"|seconds) -- verified:
 * the shipped runtime accepts GenParamName "timeout" with GenParamValue
 * "infinite". The queue owns a deep copy of the message payload. */
static Herror HtsEnqueueMessage(Hproc_handle ph)
{
  HtsMsgQueue* q = HtsInQueue(ph, 0);
  HtsDict* msg = HtsInMessage(ph, 1);

  if (q == NULL || msg == NULL)
    return H_MSG_FAIL;
  /* A full queue is an operator error, 2891 "Message queue overflow". The
     producer procedures use it as back pressure: set_message_queue_param sets
     max_message_num to 1, they call enqueue_message inside a try, and on the
     error they poll the stop event before retrying. Ignoring the failure made
     the producer spin at full speed -- 26000 messages where the shipped runtime
     writes a few thousand -- and it could also walk past the stop signal. */
  return HtsMsgQueuePush(q, msg) ? H_MSG_OK : 2891;
}

void HtsOpEnqueueMessage(Hproc_handle ph) { HProcFail(ph, HtsEnqueueMessage(ph)); }

/* dequeue_message(Queue, "timeout", "infinite"|seconds, Message) -- an infinite
 * timeout waits for a producer; other modes return immediately when empty. */
static Herror HtsDequeueMessage(Hproc_handle ph)
{
  HtsMsgQueue* q = HtsInQueue(ph, 0);
  HtsDict* msg;
  HtsHandle* out;
  HtsOutElem* gen;
  HtsOutElem* val;
  INT4_8 ngen = 0;
  INT4_8 nval = 0;
  bool block = false;

  if (q == NULL)
    return H_MSG_FAIL;
  /* dequeue_message ('timeout', 'infinite', ...) waits for a producer. The
     consumer thread of producer_consumer calls exactly that in a loop, so
     ignoring the parameter made it spin and race the producer's enqueue. */
  gen = HtsInElemsPar(ph, 2, &ngen);
  val = HtsInElemsPar(ph, 3, &nval);
  if (gen != NULL && val != NULL && ngen > 0 && nval > 0 && gen[0].kind == 2 &&
      val[0].kind == 2 && gen[0].s != NULL && val[0].s != NULL &&
      _stricmp(gen[0].s, "timeout") == 0 && _stricmp(val[0].s, "infinite") == 0)
    block = true;
  free(gen);
  free(val);
  msg = HtsMsgQueuePopWait(q, block);
  if (msg == NULL)
    return HtsOutLongs(ph, 0, NULL, 0);
  out = HtsHandleNew(HTS_HANDLE_MESSAGE, "message", "message", msg);
  if (out == NULL)
  {
    HtsDictDestroy(msg);
    return H_MSG_FAIL;
  }
  return HtsOutMessageHandle(ph, out);
}

void HtsOpDequeueMessage(Hproc_handle ph) { HProcFail(ph, HtsDequeueMessage(ph)); }

/* get_message_queue_param(Queue, GenParamName, GenParamValue)
 *
 * The three names are the literals the shipped runtime keeps next to each other
 * in its metadata pool (halcon.dll file offset 0x3f7f8ec..0x3f7f904: is_empty,
 * message_num, max_message_num) and each one was confirmed with hrun -d:
 *
 *   message_num      0     current number of messages
 *   max_message_num  -1    capacity, -1 means unlimited
 *   is_empty         1     whether the queue holds no message
 *
 * An unknown name is rejected with 1302 ("Wrong value of control parameter 2")
 * by the shipped runtime; HalconLite simply publishes nothing. */
void HtsOpGetMessageQueueParam(Hproc_handle proc_handle)
{
  HtsMsgQueue* q = HtsInQueue(proc_handle, 0);
  char         gen[128];
  INT4_8       v;

  if (q == NULL)
    return;
  HtsKeyText(HtsInCtrl(proc_handle, 1), gen, sizeof(gen));
  if (_stricmp(gen, "message_num") == 0)
  {
    HtsOutLongs(proc_handle, 0, &q->count, 1);
    return;
  }
  if (_stricmp(gen, "max_message_num") == 0)
  {
    HtsOutLongs(proc_handle, 0, &q->max_size, 1);
    return;
  }
  if (_stricmp(gen, "is_empty") == 0)
  {
    v = (q->count == 0) ? 1 : 0;
    HtsOutLongs(proc_handle, 0, &v, 1);
    return;
  }
  HtsOutLongs(proc_handle, 0, NULL, 0);
}

/* set_message_queue_param(Queue, GenParamName, GenParamValue)
 *
 * Only "max_message_num" is writable; the shipped runtime answers 2891
 * ("Message queue overflow") once the limit is reached, which is the observable
 * proof that the value took effect. */
void HtsOpSetMessageQueueParam(Hproc_handle proc_handle)
{
  HtsMsgQueue* q = HtsInQueue(proc_handle, 0);
  char         gen[128];

  if (q == NULL)
    return;
  HtsKeyText(HtsInCtrl(proc_handle, 1), gen, sizeof(gen));
  if (_stricmp(gen, "max_message_num") == 0)
    q->max_size = HtsElemLong(HtsInCtrl(proc_handle, 2), 0);
}