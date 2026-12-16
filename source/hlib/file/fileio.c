/*****************************************************************************
 * fileio.c -- the file operators of halcon.dll
 *****************************************************************************
 *
 * Project:     HalconLite
 * Description: open_file / close_file / fwrite_string / fread_line /
 *              fread_string / list_files / delete_file / file_exists.
 *
 * Semantics recovered from the shipped halcon.dll (docs/decomp/halcon.dll):
 *
 *   IOOpenFile      @0xDD3300  allocates a 0x28 byte file object, sets
 *                              +0x00 fp, +0x08 flags, +0x0c mode, +0x14
 *                              encoding, and dispatches on the integer
 *                              FileType: 0 -> text read, 1/2 -> text write /
 *                              append (flags 2), 3 -> "rb" (flags 1), 4/5 ->
 *                              "wb"/"ab" (flags 2).  Mode 3 means text, mode 4
 *                              means binary.  The names 'standard' and
 *                              'error' bind stdout / stderr.
 *   IOFWriteString  @0xDD40C0  mode == 4 -> 5280, flags & 2 == 0 -> 5216,
 *                              fprintf(fp, "%s", s) < 0 -> 5212.
 *   IOFReadLine     @0xDD27A0  mode == 4 -> 5280, reads through the newline.
 *   IOFReadString   @0xDD1BE0  same, but stops at whitespace (HIsSpace).
 *   IOListFiles     @0xDD6AC0  transcodes the directory, enumerates, sorts
 *                              (HQSort) and answers absolute paths.
 *   IODeleteFile    @0xDD19C0  HRemove(name) < 0 -> 5200.
 *   IOFileExists    @0xDD1980  HAccess(proc, name, 0) == 0.
 *
 * Measured with the shipped bin/hrun.exe (see the probes in the plan):
 *
 *   open_file accepts 'input' 'output' 'append' 'input_binary'
 *   'output_binary' 'append_binary' and answers 5216 "Wrong file mode" for
 *   anything else.
 *   fwrite_string writes the text unchanged (no newline is appended) and a
 *   text stream turns every '\n' into "\r\n".
 *   fread_line returns the line *with* its '\n' and answers IsEOF == 1 with an
 *   empty line once the file is exhausted.
 *   fread_string returns whitespace delimited tokens, skipping blank lines.
 *   file_exists answers 1 for a directory as well (access(..., 0)).
 *   list_files answers native absolute paths with '\' separators, sorts them
 *   bytewise, and appends a trailing '\' to every directory.
 *
 *****************************************************************************/

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#pragma warning(disable : 5105)
#include <windows.h>

#include <direct.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "Halcon.h"

#include "tuple_op.h"
#include "opdispatch.h"
#include "handle.h"
#include "objparam.h"

/* Error codes the shipped runtime answers (source/hlib/system/error_text.c). */
#define HTS_ERR_FILE_NOT_FOUND  5200 /* "File not found"                       */
#define HTS_ERR_FILE_NOT_CLOSED 5211 /* "File can not be closed"               */
#define HTS_ERR_FILE_WRITE      5212 /* "Error while writing to file"          */
#define HTS_ERR_FILE_OPEN       5215 /* "Error while opening the file"         */
#define HTS_ERR_FILE_MODE       5216 /* "Wrong file mode"                      */
#define HTS_ERR_FILE_NOT_TEXT   5280 /* "File has not been opened in text ..." */
#define HTS_ERR_FILE_READ       5250 /* "Error while reading from file"        */
#define HTS_ERR_MAKE_DIR        5282 /* "Cannot create directory"              */
#define HTS_ERR_REMOVE_DIR      5283 /* "Cannot remove directory"              */
#define HTS_ERR_WRONG_CTRL_PAR  1302 /* "Wrong value of control parameter N"   */

/* File object flags, matching IOOpenFile (+0x08). */
#define HTS_FILE_READ  1
#define HTS_FILE_WRITE 2

/* File object mode, matching IOOpenFile (+0x0c). */
#define HTS_FILE_TEXT   3
#define HTS_FILE_BINARY 4

