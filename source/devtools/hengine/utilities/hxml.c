/*****************************************************************************
 * hxml.c -- XML reader for the HDevelop file format
 *****************************************************************************
 *
 * A hand written scanner rather than a DOM: the format only needs the element
 * boundaries, the `name` attribute of <procedure> and the decoded text of
 * <l> / <c> elements. Keeping it dependency free matters because the shipped
 * hdevenginecpp links libxml2, which is not available to this build.
 *
 *****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#  include <windows.h>
#endif

#include "hxml.h"

typedef struct
{
  char* data;
  int   len;
  int   cap;
} HXmlBuf;

static void HXmlBufInit(HXmlBuf* b)
{
  b->data = NULL;
  b->len  = 0;
  b->cap  = 0;
}

static bool HXmlBufAdd(HXmlBuf* b, char c)
{
  if (b->len + 1 >= b->cap)
  {
    int   cap = b->cap == 0 ? 64 : b->cap * 2;
    char* p   = (char*)realloc(b->data, (size_t)cap);
    if (p == NULL)
      return false;
    b->data = p;
    b->cap  = cap;
  }
  b->data[b->len++] = c;
  b->data[b->len]   = '\0';
  return true;
}

static char* HXmlBufTake(HXmlBuf* b)
{
  char* result;

  if (b->data == NULL)
  {
    result = (char*)malloc(1);
    if (result != NULL)
      result[0] = '\0';
    return result;
  }
  result  = b->data;
  b->data = NULL;
  b->len  = 0;
  b->cap  = 0;
  return result;
}

static void HXmlSetError(char* err, int err_size, char const* text)
{
  if (err != NULL && err_size > 0)
  {
    strncpy(err, text, (size_t)err_size - 1);
    err[err_size - 1] = '\0';
  }
}

/* Decode the predefined entities plus numeric character references. */
static bool HXmlAppendDecoded(HXmlBuf* out, char const* text, int len)
{
  int i = 0;

  while (i < len)
  {
    if (text[i] != '&')
    {
      if (!HXmlBufAdd(out, text[i]))
        return false;
      i++;
      continue;
    }
    {
      int  j     = i + 1;
      int  limit = i + 12 < len ? i + 12 : len;
      int  semi  = -1;
      for (; j < limit; j++)
      {
        if (text[j] == ';')
        {
          semi = j;
          break;
        }
      }
      if (semi < 0)
      {
        if (!HXmlBufAdd(out, text[i]))
          return false;
        i++;
        continue;
      }
      {
        int   name_len = semi - (i + 1);
        char  name[16];
        char  decoded[4];
        int   decoded_len = 0;

        if (name_len <= 0 || name_len >= (int)sizeof(name))
        {
          if (!HXmlBufAdd(out, text[i]))
            return false;
          i++;
          continue;
        }
        memcpy(name, text + i + 1, (size_t)name_len);
        name[name_len] = '\0';

        if (strcmp(name, "lt") == 0)
          decoded[decoded_len++] = '<';
        else if (strcmp(name, "gt") == 0)
          decoded[decoded_len++] = '>';
        else if (strcmp(name, "amp") == 0)
          decoded[decoded_len++] = '&';
        else if (strcmp(name, "quot") == 0)
          decoded[decoded_len++] = '"';
        else if (strcmp(name, "apos") == 0)
          decoded[decoded_len++] = '\'';
        else if (name[0] == '#')
        {
          unsigned long code =
              (name[1] == 'x' || name[1] == 'X')
                  ? strtoul(name + 2, NULL, 16)
                  : strtoul(name + 1, NULL, 10);
          /* UTF-8 encoding of the code point */
          if (code < 0x80u)
            decoded[decoded_len++] = (char)code;
          else if (code < 0x800u)
          {
            decoded[decoded_len++] = (char)(0xc0u | (code >> 6));
            decoded[decoded_len++] = (char)(0x80u | (code & 0x3fu));
          }
          else if (code < 0x10000u)
          {
            decoded[decoded_len++] = (char)(0xe0u | (code >> 12));
            decoded[decoded_len++] = (char)(0x80u | ((code >> 6) & 0x3fu));
            decoded[decoded_len++] = (char)(0x80u | (code & 0x3fu));
          }
          else
          {
            decoded[decoded_len++] = (char)(0xf0u | (code >> 18));
            decoded[decoded_len++] = (char)(0x80u | ((code >> 12) & 0x3fu));
            decoded[decoded_len++] = (char)(0x80u | ((code >> 6) & 0x3fu));
            decoded[decoded_len++] = (char)(0x80u | (code & 0x3fu));
          }
        }
        else
        {
          /* unknown entity: keep the source text verbatim */
          int k;
          if (!HXmlBufAdd(out, '&'))
            return false;
          for (k = 0; k < name_len; k++)
            if (!HXmlBufAdd(out, name[k]))
              return false;
          if (!HXmlBufAdd(out, ';'))
            return false;
          i = semi + 1;
          continue;
        }

        {
          int k;
          for (k = 0; k < decoded_len; k++)
            if (!HXmlBufAdd(out, decoded[k]))
              return false;
        }
        i = semi + 1;
      }
    }
  }
  return true;
}

