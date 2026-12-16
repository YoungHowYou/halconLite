/*****************************************************************************
 * dict_file.c -- the HDICT / HMSG binary container format
 *****************************************************************************
 *
 * Recovered byte for byte from the shipped runtime. The serialiser of
 * source/hlib/container/CDict.c was decompiled out of halcon.dll (function at
 * rva 0xd5f880, reached from write_dict at 0xd68280 and write_message at
 * 0xd69380); every field was then confirmed against nine files written by
 * bin/hrun.exe. Layout:
 *
 *   magic       dict "HDICTIONARY" (11 bytes), message "HMESSAGE" (8)
 *   version     00 01                       the 0x0100 word the writer stores
 *   flag        1 = top level, 0 = nested
 *   entries     be64
 *   per entry
 *     key kind  1 byte: 1 long, 4 string
 *     key value long   -> be64
 *               string -> be32(len+2) + text + 00 + 'u'
 *     entry kind 1 byte: 0 tuple, 1 object
 *     elem kind be32: 0 empty, 1 long, 2 double, 4 string, 8 mixed, 16 handle
 *     elem count be64
 *     elements  homogeneous: the values back to back
 *               mixed      : be32 kind + value per element
 *               handle     : be32(1) + a nested container with flag 0
 *   trailer     dict "YRANOITCIDH" (magic reversed), message "PSNMSGQS"
 *
 * Every multi byte integer is big endian; the shipped writer swaps them by
 * hand, which is why its decompiled loop reads like a pile of bswap idioms.
 *
 *****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"

#include "dict.h"
#include "dict_file.h"

#define HTS_DICT_MAGIC   "HDICTIONARY"
#define HTS_DICT_MAGIC_L 11
#define HTS_MSG_MAGIC    "HMESSAGE"
#define HTS_MSG_MAGIC_L  8
#define HTS_MSG_TRAILER  "PSNMSGQS"
#define HTS_MAX_DEPTH    32

/* ------------------------------------------------------------- byte order */

static void HtsBe64Write(unsigned char* p, unsigned long long v)
{
  int i;
  for (i = 7; i >= 0; i--)
  {
    p[i] = (unsigned char)(v & 0xffu);
    v >>= 8;
  }
}

static void HtsBe32Write(unsigned char* p, unsigned int v)
{
  p[0] = (unsigned char)((v >> 24) & 0xffu);
  p[1] = (unsigned char)((v >> 16) & 0xffu);
  p[2] = (unsigned char)((v >> 8) & 0xffu);
  p[3] = (unsigned char)(v & 0xffu);
}

static unsigned long long HtsBe64Read(unsigned char const* p)
{
  unsigned long long v = 0;
  int                i;
  for (i = 0; i < 8; i++)
    v = (v << 8) | p[i];
  return v;
}

static unsigned int HtsBe32Read(unsigned char const* p)
{
  return ((unsigned int)p[0] << 24) | ((unsigned int)p[1] << 16) |
         ((unsigned int)p[2] << 8) | (unsigned int)p[3];
}

/* ---------------------------------------------------------------- writing */

typedef struct
{
  FILE* f;
  bool  ok;
} HtsOut;

static void HtsPut(HtsOut* o, void const* data, size_t len)
{
  if (!o->ok)
    return;
  if (len > 0 && fwrite(data, 1, len, o->f) != len)
    o->ok = false;
}

static void HtsPutByte(HtsOut* o, unsigned char v) { HtsPut(o, &v, 1); }

static void HtsPutBe32(HtsOut* o, unsigned int v)
{
  unsigned char b[4];
  HtsBe32Write(b, v);
  HtsPut(o, b, 4);
}

static void HtsPutBe64(HtsOut* o, unsigned long long v)
{
  unsigned char b[8];
  HtsBe64Write(b, v);
  HtsPut(o, b, 8);
}

static void HtsPutDouble(HtsOut* o, double d)
{
  unsigned long long bits;
  memcpy(&bits, &d, 8);
  HtsPutBe64(o, bits);
}

/* A string is a be32 byte count covering the text, its NUL and the 'u' marker,
   followed by exactly those bytes. */