/* The struct IOOpenFile allocates (0x28 bytes in the shipped runtime). */
typedef struct HtsFileObj
{
  FILE*   fp;
  int32_t flags;
  int32_t mode;
  int32_t no_close; /* 'standard' and 'error' must not be fclose'd */
  int32_t pad;
} HtsFileObj;

/* The six FileType spellings, in IOOpenFile's integer order. */
static char const* const g_file_types[] = {
    "input",         "output",         "append",
    "input_binary",  "output_binary",  "append_binary"};
static char const* const g_file_modes[] = {"r", "w", "a", "rb", "wb", "ab"};

/* ---- path transcoding --------------------------------------------------- */

static wchar_t* HtsWideFromUtf8(char const* utf8)
{
  int      n;
  wchar_t* w;

  if (utf8 == NULL)
    return NULL;
  n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
  if (n <= 0)
    return NULL;
  w = (wchar_t*)malloc((size_t)n * sizeof(wchar_t));
  if (w == NULL)
    return NULL;
  if (MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, n) <= 0)
  {
    free(w);
    return NULL;
  }
  return w;
}

/* HTranscodeHlibToSystemLongPath prefixes "\\?\" once a path no longer fits
   MAX_PATH; the prefix demands an absolute path. */
static wchar_t* HtsLongPathForm(wchar_t const* w)
{
  size_t   n = wcslen(w);
  wchar_t* out;
  int      absolute;

  if (n < MAX_PATH - 12)
    return NULL;
  absolute = (n >= 3 && w[1] == L':' && (w[2] == L'\\' || w[2] == L'/')) ||
             (n >= 2 && w[0] == L'\\' && w[1] == L'\\');
  if (!absolute)
    return NULL;
  out = (wchar_t*)malloc((n + 8) * sizeof(wchar_t));
  if (out == NULL)
    return NULL;
  wcscpy(out, L"\\\\?\\");
  wcscat(out, w);
  return out;
}

static FILE* HtsFopenUtf8(char const* path, char const* mode)
{
  wchar_t* wpath;
  wchar_t  wmode[8];
  wchar_t* lng;
  FILE*    fp;

  wpath = HtsWideFromUtf8(path);
  if (wpath == NULL)
    return NULL;
  if (MultiByteToWideChar(CP_UTF8, 0, mode, -1, wmode, 8) <= 0)
  {
    free(wpath);
    return NULL;
  }
  fp = _wfopen(wpath, wmode);
  if (fp == NULL)
  {
    lng = HtsLongPathForm(wpath);
    if (lng != NULL)
    {
      fp = _wfopen(lng, wmode);
      free(lng);
    }
  }
  free(wpath);
  return fp;
}

static int HtsAccessUtf8(char const* path)
{
  wchar_t* wpath;
  wchar_t* lng;
  int      rc;

  wpath = HtsWideFromUtf8(path);
  if (wpath == NULL)
    return -1;
  rc = _waccess(wpath, 0);
  if (rc != 0)
  {
    lng = HtsLongPathForm(wpath);
    if (lng != NULL)
    {
      rc = _waccess(lng, 0);
      free(lng);
    }
  }
  free(wpath);
  return rc;
}

static int HtsRemoveUtf8(char const* path)
{
  wchar_t* wpath;
  wchar_t* lng;
  int      rc;

  wpath = HtsWideFromUtf8(path);
  if (wpath == NULL)
    return -1;
  rc = _wremove(wpath);
  if (rc != 0)
  {
    lng = HtsLongPathForm(wpath);
    if (lng != NULL)
    {
      rc = _wremove(lng);
      free(lng);
    }
  }
  free(wpath);
  return rc;
}

/* ---- input helpers ------------------------------------------------------ */

static char const* HtsInString(Hproc_handle proc_handle, int par)
{
  HProcParam* p = HtsInCtrl(proc_handle, par);

  if (p == NULL || p->num < 1 || !HtsElemIsString(p, 0))
    return NULL;
  return HtsElemString(p, 0);
}

/* File object behind a FileHandle control parameter; NULL when the parameter
   does not carry a live file handle. */
static HtsFileObj* HtsInFile(Hproc_handle proc_handle, int par)
{
  HProcParam* p = HtsInCtrl(proc_handle, par);
  void*       h;

  if (p == NULL || p->num != 1)
    return NULL;
  h = p->capacity == 0 ? p->value.p
                       : (p->elem.p != NULL ? ((void**)p->elem.p)[0] : NULL);
  return (HtsFileObj*)HtsHandleData(h, HTS_HANDLE_FILE);
}