/* Find the closing `>` of the tag that starts at `p` (which points at '<'),
   honouring quotes. Returns -1 when the tag is unterminated. */
static int HXmlTagEnd(char const* text, int len, int p)
{
  int i = p + 1;
  char quote = 0;

  while (i < len)
  {
    char c = text[i];
    if (quote != 0)
    {
      if (c == quote)
        quote = 0;
    }
    else if (c == '"' || c == '\'')
      quote = c;
    else if (c == '>')
      return i;
    i++;
  }
  return -1;
}

/* Value of attribute `attr` inside the tag text [start, end). */
static bool HXmlAttr(char const* text, int start, int end, char const* attr,
                     HXmlBuf* value)
{
  int        alen = (int)strlen(attr);
  int        i;
  HXmlBuf tmp;

  HXmlBufInit(&tmp);
  for (i = start; i + alen < end; i++)
  {
    if (strncmp(text + i, attr, (size_t)alen) != 0)
      continue;
    {
      int j = i + alen;
      while (j < end && (text[j] == ' ' || text[j] == '\t'))
        j++;
      if (j >= end || text[j] != '=')
        continue;
      j++;
      while (j < end && (text[j] == ' ' || text[j] == '\t'))
        j++;
      if (j >= end || (text[j] != '"' && text[j] != '\''))
        continue;
      {
        char quote = text[j++];
        int  from  = j;
        while (j < end && text[j] != quote)
          j++;
        if (!HXmlAppendDecoded(&tmp, text + from, j - from))
        {
          free(tmp.data);
          return false;
        }
        *value = tmp;
        return true;
      }
    }
  }
  return false;
}

/* Name of the element that starts at `p` (which points at '<'). */
static int HXmlElementName(char const* text, int len, int p, char* out,
                           int out_size)
{
  int i = p + 1;
  int n = 0;

  if (i < len && (text[i] == '/' || text[i] == '?' || text[i] == '!'))
    i++;
  while (i < len && n < out_size - 1)
  {
    char c = text[i];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9') || c == '_' || c == '-' || c == ':'))
      break;
    out[n++] = c;
    i++;
  }
  out[n] = '\0';
  return n;
}

static bool HXmlPushLine(HXmlProc* proc, int* cap, char* text, int is_comment)
{
  if (proc->count >= *cap)
  {
    int    cap2  = *cap == 0 ? 16 : *cap * 2;
    char** lines = (char**)realloc(proc->lines, (size_t)cap2 * sizeof(char*));
    char*  flags;
    if (lines == NULL)
      return false;
    proc->lines = lines;
    flags = (char*)realloc(proc->is_comment, (size_t)cap2 * sizeof(char));
    if (flags == NULL)
      return false;
    proc->is_comment = flags;
    *cap             = cap2;
  }
  proc->lines[proc->count]      = text;
  proc->is_comment[proc->count] = (char)is_comment;
  proc->count++;
  return true;
}