static void HtsPutString(HtsOut* o, char const* s)
{
  size_t len = s != NULL ? strlen(s) : 0;

  HtsPutBe32(o, (unsigned int)(len + 2));
  HtsPut(o, s != NULL ? s : "", len);
  HtsPutByte(o, 0);
  HtsPutByte(o, 'u');
}

/* Element kind of one HtsOutElem -> the type word of the file format. */
static unsigned int HtsElemFileKind(HtsOutElem const* e)
{
  switch (e->kind)
  {
    case 1:  return 2;  /* double */
    case 2:  return 4;  /* string */
    case 3:  return 16; /* handle / nested container */
    default: return 1;  /* long   */
  }
}

/* Kind word for a whole tuple: a homogeneous tuple stores the values back to
   back, a mixed one stores a kind word per element. */
static unsigned int HtsTupleFileKind(HProcParam const* tuple)
{
  HtsOutElem first;
  HtsOutElem value;
  INT4_8 i;

  if (tuple == NULL || tuple->num <= 0)
    return 0;
  if (!HtsDictTupleElem(tuple, 0, &first))
    return 0;
  for (i = 1; i < tuple->num; i++)
  {
    if (!HtsDictTupleElem(tuple, i, &value) || value.kind != first.kind)
      return 8;
  }
  return HtsElemFileKind(&first);
}

static bool HtsPutContainer(HtsOut* o, HtsDict const* dict, bool is_message,
                            bool top, int depth);

/* A nested container remembers on its handle whether it is a dict or a
   message, because that decides which magic and trailer it gets. */
static bool HtsHandleIsMessage(void* h)
{
  HtsHandle* handle = HtsHandleLookup(h);

  return HtsHandleKindOf(handle) == HTS_HANDLE_MESSAGE;
}

static void HtsPutElementValue(HtsOut* o, HtsOutElem const* e, int depth)
{
  switch (e->kind)
  {
    case 1:
      HtsPutDouble(o, e->d);
      break;
    case 2:
      HtsPutString(o, e->s);
      break;
    case 3:
    {
      HtsDict const* nested = (HtsDict const*)HtsHandleDictData(e->h);
      HtsPutBe32(o, 1);
      HtsPutContainer(o, nested, HtsHandleIsMessage(e->h), false, depth + 1);
      break;
    }
    default:
      HtsPutBe64(o, (unsigned long long)e->l);
      break;
  }
}

static bool HtsPutContainer(HtsOut* o, HtsDict const* dict, bool is_message,
                            bool top, int depth)
{
  HtsDictEntry const* e;
  unsigned char       version[2];

  if (depth > HTS_MAX_DEPTH)
    return false;

  HtsPut(o, is_message ? HTS_MSG_MAGIC : HTS_DICT_MAGIC,
         is_message ? HTS_MSG_MAGIC_L : HTS_DICT_MAGIC_L);
  version[0] = 0x00;
  version[1] = 0x01;
  HtsPut(o, version, 2);
  HtsPutByte(o, top ? 1 : 0);
  HtsPutBe64(o, dict != NULL ? (unsigned long long)dict->count : 0ull);

  for (e = HtsDictFirst(dict); e != NULL; e = HtsDictNext(dict, e))
  {
    unsigned int elem_kind = HtsTupleFileKind(e->tuple);
    INT4_8       i;

    if (e->key_is_int)
    {
      HtsPutByte(o, 1);
      HtsPutBe64(o, (unsigned long long)_strtoi64(e->key, NULL, 10));
    }
    else
    {
      HtsPutByte(o, 4);
      HtsPutString(o, e->key);
    }
    /* The entry kind byte precedes the element block. The shipped writer
       stores 1 for an object entry and then the object itself (region
       run-length data); that serialiser is not implemented, so such a dict
       must not reach this function -- HtsDictHasObjects guards the callers. */
    if (e->kind != HTS_DICT_ENTRY_TUPLE)
      return false;
    HtsPutByte(o, 0);
    HtsPutBe32(o, elem_kind);
    HtsPutBe64(o, (unsigned long long)e->num);

    for (i = 0; i < e->num; i++)
    {
      HtsOutElem value;
      if (!HtsDictTupleElem(e->tuple, i, &value))
        return false;
      if (elem_kind == 8)
        HtsPutBe32(o, HtsElemFileKind(&value));
      HtsPutElementValue(o, &value, depth);
    }
  }

  if (is_message)
    HtsPut(o, HTS_MSG_TRAILER, 8);
  else
  {
    char reversed[HTS_DICT_MAGIC_L];
    int  i;
    for (i = 0; i < HTS_DICT_MAGIC_L; i++)
      reversed[i] = HTS_DICT_MAGIC[HTS_DICT_MAGIC_L - 1 - i];
    HtsPut(o, reversed, HTS_DICT_MAGIC_L);
  }
  return o->ok;
}
/* ---------------------------------------------------------------- reading */