/* ---- open_file ---------------------------------------------------------- */

void HtsFileDestroy(void* data)
{
  HtsFileObj* f = (HtsFileObj*)data;

  if (f == NULL)
    return;
  if (f->fp != NULL && !f->no_close)
    fclose(f->fp);
  free(f);
}

void HtsOpOpenFile(Hproc_handle proc_handle)
{
  char const* name = HtsInString(proc_handle, 0);
  char const* type = HtsInString(proc_handle, 1);
  HtsFileObj* f;
  HtsHandle*  h;
  int         idx;

  if (name == NULL || type == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_WRONG_CTRL_PAR);
    return;
  }
  for (idx = 0; idx < 6; idx++)
    if (strcmp(type, g_file_types[idx]) == 0)
      break;
  if (idx == 6)
  {
    char const* dbg = getenv("HTS_OPENFILE_DBG");

    if (dbg != NULL && dbg[0] != '\0')
    {
      FILE* f = fopen(dbg, "a");

      if (f != NULL)
      {
        HProcParam* ps = HtsInCtrl(proc_handle, 1);

        HProcParam* p0 = HtsInCtrl(proc_handle, 0);

        fprintf(f, "open_file name=[%s] type=[%s]\n", name ? name : "(nil)",
                type ? type : "(nil)");
        {
          HProcParam* arr0 = p0;
          unsigned char* raw = (unsigned char*)arr0;
          int q;

          fprintf(f, "  s0 @%p: ", (void*)arr0);
          if (raw != NULL)
            for (q = 0; q < 0x30; q++)
              fprintf(f, "%02x", raw[q]);
          fprintf(f, "\n");
          fprintf(f, "  s1 @%p: ", (void*)ps);
          raw = (unsigned char*)ps;
          if (raw != NULL)
            for (q = 0; q < 0x30; q++)
              fprintf(f, "%02x", raw[q]);
          fprintf(f, "\n");
          if (ps != NULL && ps->value.s != NULL)
          {
            HMODULE hc = GetModuleHandleA("halconc.dll");
            char const* as_abs = ps->value.s;
            char const* as_rva = (char const*)((char*)hc + (size_t)ps->value.s);

            {
            HProcContext* cx = ((HProcInstance*)proc_handle)->ctx;
            void** base = *(void***)(void*)((unsigned char*)cx + 0x100);

            fprintf(f, "  ctx=%p  *(ctx+0x100)=%p  ctx+0x108=%p  equal=%d\n",
                    (void*)cx, (void*)base, (void*)((unsigned char*)cx + 0x108),
                    base == (void**)(void*)((unsigned char*)cx + 0x108));
            if (base != NULL)
            {
              fprintf(f, "  base[0]=%p base[1]=%p  (s0=%p s1=%p)\n",
                      base[0], base[1], (void*)p0, (void*)ps);
            }
          }
          fprintf(f, "  halconc=%p as_abs=%p as_rva=%p\n", (void*)hc,
                    (void*)as_abs, (void*)as_rva);
            __try { fprintf(f, "  rva_text=[%.40s]\n", as_rva); }
            __except (EXCEPTION_EXECUTE_HANDLER) { fprintf(f, "  rva_text unreadable\n"); }
            __try
            {
              unsigned char* v = (unsigned char*)as_abs;
              fprintf(f, "  abs[0..31]=");
              for (q = 0; q < 32; q++)
                fprintf(f, "%02x", v[q]);
              fprintf(f, " text=[%.40s]\n", (char*)v);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) { fprintf(f, "  abs unreadable\n"); }
          }
        }
        fflush(f);
        fclose(f);
      }
    }
    HProcFail(proc_handle, HTS_ERR_FILE_MODE);
    return;
  }

  f = (HtsFileObj*)calloc(1, sizeof(HtsFileObj));
  if (f == NULL)
    return;
  f->flags = idx == 0 || idx == 3 ? HTS_FILE_READ : HTS_FILE_WRITE;
  f->mode  = idx >= 3 ? HTS_FILE_BINARY : HTS_FILE_TEXT;

  if (strcmp(name, "standard") == 0)
  {
    f->fp       = stdout;
    f->no_close = 1;
    f->mode     = HTS_FILE_TEXT;
    f->flags    = HTS_FILE_WRITE;
  }
  else if (strcmp(name, "error") == 0)
  {
    f->fp       = stderr;
    f->no_close = 1;
    f->mode     = HTS_FILE_TEXT;
    f->flags    = HTS_FILE_WRITE;
  }
  else
  {
    f->fp = HtsFopenUtf8(name, g_file_modes[idx]);
    if (f->fp == NULL)
    {
      free(f);
      HProcFail(proc_handle, HTS_ERR_FILE_OPEN);
      return;
    }
  }

  h = HtsHandleNew(HTS_HANDLE_FILE, "file", "file", f);
  if (h == NULL)
  {
    HtsFileDestroy(f);
    return;
  }
  {
    void* value = h;
    HtsOutOwnedHandles(proc_handle, 0, &value, 1);
  }
}