/* A HDevelop comment is a line whose first non blank character is '*'.
   HDevelop itself writes those as <c>, and the tag name is what the parser used
   to rely on, but a <l> may carry one too -- measured: the shipped hrun accepts
   a file whose comment is `<l>* text</l>` and runs it normally, with nothing to
   report even under -P.  Treating such a line as a statement instead made it
   "statement not understood", which the interpreter then dropped: hrun still
   appeared to work while HDevEngineCpp refused the whole file, so this one
   difference is why the C++ layer could not read any annotated script. */
static bool HXmlIsCommentLine(char const* s)
{
  while (*s == ' ' || *s == '\t')
    s++;
  return *s == '*';
}

static char* HXmlDup(char const* s)
{
  size_t n = strlen(s) + 1;
  char*  c = (char*)malloc(n);
  if (c != NULL)
    memcpy(c, s, n);
  return c;
}

/* Split one <l> payload into individual source lines (a single <l> may hold
   several, separated by newlines). Each pushed line is its own allocation:
   HXmlFree releases every line with free(), so handing out interior pointers
   of the single payload block would free the same heap block several times
   (measured: any <l> with an embedded newline crashed 0xC0000409 on load). */
static bool HXmlAddPayload(HXmlProc* proc, int* cap, char* payload,
                           int is_comment)
{
  char* p  = payload;
  bool  ok = true;

  for (;;)
  {
    char* nl  = strchr(p, '\n');
    int   cmt = is_comment || HXmlIsCommentLine(p);
    char* seg;

    if (nl == NULL)
    {
      if (*p != '\0' || cmt)
      {
        seg = HXmlDup(p);
        if (seg == NULL || !HXmlPushLine(proc, cap, seg, cmt))
        {
          free(seg);
          ok = false;
        }
      }
      break;
    }
    *nl = '\0';
    seg = HXmlDup(p);
    if (seg == NULL || !HXmlPushLine(proc, cap, seg, cmt))
    {
      free(seg);
      ok = false;
      break;
    }
    p = nl + 1;
  }
  free(payload);
  return ok;
}

/* Open a script / procedure file whose name is UTF-8.
 *
 * HDevelop passes UTF-8 everywhere, but MSVC's fopen reads the name in the ANSI
 * code page, so a deploy folder under a Chinese path (for example
 * ".../新电脑测试/ELTiming/hdev/EL.hdev") could not be opened at all.  Decode
 * the UTF-8 name and open it as wide characters first, then fall back to the
 * plain fopen so a legacy ANSI name keeps working. */
FILE* HXmlOpenUtf8(char const* path)
{
#ifdef _WIN32
  if (path != NULL)
  {
    int const n = MultiByteToWideChar(CP_UTF8, 0, path, -1, NULL, 0);

    if (n > 0)
    {
      wchar_t* wide = (wchar_t*)malloc((size_t)n * sizeof(wchar_t));

      if (wide != NULL)
      {
        FILE* f = NULL;

        if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, n) > 0 &&
            _wfopen_s(&f, wide, L"rb") == 0 && f != NULL)
        {
          free(wide);
          return f;
        }
        free(wide);
      }
    }
  }
#endif
  return fopen(path, "rb");
}