typedef struct
{
  unsigned char const* data;
  size_t               len;
  size_t               pos;
  bool                 ok;
} HtsIn;

static bool HtsGet(HtsIn* in, void* dst, size_t n)
{
  if (!in->ok || in->pos + n > in->len)
  {
    in->ok = false;
    return false;
  }
  memcpy(dst, in->data + in->pos, n);
  in->pos += n;
  return true;
}

static unsigned char HtsGetByte(HtsIn* in)
{
  unsigned char v = 0;
  HtsGet(in, &v, 1);
  return v;
}

static unsigned int HtsGetBe32(HtsIn* in)
{
  unsigned char b[4] = {0, 0, 0, 0};
  HtsGet(in, b, 4);
  return HtsBe32Read(b);
}

static unsigned long long HtsGetBe64(HtsIn* in)
{
  unsigned char b[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  HtsGet(in, b, 8);
  return HtsBe64Read(b);
}

static double HtsGetDouble(HtsIn* in)
{
  unsigned long long bits = HtsGetBe64(in);
  double             d;
  memcpy(&d, &bits, 8);
  return d;
}

/* be32 byte count covering text + NUL + 'u'. */
static char* HtsGetString(HtsIn* in)
{
  unsigned int n = HtsGetBe32(in);
  char*        s;

  if (!in->ok || n < 2 || in->pos + n > in->len)
  {
    in->ok = false;
    return NULL;
  }
  s = (char*)malloc(n);
  if (s == NULL)
  {
    in->ok = false;
    return NULL;
  }
  memcpy(s, in->data + in->pos, n - 2);
  s[n - 2] = '\0';
  in->pos += n;
  return s;
}

static HtsDict* HtsReadContainer(HtsIn* in, bool* is_message, int depth);

static bool HtsReadElement(HtsIn* in, HtsOutElem* e, unsigned int kind,
                           int depth)
{
  memset(e, 0, sizeof(*e));
  switch (kind)
  {
    case 1:
      e->kind = 0;
      e->l    = (INT4_8)HtsGetBe64(in);
      return in->ok;
    case 2:
      e->kind = 1;
      e->d    = HtsGetDouble(in);
      return in->ok;
    case 4:
      e->kind = 2;
      e->s    = HtsGetString(in);
      return in->ok && e->s != NULL;
    case 16:
    {
      bool     nested_is_message = false;
      HtsDict* nested;
      (void)HtsGetBe32(in); /* reference count, always 1 in the shipped files */
      nested = HtsReadContainer(in, &nested_is_message, depth + 1);
      if (nested == NULL)
        return false;
      e->kind = 3;
      e->h    = HtsHandleNew(nested_is_message ? HTS_HANDLE_MESSAGE
                                               : HTS_HANDLE_DICT,
                             nested_is_message ? "message" : "dict",
                             nested_is_message ? "message" : "dict", nested);
      return e->h != NULL;
    }
    default:
      return false;
  }
}

static void HtsReadElementsFree(HtsOutElem* elems, INT4_8 count)
{
  INT4_8 i;

  if (elems == NULL)
    return;
  for (i = 0; i < count; i++)
  {
    if (elems[i].kind == 2)
      free((void*)elems[i].s);
    else if (elems[i].kind == 3)
      HtsHandleReleaseHandle((HtsHandle*)elems[i].h);
  }
  free(elems);
}

static HtsDict* HtsReadContainer(HtsIn* in, bool* is_message, int depth)
{
  char        magic[HTS_DICT_MAGIC_L];
  bool        msg;
  HtsDict*    dict;
  INT4_8      count;
  INT4_8      i;

  if (depth > HTS_MAX_DEPTH || !in->ok)
    return NULL;

  /* the two magics differ in length, so try the longer one first */
  if (in->pos + HTS_DICT_MAGIC_L <= in->len &&
      memcmp(in->data + in->pos, HTS_DICT_MAGIC, HTS_DICT_MAGIC_L) == 0)
  {
    msg = false;
    memcpy(magic, in->data + in->pos, HTS_DICT_MAGIC_L);
    in->pos += HTS_DICT_MAGIC_L;
  }
  else if (in->pos + HTS_MSG_MAGIC_L <= in->len &&
           memcmp(in->data + in->pos, HTS_MSG_MAGIC, HTS_MSG_MAGIC_L) == 0)
  {
    msg = true;
    memcpy(magic, in->data + in->pos, HTS_MSG_MAGIC_L);
    in->pos += HTS_MSG_MAGIC_L;
  }
  else
  {
    in->ok = false;
    return NULL;
  }

  (void)HtsGetByte(in); /* 0x00 */
  (void)HtsGetByte(in); /* 0x01 */
  (void)HtsGetByte(in); /* top level flag; the value does not change the parse */

  count = (INT4_8)HtsGetBe64(in);
  if (!in->ok || count < 0)
    return NULL;

  dict = HtsDictNew();
  if (dict == NULL)
    return NULL;

  for (i = 0; i < count; i++)
  {
    unsigned char key_kind = HtsGetByte(in);
    char          keybuf[32];
    char*         key      = NULL;
    bool          key_int  = false;
    unsigned int  elem_kind;
    INT4_8        elem_count;
    INT4_8        k;
    HtsOutElem*   elems = NULL;

    if (key_kind == 1)
    {
      unsigned long long v = HtsGetBe64(in);
      snprintf(keybuf, sizeof(keybuf), "%lld", (long long)v);
      key     = keybuf;
      key_int = true;
    }
    else if (key_kind == 4)
      key = HtsGetString(in);
    else
      goto fail;

    if (HtsGetByte(in) != 0)
    {
      /* 1 marks an object entry; refusing it keeps a half understood object
         stream from being read as an empty tuple. */
      goto fail;
    }
    elem_kind  = HtsGetBe32(in);
    elem_count = (INT4_8)HtsGetBe64(in);
    if (!in->ok || elem_count < 0)
      goto fail;

    if (elem_count > 0)
    {
      elems = (HtsOutElem*)calloc((size_t)elem_count, sizeof(HtsOutElem));
      if (elems == NULL)
        goto fail;
    }
    for (k = 0; k < elem_count; k++)
    {
      unsigned int kind = elem_kind;
      if (elem_kind == 8)
        kind = HtsGetBe32(in); /* mixed tuple: one kind word per element */
      if (!HtsReadElement(in, &elems[k], kind, depth))
      {
        HtsReadElementsFree(elems, k + 1);
        elems = NULL;
        goto fail;
      }
    }
    if (!HtsDictSetTupleKind(dict, key != NULL ? key : "", key_int, elems,
                             elem_count))
    {
      HtsReadElementsFree(elems, elem_count);
      elems = NULL;
      goto fail;
    }
    if (key_kind == 4)
      free(key);
    HtsReadElementsFree(elems, elem_count);
    continue;

  fail:
    if (key_kind == 4)
      free(key);
    free(elems);
    HtsDictDestroy(dict);
    in->ok = false;
    return NULL;
  }

  /* trailer: the reversed dict magic, or the fixed message marker */
  if (msg)
  {
    char tail[8];
    if (!HtsGet(in, tail, 8) || memcmp(tail, HTS_MSG_TRAILER, 8) != 0)
    {
      HtsDictDestroy(dict);
      in->ok = false;
      return NULL;
    }
  }
  else
  {
    char tail[HTS_DICT_MAGIC_L];
    int  k;
    if (!HtsGet(in, tail, HTS_DICT_MAGIC_L))
    {
      HtsDictDestroy(dict);
      in->ok = false;
      return NULL;
    }
    for (k = 0; k < HTS_DICT_MAGIC_L; k++)
      if (tail[k] != HTS_DICT_MAGIC[HTS_DICT_MAGIC_L - 1 - k])
      {
        HtsDictDestroy(dict);
        in->ok = false;
        return NULL;
      }
  }

  if (is_message != NULL)
    *is_message = msg;
  return dict;
}
/* ------------------------------------------------------------------- API */

Herror HtsDictWriteFile(HtsDict const* dict, char const* path, bool is_message)
{
  HtsOut out;

  if (path == NULL)
    return H_MSG_FAIL;
  out.f  = fopen(path, "wb");
  out.ok = (out.f != NULL);
  if (out.f == NULL)
    return H_MSG_FAIL;
  HtsPutContainer(&out, dict, is_message, true, 0);
  if (fclose(out.f) != 0)
    out.ok = false;
  return out.ok ? H_MSG_OK : H_MSG_FAIL;
}

HtsDict* HtsDictReadFile(char const* path, bool* is_message)
{
  FILE*         f;
  long          size;
  unsigned char* data;
  HtsIn         in;
  HtsDict*      dict;

  if (is_message != NULL)
    *is_message = false;
  if (path == NULL)
    return NULL;

  f = fopen(path, "rb");
  if (f == NULL)
    return NULL;
  if (fseek(f, 0, SEEK_END) != 0)
  {
    fclose(f);
    return NULL;
  }
  size = ftell(f);
  if (size < 0)
  {
    fclose(f);
    return NULL;
  }
  rewind(f);
  data = (unsigned char*)malloc((size_t)size + 1);
  if (data == NULL)
  {
    fclose(f);
    return NULL;
  }
  if (size > 0 && fread(data, 1, (size_t)size, f) != (size_t)size)
  {
    free(data);
    fclose(f);
    return NULL;
  }
  fclose(f);
  data[size] = 0;

  in.data = data;
  in.len  = (size_t)size;
  in.pos  = 0;
  in.ok   = true;
  dict    = HtsReadContainer(&in, is_message, 0);
  free(data);
  return dict;
}

/* Append ".hmsg"/".hdict" the way the shipped reader does; see dict_file.h for
   the black box evidence behind the rule. */
void HtsContainerReadPath(char const* name, char const* extension,
                          char* out, size_t size)
{
  FILE*       probe;
  char const* dot;

  if (size == 0)
    return;
  out[0] = '\0';
  if (name == NULL || extension == NULL)
    return;
  probe = fopen(name, "rb");
  if (probe != NULL)
  {
    fclose(probe);
    snprintf(out, size, "%s", name);
    return;
  }
  dot = strrchr(name, '.');
  if (dot != NULL)
  {
    char const* a = dot + 1;
    char const* b = extension;
    while (*a != '\0' && *a == *b)
    {
      a++;
      b++;
    }
    if (*a == '\0' && *b == '\0')
    {
      snprintf(out, size, "%s", name);
      return;
    }
  }
  snprintf(out, size, "%s.%s", name, extension);
}

/* True when the file starts with one of the two container magics. */
bool HtsFileIsContainer(char const* path, bool* is_message)
{
  FILE* f;
  char  head[HTS_DICT_MAGIC_L];
  bool  ok = false;

  if (is_message != NULL)
    *is_message = false;
  f = fopen(path, "rb");
  if (f == NULL)
    return false;
  memset(head, 0, sizeof(head));
  if (fread(head, 1, sizeof(head), f) == sizeof(head))
  {
    if (memcmp(head, HTS_DICT_MAGIC, HTS_DICT_MAGIC_L) == 0)
      ok = true;
    else if (memcmp(head, HTS_MSG_MAGIC, HTS_MSG_MAGIC_L) == 0)
    {
      ok = true;
      if (is_message != NULL)
        *is_message = true;
    }
  }
  fclose(f);
  return ok;
}