void HtsOpCloseFile(Hproc_handle proc_handle)
{
  HProcParam* p = HtsInCtrl(proc_handle, 0);
  HtsFileObj* f = HtsInFile(proc_handle, 0);

  if (p == NULL || p->num != 1)
  {
    HProcFail(proc_handle, HTS_ERR_FILE_MODE);
    return;
  }
  if (f == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_FILE_MODE);
    return;
  }
  if (f->fp != NULL && !f->no_close && fclose(f->fp) != 0)
  {
    f->fp = NULL;
    HProcFail(proc_handle, HTS_ERR_FILE_NOT_CLOSED);
    return;
  }
  f->fp = NULL;
}

/* ---- fwrite_string ------------------------------------------------------ */

void HtsOpFWriteString(Hproc_handle proc_handle)
{
  HtsFileObj* f = HtsInFile(proc_handle, 0);
  HProcParam* p = HtsInCtrl(proc_handle, 1);
  INT4_8      i;
  int         write_failed = 0;

  if (f == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_FILE_MODE);
    return;
  }
  if (p == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_WRONG_CTRL_PAR);
    return;
  }
  if (f->mode == HTS_FILE_BINARY)
  {
    HProcFail(proc_handle, HTS_ERR_FILE_NOT_TEXT);
    return;
  }
  if ((f->flags & HTS_FILE_WRITE) == 0)
  {
    HProcFail(proc_handle, HTS_ERR_FILE_MODE);
    return;
  }
  /* The shipped runtime writes every tuple element back to back: strings
     verbatim, integers in decimal, reals with printf %f (six decimals).
     An empty tuple is a no-op. */
  for (i = 0; i < p->num; i++)
  {
    int type = HtsElemType(p, i);

    if (type == 4)
    {
      char const* s = HtsElemString(p, i);
      if (fprintf(f->fp, "%s", s != NULL ? s : "") < 0)
        write_failed = 1;
    }
    else if (type == 2)
    {
      if (fprintf(f->fp, "%f", HtsElemDouble(p, i)) < 0)
        write_failed = 1;
    }
    else
    {
      if (fprintf(f->fp, "%lld", (long long)HtsElemLong(p, i)) < 0)
        write_failed = 1;
    }
  }
  if (write_failed)
    HProcFail(proc_handle, HTS_ERR_FILE_WRITE);
}

/* ---- fread_line / fread_string ------------------------------------------ */

/* Growable line buffer: the shipped runtime also reallocates (HXReallocLocal
   in IOFReadLine) because a line has no documented length limit. */
typedef struct
{
  char*  buf;
  size_t cap;
  size_t len;
} HtsTextBuf;

static bool HtsTextBufPut(HtsTextBuf* b, char c)
{
  if (b->len + 1 >= b->cap)
  {
    size_t cap = b->cap == 0 ? 256 : b->cap * 2;
    char*  buf = (char*)realloc(b->buf, cap);

    if (buf == NULL)
      return false;
    b->buf = buf;
    b->cap = cap;
  }
  b->buf[b->len++] = c;
  b->buf[b->len]   = '\0';
  return true;
}