HXmlDoc* HXmlParseFile(char const* path, char* err, int err_size)
{
  FILE*    f;
  long     size;
  char*    text;
  HXmlDoc* doc;
  int      len;
  int      i;
  int      proc_cap = 0;

  if (err != NULL && err_size > 0)
    err[0] = '\0';

  f = HXmlOpenUtf8(path);
  if (f == NULL)
  {
    HXmlSetError(err, err_size, "cannot open the script file");
    return NULL;
  }
  if (fseek(f, 0, SEEK_END) != 0)
  {
    fclose(f);
    HXmlSetError(err, err_size, "cannot seek the script file");
    return NULL;
  }
  size = ftell(f);
  if (size < 0)
  {
    fclose(f);
    HXmlSetError(err, err_size, "cannot size the script file");
    return NULL;
  }
  rewind(f);
  text = (char*)malloc((size_t)size + 1);
  if (text == NULL)
  {
    fclose(f);
    HXmlSetError(err, err_size, "out of memory");
    return NULL;
  }
  if (size > 0 && fread(text, 1, (size_t)size, f) != (size_t)size)
  {
    free(text);
    fclose(f);
    HXmlSetError(err, err_size, "cannot read the script file");
    return NULL;
  }
  fclose(f);
  text[size] = '\0';
  len        = (int)size;

  /* skip a UTF-8 byte order mark */
  i = (len >= 3 && (unsigned char)text[0] == 0xef &&
       (unsigned char)text[1] == 0xbb && (unsigned char)text[2] == 0xbf)
          ? 3
          : 0;

  doc = (HXmlDoc*)calloc(1, sizeof(HXmlDoc));
  if (doc == NULL)
  {
    free(text);
    HXmlSetError(err, err_size, "out of memory");
    return NULL;
  }

  {
    int  in_body    = 0;
    int  in_proc    = 0;
    int  line_cap   = 0;
    int  iface_open = 0;
    HXmlBuf iface;

    HXmlBufInit(&iface);

    while (i < len)
    {
      if (text[i] != '<')
      {
        i++;
        continue;
      }
      if (i + 1 < len && text[i + 1] == '!')
      {
        /* comment, CDATA or doctype: skip to the closing '>' */
        if (i + 3 < len && strncmp(text + i, "<!--", 4) == 0)
        {
          char const* end = strstr(text + i + 4, "-->");
          if (end == NULL)
          {
            HXmlSetError(err, err_size, "unterminated XML comment");
            goto fail;
          }
          i = (int)(end - text) + 3;
          continue;
        }
        {
          int tag_end = HXmlTagEnd(text, len, i);
          if (tag_end < 0)
          {
            HXmlSetError(err, err_size, "unterminated XML declaration");
            goto fail;
          }
          i = tag_end + 1;
          continue;
        }
      }
      {
        int  tag_end = HXmlTagEnd(text, len, i);
        char name[32];
        int  closing;
        int  self_closing;

        if (tag_end < 0)
        {
          HXmlSetError(err, err_size, "unterminated XML tag");
          goto fail;
        }
        HXmlElementName(text, len, i, name, (int)sizeof(name));
        if (name[0] == '\0')
        {
          /* HXmlElementName skipped past a '/' or '?'; recover by rescanning
             the raw tag text */
          int p = i + 1;
          int n = 0;
          while (p < tag_end && (text[p] == '/' || text[p] == '?'))
            p++;
          while (p < tag_end && n < (int)sizeof(name) - 1)
          {
            char c = text[p];
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '-' || c == ':'))
              break;
            name[n++] = c;
            p++;
          }
          name[n] = '\0';
        }
        closing      = (i + 1 < len && text[i + 1] == '/');
        self_closing = (tag_end > i && text[tag_end - 1] == '/');

        if (strcmp(name, "procedure") == 0 && !closing)
        {
          HXmlBuf attr_value;
          HXmlProc* proc;
          HXmlProc* grown;
          int       last = doc->count;

          HXmlBufInit(&attr_value);
          if (!HXmlAttr(text, i + 1, tag_end, "name", &attr_value))
          {
            HXmlSetError(err, err_size, "<procedure> without a name");
            goto fail;
          }
          if (doc->count >= proc_cap)
          {
            int cap2 = proc_cap == 0 ? 4 : proc_cap * 2;
            grown = (HXmlProc*)realloc(doc->procs,
                                       (size_t)cap2 * sizeof(HXmlProc));
            if (grown == NULL)
            {
              free(attr_value.data);
              HXmlSetError(err, err_size, "out of memory");
              goto fail;
            }
            doc->procs = grown;
            proc_cap   = cap2;
          }
          proc = &doc->procs[last];
          memset(proc, 0, sizeof(*proc));
          proc->name  = attr_value.data;
          doc->count  = last + 1;
          in_proc     = 1;
          /* line_cap describes proc->lines, so it must restart with every
             procedure. Sharing it across procedures made the second one
             believe its fresh NULL lines array already had 16 slots and
             write through the null pointer. */
          line_cap    = 0;
        }
        else if (strcmp(name, "interface") == 0)
        {
          if (closing)
          {
            /* The interface belongs to the procedure that just ended.
               Storing it once at the end of the document handed the last
               interface to procs[0] and lost every other one, which breaks
               every multi-procedure script. */
            iface_open = 0;
            if (doc->count > 0 && iface.data != NULL)
            {
              HXmlProc* cur = &doc->procs[doc->count - 1];
              free(cur->interface_text);
              cur->interface_text = HXmlBufTake(&iface);
            }
          }
          else
          {
            iface_open = 1;
            iface.len  = 0;
            if (iface.data != NULL)
              iface.data[0] = '\0';
          }
        }
        else if (strcmp(name, "procedure") == 0 && closing)
        {
          /* in_proc is cleared only by </procedure>, so a file that forgets it
             is rejected below instead of being silently accepted */
          in_proc = 0;
        }
        else if (strcmp(name, "body") == 0)
        {
          if (closing)
            in_body = 0;
          else
            in_body = 1;
        }
        else if (strcmp(name, "l") == 0 || strcmp(name, "c") == 0)
        {
          int is_comment = (name[0] == 'c');

          if (!closing && !self_closing && in_body && doc->count > 0)
          {
            char const* close_tag =
                is_comment ? "</c>" : "</l>";
            char const* content = text + tag_end + 1;
            char const* end_tag = strstr(content, close_tag);
            HXmlBuf     payload;
            int         payload_len;

            if (end_tag == NULL)
            {
              HXmlSetError(err, err_size, "unterminated statement element");
              goto fail;
            }
            payload_len = (int)(end_tag - content);
            HXmlBufInit(&payload);
            if (!HXmlAppendDecoded(&payload, content, payload_len))
            {
              free(payload.data);
              HXmlSetError(err, err_size, "out of memory");
              goto fail;
            }
            {
              HXmlProc* proc = &doc->procs[doc->count - 1];
              char*     taken = HXmlBufTake(&payload);
              /* HXmlAddPayload takes ownership of the block and frees it,
                 even on failure, so nothing here may touch taken again. */
              if (!HXmlAddPayload(proc, &line_cap, taken, is_comment))
              {
                HXmlSetError(err, err_size, "out of memory");
                goto fail;
              }
            }
            i = (int)(end_tag - text) + (int)strlen(close_tag);
            continue;
          }
        }
        else if (iface_open && !closing)
        {
          /* keep the interface markup so parameter declarations can be read */
          int k;
          for (k = i; k <= tag_end; k++)
            if (!HXmlBufAdd(&iface, text[k]))
            {
              HXmlSetError(err, err_size, "out of memory");
              goto fail;
            }
        }
        i = tag_end + 1;
      }
    }

    /* A procedure that never closes is a broken file, and the shipped engine
       treats it as one: a .hdvp whose last </procedure> was removed made the
       call a silent no-op instead of running the body (measured with hrun -d). */
    if (in_proc)
    {
      free(iface.data);
      free(text);
      HXmlFree(doc);
      HXmlSetError(err, err_size, "unterminated <procedure> element");
      return NULL;
    }
    free(iface.data);
  }

  free(text);
  if (doc->count == 0)
  {
    HXmlFree(doc);
    HXmlSetError(err, err_size, "no <procedure> in the script");
    return NULL;
  }
  return doc;

fail:
  free(text);
  HXmlFree(doc);
  return NULL;
}

void HXmlFree(HXmlDoc* doc)
{
  int i;
  int j;

  if (doc == NULL)
    return;
  for (i = 0; i < doc->count; i++)
  {
    HXmlProc* proc = &doc->procs[i];
    free(proc->name);
    free(proc->interface_text);
    for (j = 0; j < proc->count; j++)
      free(proc->lines[j]);
    free(proc->lines);
    free(proc->is_comment);
  }
  free(doc->procs);
  free(doc);
}

int HXmlFindProc(HXmlDoc const* doc, char const* name)
{
  int i;

  if (doc == NULL || name == NULL)
    return -1;
  for (i = 0; i < doc->count; i++)
    if (doc->procs[i].name != NULL && strcmp(doc->procs[i].name, name) == 0)
      return i;
  return -1;
}
