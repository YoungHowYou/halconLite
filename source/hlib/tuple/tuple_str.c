/*****************************************************************************
 * tuple_str.c -- string, semantic type and handle predicate operators
 *****************************************************************************
 *
 * Rules from baseline/tuple_ops.txt:
 *
 *   strlen          character count per string element        i:2|1
 *   chr / chrt      one character per element                 s:<chr(n)>
 *   ords            strings expand to their character codes, numbers pass
 *                   through                                    i:97|98|99 / i:1|-2|3
 *   str_bit_select  the element read as an integer, bit n      d:0.0|1.0|0.0
 *   join            one result per separator element:
 *                   join(("ab","c"),("ab","c")) = s:ababc|abcc
 *   environment     value of each named variable, "" when unset
 *   real            double view of every element
 *   sem_type        "integer" / "real" / "string" / "any"
 *   is_handle       i:1 for the empty tuple, i:0 otherwise
 *   is_serializable always 1
 *
 *****************************************************************************/

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "Halcon.h"

#include "tuple_op.h"
#include "opdispatch.h"
#include "tuple_opid.h"
#include "../handle/handle.h"

/* Textual form of one element: strings as they are, numbers through printf. */
static void HtsText(HProcParam const* t, INT4_8 i, char* buf, size_t size)
{
  char const* s;

  if (HtsElemIsString(t, i))
  {
    s = HtsElemString(t, i);
    snprintf(buf, size, "%s", s != NULL ? s : "");
    return;
  }
  if (t->type == 2)
  {
    snprintf(buf, size, "%.17g", t->elem.d[i]);
    return;
  }
  snprintf(buf, size, "%lld", (long long)HtsElemLong(t, i));
}

/* ---- strlen / chr / chrt / ord / ords ----------------------------------- */

void HtsOpTupleStrlen(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      n;
  INT4_8      i;
  INT4_8*     out;

  if (in == NULL)
    return;
  n = in->num;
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
    if (HtsElemIsString(in, i))
    {
      char const* text = HtsElemString(in, i);
      out[i] = (INT4_8)strlen(text != NULL ? text : "");
    }
    else
    {
      char buf[512];
      HtsText(in, i, buf, sizeof(buf));
      out[i] = (INT4_8)strlen(buf);
    }
  }
  HtsOutLongs(proc_handle, 0, out, n);
  free(out);
}

/* chr / chrt: the characters of all input elements form one output string. */
static void HtsChr(Hproc_handle proc_handle)
{
  HProcParam*   in = HtsInCtrl(proc_handle, 0);
  INT4_8        n;
  INT4_8        i;
  char*         data;
  char const*   output[1];

  if (in == NULL)
    return;
  n = in->num;
  if (n == 0)
  {
    HtsOutStrings(proc_handle, 0, NULL, 0);
    return;
  }
  data = (char*)malloc((size_t)n + 1);
  if (data == NULL)
    return;
  for (i = 0; i < n; i++)
    data[i] = (char)(unsigned char)HtsElemLong(in, i);
  data[n] = '\0';
  output[0] = data;
  HtsOutStrings(proc_handle, 0, output, 1);
  free(data);
}

void HtsOpTupleChr(Hproc_handle p) { HtsChr(p); }
void HtsOpTupleChrt(Hproc_handle p) { HtsChr(p); }

void HtsOpTupleOrd(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      n;
  INT4_8      i;
  INT4_8*     out;

  if (in == NULL)
    return;
  n = in->num;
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
    if (HtsElemIsString(in, i))
    {
      char const* s = HtsElemString(in, i);
      out[i] = (s != NULL && s[0] != '\0') ? (INT4_8)(unsigned char)s[0] : 0;
    }
    else
      out[i] = HtsElemLong(in, i);
  }
  HtsOutLongs(proc_handle, 0, out, n);
  free(out);
}