/* Reads through the terminating newline, exactly like IOFReadLine. */
void HtsOpFReadLine(Hproc_handle proc_handle)
{
  HtsFileObj* f    = HtsInFile(proc_handle, 0);
  HtsTextBuf  b;
  INT4_8      eof = 0;
  char const* out = "";

  if (f == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_FILE_MODE);
    return;
  }
  if (f->mode == HTS_FILE_BINARY)
  {
    HProcFail(proc_handle, HTS_ERR_FILE_NOT_TEXT);
    return;
  }
  if ((f->flags & HTS_FILE_READ) == 0)
  {
    HProcFail(proc_handle, HTS_ERR_FILE_MODE);
    return;
  }
  b.buf = NULL;
  b.cap = 0;
  b.len = 0;
  for (;;)
  {
    int c = fgetc(f->fp);

    if (c == EOF)
    {
      if (b.len == 0)
        eof = 1;
      break;
    }
    if (!HtsTextBufPut(&b, (char)c))
      break;
    if (c == '\n')
      break;
  }
  if (b.buf != NULL)
    out = b.buf;
  HtsOutStrings(proc_handle, 0, &out, 1);
  HtsOutLongs(proc_handle, 1, &eof, 1);
  free(b.buf);
}

/* Skips leading whitespace and reads up to the next one (IOFReadString calls
   HIsSpace twice per character, this is the same walk). */
void HtsOpFReadString(Hproc_handle proc_handle)
{
  HtsFileObj* f    = HtsInFile(proc_handle, 0);
  HtsTextBuf  b;
  INT4_8      eof = 0;
  char const* out = "";
  int         c;

  if (f == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_FILE_MODE);
    return;
  }
  if (f->mode == HTS_FILE_BINARY)
  {
    HProcFail(proc_handle, HTS_ERR_FILE_NOT_TEXT);
    return;
  }
  if ((f->flags & HTS_FILE_READ) == 0)
  {
    HProcFail(proc_handle, HTS_ERR_FILE_MODE);
    return;
  }
  b.buf = NULL;
  b.cap = 0;
  b.len = 0;
  do
  {
    c = fgetc(f->fp);
  } while (c == ' ' || c == '\t' || c == '\r' || c == '\n');
  while (c != EOF && c != ' ' && c != '\t' && c != '\r' && c != '\n')
  {
    if (!HtsTextBufPut(&b, (char)c))
      break;
    c = fgetc(f->fp);
  }
  if (b.len == 0)
    eof = 1;
  if (b.buf != NULL)
    out = b.buf;
  HtsOutStrings(proc_handle, 0, &out, 1);
  HtsOutLongs(proc_handle, 1, &eof, 1);
  free(b.buf);
}

/* ---- delete_file / file_exists ------------------------------------------ */

void HtsOpDeleteFile(Hproc_handle proc_handle)
{
  char const* name = HtsInString(proc_handle, 0);

  if (name == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_WRONG_CTRL_PAR);
    return;
  }
  if (HtsRemoveUtf8(name) < 0)
  {
    HProcFail(proc_handle, HTS_ERR_FILE_NOT_FOUND);
    return;
  }
}

void HtsOpFileExists(Hproc_handle proc_handle)
{
  char const* name = HtsInString(proc_handle, 0);
  INT4_8      exists = 0;

  if (name == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_WRONG_CTRL_PAR);
    return;
  }
  /* HAccess(proc, name, 0) -- a directory counts as existing too (measured). */
  exists = HtsAccessUtf8(name) == 0 ? 1 : 0;
  HtsOutLongs(proc_handle, 0, &exists, 1);
}

/* ---- fnew_line / fread_char --------------------------------------------- */

/* IOFNewLine @0xDD4C80: a binary stream answers 5280, then the newline is
   written with the same fprintf call IOFWriteString uses, so a text stream
   turns it into CRLF. */
void HtsOpFNewLine(Hproc_handle proc_handle)
{
  HtsFileObj* f = HtsInFile(proc_handle, 0);

  if (f == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_FILE_MODE);
    return;
  }
  if (f->mode == HTS_FILE_BINARY)
  {
    HProcFail(proc_handle, HTS_ERR_FILE_NOT_TEXT);
    return;
  }
  if (fputc('\n', f->fp) == EOF)
  {
    HProcFail(proc_handle, HTS_ERR_FILE_WRITE);
    return;
  }
}

/* Byte length of a UTF-8 sequence from its first byte. */
static int HtsUtf8Length(int b)
{
  if (b < 0x80)
    return 1;
  if ((b & 0xE0) == 0xC0)
    return 2;
  if ((b & 0xF0) == 0xE0)
    return 3;
  if ((b & 0xF8) == 0xF0)
    return 4;
  return 1;
}

/* IOFReadChar @0xDD2BC0: binary stream -> 5280, unreadable -> 5216, and at
   end of file the character is the three letter word "eof" (measured: the
   fourth read of a three character file answers "eof" and every read after it
   answers "eof" again).  A multi byte character is read whole. */
void HtsOpFReadChar(Hproc_handle proc_handle)
{
  HtsFileObj* f = HtsInFile(proc_handle, 0);
  char        buf[8];
  char const* out;
  int         first;
  int         len;
  int         k;

  if (f == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_FILE_MODE);
    return;
  }
  if (f->mode == HTS_FILE_BINARY)
  {
    HProcFail(proc_handle, HTS_ERR_FILE_NOT_TEXT);
    return;
  }
  if ((f->flags & HTS_FILE_READ) == 0)
  {
    HProcFail(proc_handle, HTS_ERR_FILE_MODE);
    return;
  }
  first = fgetc(f->fp);
  if (first == EOF)
  {
    out = "eof";
    HtsOutStrings(proc_handle, 0, &out, 1);
    return;
  }
  buf[0] = (char)first;
  len    = HtsUtf8Length(first);
  for (k = 1; k < len; k++)
  {
    int c = fgetc(f->fp);

    if (c == EOF)
      break;
    buf[k] = (char)c;
  }
  buf[k] = '\0';
  out    = buf;
  HtsOutStrings(proc_handle, 0, &out, 1);
}

/* ---- copy_file / make_dir / remove_dir ---------------------------------- */

static int HtsWmkdirUtf8(char const* path)
{
  wchar_t* wpath;
  wchar_t* lng;
  int      rc;

  wpath = HtsWideFromUtf8(path);
  if (wpath == NULL)
    return -1;
  rc = _wmkdir(wpath);
  if (rc != 0)
  {
    lng = HtsLongPathForm(wpath);
    if (lng != NULL)
    {
      rc = _wmkdir(lng);
      free(lng);
    }
  }
  free(wpath);
  return rc;
}

static int HtsWrmdirUtf8(char const* path)
{
  wchar_t* wpath;
  wchar_t* lng;
  int      rc;

  wpath = HtsWideFromUtf8(path);
  if (wpath == NULL)
    return -1;
  rc = _wrmdir(wpath);
  if (rc != 0)
  {
    lng = HtsLongPathForm(wpath);
    if (lng != NULL)
    {
      rc = _wrmdir(lng);
      free(lng);
    }
  }
  free(wpath);
  return rc;
}

/* copy_file(SourceFile, DestinationFile : : )

   Measured against bin/hrun.exe: an unreadable source and an unwritable
   destination both answer 5215 "Error while opening the file"; an existing
   destination is truncated; and copying a file onto itself leaves the content
   intact, which is why the source is read whole before the destination is
   opened. */
void HtsOpCopyFile(Hproc_handle proc_handle)
{
  char const* src = HtsInString(proc_handle, 0);
  char const* dst = HtsInString(proc_handle, 1);
  FILE*       in;
  FILE*       out;
  char*       data;
  size_t      len  = 0;
  size_t      cap  = 65536;
  size_t      n;

  if (src == NULL || dst == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_WRONG_CTRL_PAR);
    return;
  }
  in = HtsFopenUtf8(src, "rb");
  if (in == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_FILE_OPEN);
    return;
  }
  data = (char*)malloc(cap);
  if (data == NULL)
  {
    fclose(in);
    return;
  }
  for (;;)
  {
    if (len == cap)
    {
      char* grown = (char*)realloc(data, cap * 2);

      if (grown == NULL)
      {
        free(data);
        fclose(in);
        return;
      }
      data = grown;
      cap *= 2;
    }
    n = fread(data + len, 1, cap - len, in);
    len += n;
    if (n == 0)
      break;
  }
  if (ferror(in))
  {
    free(data);
    fclose(in);
    HProcFail(proc_handle, HTS_ERR_FILE_READ);
    return;
  }
  fclose(in);

  out = HtsFopenUtf8(dst, "wb");
  if (out == NULL)
  {
    free(data);
    HProcFail(proc_handle, HTS_ERR_FILE_OPEN);
    return;
  }
  if (len > 0 && fwrite(data, 1, len, out) != len)
  {
    fclose(out);
    free(data);
    HProcFail(proc_handle, HTS_ERR_FILE_WRITE);
    return;
  }
  fclose(out);
  free(data);
}