/* ords: strings expand to one code per character, numbers pass through. */
void HtsOpTupleOrds(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      n;
  INT4_8      i;
  INT4_8      k = 0;
  INT4_8      total = 0;
  INT4_8*     out;

  if (in == NULL)
    return;
  n = in->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  for (i = 0; i < n; i++)
  {
    if (HtsElemIsString(in, i))
    {
      char const* s = HtsElemString(in, i);
      total += (s != NULL) ? (INT4_8)strlen(s) : 1;
    }
    else
      total += 1;
  }
  if (total == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  out = (INT4_8*)malloc((size_t)total * sizeof(INT4_8));
  if (out == NULL)
    return;
  for (i = 0; i < n; i++)
  {
    if (HtsElemIsString(in, i))
    {
      char const* s = HtsElemString(in, i);
      size_t      j;
      if (s == NULL)
      {
        out[k++] = 0;
        continue;
      }
      for (j = 0; s[j] != '\0'; j++)
        out[k++] = (INT4_8)(unsigned char)s[j];
    }
    else
      out[k++] = HtsElemLong(in, i);
  }
  HtsOutLongs(proc_handle, 0, out, k);
  free(out);
}

/* ---- str_bit_select ----------------------------------------------------- */

/* tuple_str_bit_select(Tuple, Position): bit Position of every element read
 * as an integer, 0-based; positions outside the value width give 0. Output
 * is an integer tuple (measured: [1,-2,3]@1 -> [0,1,1], [1]@1 -> 0, [5]@2 ->
 * 1). */
void HtsOpTupleStrBitSelect(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  HProcParam* pos = HtsInCtrl(proc_handle, 1);
  INT4_8      n;
  INT4_8      i;
  INT4_8      index;
  INT4_8*     output;

  if (in == NULL || pos == NULL || pos->num == 0)
    return;
  n = in->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  index = HtsElemLong(pos, 0);
  output = (INT4_8*)malloc((size_t)n * sizeof(INT4_8));
  if (output == NULL)
    return;
  for (i = 0; i < n; i++)
  {
    INT4_8 v = HtsElemLong(in, i);

    if (index < 0 || index > 62)
      output[i] = 0;
    else
      output[i] = (INT4_8)((v >> index) & 1);
  }
  HtsOutLongs(proc_handle, 0, output, n);
  free(output);
}

/* ---- str_first_n / str_last_n ------------------------------------------- */

/* first_n includes index N; last_n starts at index N. */
static void HtsStrSlice(Hproc_handle proc_handle, bool first)
{
  HProcParam*   in = HtsInCtrl(proc_handle, 0);
  HProcParam*   cnt = HtsInCtrl(proc_handle, 1);
  INT4_8        n;
  INT4_8        i;
  INT4_8        c;
  char const**  ptrs;

  if (in == NULL || cnt == NULL)
    return;
  n = in->num;
  if (n == 0 || cnt->num == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  c = HtsElemLong(cnt, 0);
  ptrs = (char const**)malloc((size_t)n * sizeof(char const*));
  if (ptrs == NULL)
    return;
  for (i = 0; i < n; i++)
  {
    char   buf[512];
    size_t len;
    size_t take;
    size_t start;
    INT4_8 index = c;

    HtsText(in, i, buf, sizeof(buf));
    len = strlen(buf);
    if (index < 0)
      index += (INT4_8)len;
    if (index < 0 || index >= (INT4_8)len)
      take = 0;
    else if (first)
      take = (size_t)index + 1;
    else
      take = len - (size_t)index;
    start = first ? 0u : (index >= 0 && index < (INT4_8)len ? (size_t)index : 0u);
    {
      char* s = (char*)malloc(take + 1);
      if (s == NULL)
        break;
      memcpy(s, buf + start, take);
      s[take] = '\0';
      ptrs[i] = s;
    }
  }
  if (i == n)
    HtsOutStrings(proc_handle, 0, ptrs, n);
  while (i-- > 0)
    free((void*)ptrs[i]);
  free((void*)ptrs);
}

void HtsOpTupleStrFirstN(Hproc_handle p) { HtsStrSlice(p, true); }
void HtsOpTupleStrLastN(Hproc_handle p) { HtsStrSlice(p, false); }

/* ---- substr ------------------------------------------------------------- */

/* tuple_substr(String, Position1, Position2, Substring)
 *
 * Measured on the shipped runtime (HALCON 24.11) with String = 'abcdef':
 *   (0,2) "abc"    (0,0) "a"    (1,3) "bcd"   (2,0) ""     (0,5) "abcdef"
 *   (4,2) ""       (5,5) "f"    (0,9) #1303   (6,0) #1302  ('' ,0,0) #1303
 *   (-1,-1) #1302  (-3,-1) #1302  (0,-1) #1303
 *   (['abc','de'],1,1) ["b","e"]
 * So both positions are 0 based and inclusive, a decreasing pair yields the
 * empty string, and either position outside the string is an error. */
void HtsOpTupleSubstr(Hproc_handle proc_handle)
{
  HProcParam*  in = HtsInCtrl(proc_handle, 0);
  HProcParam*  p1 = HtsInCtrl(proc_handle, 1);
  HProcParam*  p2 = HtsInCtrl(proc_handle, 2);
  INT4_8       n;
  INT4_8       i;
  INT4_8       a;
  INT4_8       b;
  char const** ptrs;

  if (in == NULL || p1 == NULL || p2 == NULL)
    return;
  n = in->num;
  if (n == 0 || p1->num < 1 || p2->num < 1)
  {
    HtsOutStrings(proc_handle, 0, NULL, 0);
    return;
  }
  a = HtsElemLong(p1, 0);
  b = HtsElemLong(p2, 0);
  ptrs = (char const**)malloc((size_t)n * sizeof(char const*));
  if (ptrs == NULL)
    return;
  for (i = 0; i < n; i++)
  {
    char   buf[512];
    INT4_8 len;
    INT4_8 take;
    char*  s;

    HtsText(in, i, buf, sizeof(buf));
    len = (INT4_8)strlen(buf);
    if (a < 0 || a >= len)
    {
      HProcFail(proc_handle, 1302);
      break;
    }
    if (b < 0 || b >= len)
    {
      HProcFail(proc_handle, 1303);
      break;
    }
    take = (b < a) ? 0 : (b - a + 1);
    s    = (char*)malloc((size_t)take + 1);
    if (s == NULL)
      break;
    memcpy(s, buf + a, (size_t)take);
    s[take] = '\0';
    ptrs[i] = s;
  }
  if (i == n)
    HtsOutStrings(proc_handle, 0, ptrs, n);
  while (i-- > 0)
    free((void*)ptrs[i]);
  free((void*)ptrs);
}

/* ---- strchr / strrchr / strstr / strrstr -------------------------------- */

/* Position of a single character or of the whole second element. Both sides
   broadcast a single element, otherwise the counts must match. */
static void HtsStrFindOp(Hproc_handle proc_handle, int mode)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  HProcParam* pat = HtsInCtrl(proc_handle, 1);
  INT4_8      n;
  INT4_8      i;
  INT4_8*     out;
  bool        in_br;
  bool        pat_br;

  if (in == NULL || pat == NULL)
    return;
  if (in->num == 0 || pat->num == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  if (in->num == pat->num)
  {
    n = in->num;
    in_br = pat_br = false;
  }
  else if (in->num == 1)
  {
    n = pat->num;
    in_br = true;
    pat_br = false;
  }
  else if (pat->num == 1)
  {
    n = in->num;
    in_br = false;
    pat_br = true;
  }
  else
    return;
  out = (INT4_8*)malloc((size_t)n * sizeof(INT4_8));
  if (out == NULL)
    return;
  for (i = 0; i < n; i++)
  {
    char  hay[512];
    char  needle[512];
    char* hit = NULL;
    HtsText(in, in_br ? 0 : i, hay, sizeof(hay));
    HtsText(pat, pat_br ? 0 : i, needle, sizeof(needle));
    if (mode == 0 || mode == 1) /* character search: first / last character */
    {
      size_t len = strlen(needle);
      char   ch;
      if (len == 0)
      {
        out[i] = -1;
        continue;
      }
      ch = (mode == 0) ? needle[0] : needle[len - 1];
      hit = (mode == 0) ? strchr(hay, ch) : strrchr(hay, ch);
    }
    else /* substring search: first / last occurrence */
    {
      char const* p = hay;
      while ((p = strstr(p, needle)) != NULL)
      {
        hit = (char*)p;
        if (mode == 2)
          break;
        p++;
      }
    }
    out[i] = (hit != NULL) ? (INT4_8)(hit - hay) : -1;
  }
  HtsOutLongs(proc_handle, 0, out, n);
  free(out);
}

void HtsOpTupleStrchr(Hproc_handle p) { HtsStrFindOp(p, 0); }
void HtsOpTupleStrrchr(Hproc_handle p) { HtsStrFindOp(p, 1); }
void HtsOpTupleStrstr(Hproc_handle p) { HtsStrFindOp(p, 2); }
void HtsOpTupleStrrstr(Hproc_handle p) { HtsStrFindOp(p, 3); }

/* ---- join / environment ------------------------------------------------- */

/* tuple_join(Tuple, Separator): one result per separator element, holding all
   elements of Tuple joined by that separator. */
void HtsOpTupleJoin(Hproc_handle proc_handle)
{
  HProcParam*   in = HtsInCtrl(proc_handle, 0);
  HProcParam*   sep = HtsInCtrl(proc_handle, 1);
  INT4_8        n;
  INT4_8        i;
  INT4_8        j;
  char const**  ptrs;

  if (in == NULL || sep == NULL)
    return;
  if (in->num == 0 || sep->num == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  n = sep->num;
  ptrs = (char const**)malloc((size_t)n * sizeof(char const*));
  if (ptrs == NULL)
    return;
  for (i = 0; i < n; i++)
  {
    char   part[512];
    char   s[512];
    char   buf[4096];
    size_t used = 0;
    buf[0] = '\0';
    HtsText(sep, i, s, sizeof(s));
    for (j = 0; j < in->num; j++)
    {
      size_t len;
      HtsText(in, j, part, sizeof(part));
      if (j > 0)
      {
        len = strlen(s);
        if (used + len + 1 >= sizeof(buf))
          break;
        memcpy(buf + used, s, len);
        used += len;
        buf[used] = '\0';
      }
      len = strlen(part);
      if (used + len + 1 >= sizeof(buf))
        break;
      memcpy(buf + used, part, len);
      used += len;
      buf[used] = '\0';
    }
    {
      char* copy = (char*)malloc(used + 1);
      if (copy == NULL)
        break;
      memcpy(copy, buf, used + 1);
      ptrs[i] = copy;
    }
  }
  if (i == n)
    HtsOutStrings(proc_handle, 0, ptrs, n);
  while (i-- > 0)
    free((void*)ptrs[i]);
  free((void*)ptrs);
}

void HtsOpTupleEnvironment(Hproc_handle proc_handle)
{
  HProcParam*  in = HtsInCtrl(proc_handle, 0);
  INT4_8       n;
  INT4_8       i;
  char const** ptrs;

  if (in == NULL)
    return;
  n = in->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  ptrs = (char const**)malloc((size_t)n * sizeof(char const*));
  if (ptrs == NULL)
    return;
  for (i = 0; i < n; i++)
  {
    char buf[512];
    char const* v;
    HtsText(in, i, buf, sizeof(buf));
    v = getenv(buf);
    ptrs[i] = (v != NULL) ? v : "";
  }
  HtsOutStrings(proc_handle, 0, ptrs, n);
  free((void*)ptrs);
}

/* ---- real / sem_type ---------------------------------------------------- */

static Herror HtsTupleString(Hproc_handle ph)
{
  Hcpar format;
  char format_text[64];
  INT4_8 n = 0;
  INT4_8 i;
  void const* raw = NULL;
  int container_type = 0;
  HtsOutElem* elems = NULL;
  char** strings = NULL;
  char conversion = 's';
  Herror err;

  HCkP(HPGetCParNum(ph, 1, &n));
  HAllocStringMem(ph, 64);
  HGetSPar(ph, 2, STRING_PAR, &format, 1);
  memcpy(format_text, format.par.s, strlen(format.par.s) + 1);
  format.par.s = format_text;
  if (n == 0)
    return HtsOutStrings(ph, 0, NULL, 0);
  HPGetPElem(ph, 1, &raw, &n, &container_type);
  err = HAlloc(ph, (size_t)n * sizeof(HtsOutElem), &elems);
  if (err == H_MSG_OK)
    err = HAlloc(ph, (size_t)n * sizeof(char*), &strings);
  if (err != H_MSG_OK)
  {
    HFree(ph, strings);
    HFree(ph, elems);
    return err;
  }
  memset(elems, 0, (size_t)n * sizeof(HtsOutElem));
  memset(strings, 0, (size_t)n * sizeof(char*));
  if (format.par.s[0] != '\0')
    conversion = format.par.s[strlen(format.par.s) - 1];
  for (i = 0; i < n; i++)
  {
    Hcpar value;
    char buffer[512];
    size_t length;

    if (container_type == HPROC_PARAM_TYPE_MIXED)
      value = ((Hcpar const*)raw)[i];
    else
    {
      value.type = container_type;
      if (container_type == HPROC_PARAM_TYPE_STRING)
        value.par.s = (char*)((char* const*)raw)[i];
      else if (container_type == HPROC_PARAM_TYPE_HANDLE)
        value.par.h = (Hphandle)((void* const*)raw)[i];
      else if (container_type == HPROC_PARAM_TYPE_DOUBLE)
        value.par.d = ((double const*)raw)[i];
      else
        value.par.l = ((INT4_8 const*)raw)[i];
    }
    if (value.type == HANDLE_PAR)
    {
      elems[i].kind = 3;
      elems[i].h = value.par.h;
    }
    else if (value.type == STRING_PAR)
    {
      elems[i].kind = 2;
      elems[i].s = value.par.s;
    }
    else if (value.type == DOUBLE_PAR)
    {
      elems[i].kind = 1;
      elems[i].d = value.par.d;
    }
    else
      elems[i].l = value.par.l;

    buffer[0] = '\0';
    if (elems[i].kind == 3)
      snprintf(buffer, sizeof(buffer), "H%p", elems[i].h);
    else if (elems[i].kind == 2)
      snprintf(buffer, sizeof(buffer), "%s", elems[i].s != NULL ? elems[i].s : "");
    else if (conversion == 'd' || conversion == 'i' || conversion == 'u')
      snprintf(buffer, sizeof(buffer), "%lld",
               (long long)(elems[i].kind == 0 ? elems[i].l : (INT4_8)elems[i].d));
    else if (conversion == 'f' || conversion == 'e' || conversion == 'E' ||
             conversion == 'g' || conversion == 'G')
    {
      char printf_format[32];
      size_t j;
      int valid = strlen(format.par.s) < sizeof(printf_format) - 2;

      for (j = 0; valid && j + 1 < strlen(format.par.s); j++)
        if (strchr("0123456789.+- #", format.par.s[j]) == NULL)
          valid = 0;
      if (valid)
      {
        snprintf(printf_format, sizeof(printf_format), "%%%s", format.par.s);
        snprintf(buffer, sizeof(buffer), printf_format,
                 elems[i].kind == 0 ? (double)elems[i].l : elems[i].d);
      }
    }
    if (buffer[0] == '\0')
    {
      if (elems[i].kind == 0)
        snprintf(buffer, sizeof(buffer), "%lld", (long long)elems[i].l);
      else if (elems[i].kind == 1)
        snprintf(buffer, sizeof(buffer), "%.6g", elems[i].d);
    }
    length = strlen(buffer) + 1;
    err = HAlloc(ph, length, &strings[i]);
    if (err != H_MSG_OK)
      break;
    memcpy(strings[i], buffer, length);
  }
  if (i == n)
    err = HtsOutStrings(ph, 0, (char const* const*)strings, n);
  for (i = 0; i < n; i++)
    if (strings[i] != NULL)
      HFree(ph, strings[i]);
  HFree(ph, strings);
  HFree(ph, elems);
  return err;
}

void HtsOpTupleString(Hproc_handle ph) { HProcFail(ph, HtsTupleString(ph)); }

static Herror HtsTupleReal(Hproc_handle ph)
{
  INT4_8 n = 0;
  double const* values = NULL;

  HCkP(HPGetPElemD(ph, 1, CONV_CAST, &values, &n));
  if (n == 0)
  {
    HtsOutLongs(ph, 0, NULL, 0);
    return H_MSG_OK;
  }
  return HtsOutDoubles(ph, 0, values, n);
}

void HtsOpTupleReal(Hproc_handle ph) { HProcFail(ph, HtsTupleReal(ph)); }

/* Element class: 0 long, 1 double, 2 string. */
static int HtsElemClass(HProcParam const* t, INT4_8 i)
{
  if (HtsElemIsString(t, i))
    return 2;
  if (t->type == 2)
    return 1;
  if (t->type == 8)
  {
    Hcpar const* e = ((Hcpar const*)t->elem.p) + i;
    return (e->type == 2) ? 1 : 0;
  }
  return 0;
}

static char const* HtsClassName(int kind)
{
  if (kind == 1)
    return "real";
  if (kind == 2)
    return "string";
  return "integer";
}

/* A handle element names the sem_type of the handle it points at.  HDevelop
   shows a window handle as "window" and a dict as "dict"; answering "integer"
   for it keeps the front end from treating the value as a window at all, which
   is what left the graphics window blank while every pixel was already right. */
static char const* HtsElemSemType(HProcParam const* t, INT4_8 i)
{
  HtsHandle* h = NULL;

  if (t == NULL || i < 0 || i >= t->num)
    return NULL;
  if (t->type == HPROC_PARAM_TYPE_HANDLE)
  {
    if (t->capacity == 0)
      h = (HtsHandle*)t->value.p;
    else if (t->elem.p != NULL)
      h = ((HtsHandle**)t->elem.p)[i];
  }
  else if (t->type == HPROC_PARAM_TYPE_MIXED)
  {
    Hcpar const* e;

    if (t->elem.p == NULL)
      return NULL;
    e = ((Hcpar const*)t->elem.p) + i;
    if (e->type != HANDLE_PAR)
      return NULL;
    h = (HtsHandle*)e->par.h;
  }
  if (h == NULL || !HtsHandleValid(h))
    return NULL;
  {
    char const* sem_type = HtsHandleSemType(h);
    if (sem_type == NULL || sem_type[0] == 0)
      return NULL;
    return sem_type;
  }
}

void HtsOpTupleSemType(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  char const* name;
  INT4_8      i;

  if (in == NULL)
    return;
  if (in->num == 0)
    name = "any";
  else
  {
    char const* handle_name = HtsElemSemType(in, 0);

    if (handle_name != NULL)
    {
      name = handle_name;
      for (i = 1; i < in->num; i++)
      {
        char const* other = HtsElemSemType(in, i);

        if (other == NULL || strcmp(other, handle_name) != 0)
        {
          name = "mixed";
          break;
        }
      }
    }
    else
    {
      int kind = HtsElemClass(in, 0);

      name = HtsClassName(kind);
      for (i = 1; i < in->num; i++)
        if (HtsElemClass(in, i) != kind)
        {
          name = "mixed";
          break;
        }
    }
  }
  HtsOutStrings(proc_handle, 0, &name, 1);
}

void HtsOpTupleSemTypeElem(Hproc_handle proc_handle)
{
  HProcParam*  in = HtsInCtrl(proc_handle, 0);
  INT4_8       n;
  INT4_8       i;
  char const** ptrs;

  if (in == NULL)
    return;
  n = in->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  ptrs = (char const**)malloc((size_t)n * sizeof(char const*));
  if (ptrs == NULL)
    return;
  for (i = 0; i < n; i++)
  {
    char const* sem = HtsElemSemType(in, i);

    ptrs[i] = (sem != NULL) ? sem : HtsClassName(HtsElemClass(in, i));
  }
  HtsOutStrings(proc_handle, 0, ptrs, n);
  free((void*)ptrs);
}

/* ---- handle and serialisation predicates -------------------------------- */

static bool HtsIsHandleElement(HProcParam const* tuple, INT4_8 index)
{
  if (tuple == NULL || index < 0 || index >= tuple->num)
    return false;
  if (tuple->type == HPROC_PARAM_TYPE_HANDLE)
    return true;
  if (tuple->type == HPROC_PARAM_TYPE_MIXED && tuple->elem.p != NULL)
    return ((Hcpar const*)tuple->elem.p)[index].type == HANDLE_PAR;
  return false;
}

void HtsOpTupleIsHandle(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      i;
  INT4_8      v = 1;

  if (in == NULL)
    return;
  for (i = 0; i < in->num; ++i)
    if (!HtsIsHandleElement(in, i))
    {
      v = 0;
      break;
    }
  HtsOutLongs(proc_handle, 0, &v, 1);
}

void HtsOpTupleIsHandleElem(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      n;
  INT4_8      i;
  INT4_8*     out;

  if (in == NULL)
    return;
  n = in->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  out = (INT4_8*)malloc((size_t)n * sizeof(INT4_8));
  if (out == NULL)
    return;
  for (i = 0; i < n; ++i)
    out[i] = HtsIsHandleElement(in, i) ? 1 : 0;
  HtsOutLongs(proc_handle, 0, out, n);
  free(out);
}

/* Per element variant: every element is answered with the given constant. */
static void HtsConstElem(Hproc_handle proc_handle, INT4_8 value)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      n;
  INT4_8      i;
  INT4_8*     out;

  if (in == NULL)
    return;
  n = in->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  out = (INT4_8*)malloc((size_t)n * sizeof(INT4_8));
  if (out == NULL)
    return;
  for (i = 0; i < n; i++)
    out[i] = value;
  HtsOutLongs(proc_handle, 0, out, n);
  free(out);
}

void HtsOpTupleIsSerializableElem(Hproc_handle p) { HtsConstElem(p, 1); }

void HtsOpTupleIsSerializable(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      v = 1;

  if (in == NULL)
    return;
  HtsOutLongs(proc_handle, 0, &v, 1);
}

void HtsOpTupleIsNanElem(Hproc_handle proc_handle)
{
  HProcParam* in = HtsInCtrl(proc_handle, 0);
  INT4_8      n;
  INT4_8      i;
  INT4_8*     out;

  if (in == NULL)
    return;
  n = in->num;
  if (n == 0)
  {
    HtsOutLongs(proc_handle, 0, NULL, 0);
    return;
  }
  out = (INT4_8*)malloc((size_t)n * sizeof(INT4_8));
  if (out == NULL)
    return;
  for (i = 0; i < n; i++)
    out[i] = (HtsElemClass(in, i) == 1 && HtsElemDouble(in, i) != HtsElemDouble(in, i)) ? 1 : 0;
  HtsOutLongs(proc_handle, 0, out, n);
  free(out);
}

/* ---- split -------------------------------------------------------------- */

/* tuple_split(String, Separators): every character of the separator splits the
   string. baseline: split("a,b",",") = s:a|b, split("abc","b") = s:a|c, and a
   multi element argument yields the empty tuple. */
/* tuple_split(String, Separators : Substrings : )
 *
 * Measured on the shipped runtime: empty fields are dropped wherever they
 * appear -- 'a|b|' answers ["a","b"], '|a' answers "a", 'a||b' answers
 * ["a","b"] and an empty input answers the empty tuple. Keeping the tail
 * field instead (which this body used to do) made the class loop of the EL
 * script iterate once more with an empty class name. */
void HtsOpTupleSplit(Hproc_handle proc_handle)
{
  HProcParam*  in = HtsInCtrl(proc_handle, 0);
  HProcParam*  sep = HtsInCtrl(proc_handle, 1);
  char         text[512];
  char         seps[512];
  char const** ptrs = NULL;
  INT4_8       count = 0;
  INT4_8       cap = 0;
  size_t       start = 0;
  size_t       pos = 0;

  if (in == NULL || sep == NULL)
    return;
  if (in->num != 1 || sep->num != 1)
  {
    HtsOutStrings(proc_handle, 0, NULL, 0);
    return;
  }
  HtsText(in, 0, text, sizeof(text));
  HtsText(sep, 0, seps, sizeof(seps));

  for (pos = 0;; pos++)
  {
    bool is_end = text[pos] == '\0';
    bool is_sep = !is_end && seps[0] != '\0' &&
                  strchr(seps, text[pos]) != NULL;

    if (is_end || is_sep)
    {
      size_t len = pos - start;

      if (len > 0)
      {
        char* piece;

        if (count >= cap)
        {
          INT4_8       cap2 = cap == 0 ? 8 : cap * 2;
          char const** grown = (char const**)realloc(
              (void*)ptrs, (size_t)cap2 * sizeof(char const*));

          if (grown == NULL)
            break;
          ptrs = grown;
          cap  = cap2;
        }
        piece = (char*)malloc(len + 1);
        if (piece == NULL)
          break;
        memcpy(piece, text + start, len);
        piece[len] = '\0';
        ptrs[count++] = piece;
      }
      start = pos + 1;
      if (is_end)
        break;
    }
  }
  if (count > 0)
    HtsOutStrings(proc_handle, 0, ptrs, count);
  else
    HtsOutStrings(proc_handle, 0, NULL, 0);
  while (count-- > 0)
    free((void*)ptrs[count]);
  free((void*)ptrs);
}