/* make_dir(DirName : : ) -- HMkDir @0x845600 transcodes and calls _mkdir; any
   failure answers 5282 "Cannot create directory" (measured, including an
   existing directory and a missing parent). */
void HtsOpMakeDir(Hproc_handle proc_handle)
{
  char const* name = HtsInString(proc_handle, 0);

  if (name == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_WRONG_CTRL_PAR);
    return;
  }
  if (HtsWmkdirUtf8(name) != 0)
  {
    HProcFail(proc_handle, HTS_ERR_MAKE_DIR);
    return;
  }
}

/* remove_dir(DirName : : ) -- HRmDir @0x845700, 5283 on failure. */
void HtsOpRemoveDir(Hproc_handle proc_handle)
{
  char const* name = HtsInString(proc_handle, 0);

  if (name == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_WRONG_CTRL_PAR);
    return;
  }
  if (HtsWrmdirUtf8(name) != 0)
  {
    HProcFail(proc_handle, HTS_ERR_REMOVE_DIR);
    return;
  }
}
/* ---- list_files --------------------------------------------------------- */

typedef struct
{
  int files;
  int directories;
  int max_depth; /* -1: unbounded */
  int max_files; /* -1: unbounded */
} HtsListOptions;

typedef struct
{
  char** items;
  size_t count;
  size_t cap;
} HtsStringList;

static bool HtsStringListAdd(HtsStringList* l, char const* s)
{
  char* copy;
  char** items;

  if (l->count == l->cap)
  {
    size_t cap = l->cap == 0 ? 16 : l->cap * 2;
    items = (char**)realloc(l->items, cap * sizeof(char*));
    if (items == NULL)
      return false;
    l->items = items;
    l->cap   = cap;
  }
  copy = (char*)malloc(strlen(s) + 1);
  if (copy == NULL)
    return false;
  strcpy(copy, s);
  l->items[l->count++] = copy;
  return true;
}

static void HtsStringListFree(HtsStringList* l)
{
  size_t i;

  for (i = 0; i < l->count; i++)
    free(l->items[i]);
  free(l->items);
  l->items = NULL;
  l->count = 0;
  l->cap   = 0;
}

static int HtsCompareStrings(void const* a, void const* b)
{
  return strcmp(*(char* const*)a, *(char* const*)b);
}

/* Copies `in` into a native directory form: '/' becomes '\' and a trailing
   separator is dropped (list_files answers "dir\\name", never "dir\\\\name"). */
static char* HtsNativeDir(char const* in)
{
  size_t n = strlen(in);
  char*  out = (char*)malloc(n + 2);
  size_t i;

  if (out == NULL)
    return NULL;
  for (i = 0; i < n; i++)
    out[i] = in[i] == '/' ? '\\' : in[i];
  out[n] = '\0';
  while (n > 0 && out[n - 1] == '\\' && !(n == 3 && out[1] == ':'))
    out[--n] = '\0';
  return out;
}

static bool HtsListWalk(char const* dir, HtsListOptions const* opt, int depth,
                        HtsStringList* out)
{
  wchar_t*        wdir;
  wchar_t         pattern[MAX_PATH * 2];
  WIN32_FIND_DATAW fd;
  HANDLE          find;
  bool            ok = true;

  wdir = HtsWideFromUtf8(dir);
  if (wdir == NULL)
    return false;
  if (wcslen(wdir) + 3 >= MAX_PATH * 2)
  {
    free(wdir);
    return false;
  }
  wcscpy(pattern, wdir);
  wcscat(pattern, L"\\*");
  find = FindFirstFileW(pattern, &fd);
  free(wdir);
  if (find == INVALID_HANDLE_VALUE)
    return depth == 0 ? false : true;

  do
  {
    char     name[4096];
    char*    full;
    size_t   need;
    int      is_dir;
    bool     skip;

    if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
      continue;
    if (WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, sizeof name,
                            NULL, NULL) <= 0)
      continue;
    is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    skip   = is_dir ? !opt->directories : !opt->files;
    need   = strlen(dir) + strlen(name) + 3;
    full   = (char*)malloc(need);
    if (full == NULL)
    {
      ok = false;
      break;
    }
    snprintf(full, need, "%s\\%s%s", dir, name, is_dir ? "\\" : "");
    if (!skip)
    {
      if (!HtsStringListAdd(out, full))
        ok = false;
      if (ok && opt->max_files >= 0 && (int)out->count >= opt->max_files)
      {
        free(full);
        break;
      }
    }
    if (ok && is_dir && (opt->max_depth < 0 || depth + 1 < opt->max_depth))
    {
      char* sub = (char*)malloc(need);

      if (sub != NULL)
      {
        snprintf(sub, need, "%s\\%s", dir, name);
        if (!HtsListWalk(sub, opt, depth + 1, out))
          ok = ok && depth > 0;
        free(sub);
      }
    }
    free(full);
  } while (FindNextFileW(find, &fd));

  FindClose(find);
  return ok;
}

void HtsOpListFiles(Hproc_handle proc_handle)
{
  char const*      directory = HtsInString(proc_handle, 0);
  HProcParam*      opts      = HtsInCtrl(proc_handle, 1);
  HtsListOptions   o;
  HtsStringList    list;
  char*            dir;
  INT4_8           n;
  bool             ok;

  if (directory == NULL || opts == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_WRONG_CTRL_PAR);
    return;
  }
  o.files       = 0;
  o.directories = 0;
  o.max_depth   = 1;
  o.max_files   = -1;
  for (n = 0; n < opts->num; n++)
  {
    char const* s;

    if (!HtsElemIsString(opts, n))
    {
      HProcFail(proc_handle, HTS_ERR_WRONG_CTRL_PAR);
      return;
    }
    s = HtsElemString(opts, n);
    if (strcmp(s, "files") == 0)
      o.files = 1;
    else if (strcmp(s, "directories") == 0)
      o.directories = 1;
    else if (strcmp(s, "recursive") == 0)
      o.max_depth = -1;
    else if (strcmp(s, "follow_links") == 0)
      ; /* reparse points are followed by default on this platform */
    else if (strncmp(s, "max_depth", 9) == 0)
      o.max_depth = atoi(s + 9);
    else if (strncmp(s, "max_files", 9) == 0)
      o.max_files = atoi(s + 9);
    else
    {
      char const* lp = getenv("HTS_LISTFILES_DBG");

      if (lp != NULL && lp[0] != '\0')
      {
        FILE* f = fopen(lp, "a");

        if (f != NULL)
        {
          fprintf(f, "list_files invalid option index=%lld text=[%s]\n",
                  (long long)n, s != NULL ? s : "(null)");
          fclose(f);
        }
      }
      HProcFail(proc_handle, HTS_ERR_WRONG_CTRL_PAR);
      return;
    }
  }
  if (!o.files && !o.directories)
  {
    HProcFail(proc_handle, HTS_ERR_WRONG_CTRL_PAR);
    return;
  }

  dir = HtsNativeDir(directory);
  if (dir == NULL)
    return;
  list.items = NULL;
  list.count = 0;
  list.cap   = 0;
  ok         = HtsListWalk(dir, &o, 0, &list);
  free(dir);
  if (!ok && list.count == 0)
  {
    HtsStringListFree(&list);
    HProcFail(proc_handle, HTS_ERR_FILE_NOT_FOUND);
    return;
  }
  if (list.count > 1)
    qsort(list.items, list.count, sizeof(char*), HtsCompareStrings);
  HtsOutStrings(proc_handle, 0, (char const* const*)list.items,
                (INT4_8)list.count);
  HtsStringListFree(&list);
}