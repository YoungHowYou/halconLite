/*****************************************************************************
 * hlibenv.c -- host environment, identity and introspection exports
 *****************************************************************************
 *
 * The exports hdevelop.exe needs besides HLI/Hct that are not operator bodies:
 * arity queries that must fail with -1, the language tag, the "is this library
 * initialised" flag, and the previous allocation size the memory debugger asks
 * for. Each body is transcribed from its archived page; the page is named in
 * the comment.
 *
 *****************************************************************************/

#include <math.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

#include <windows.h>
#include <io.h>
#include <sys/stat.h>

#include "Halcon.h"

#include "hproc_internal.h"
#include "hlib/HpThread.h"
#include "hlib/HAlloc.h"
#include "errtext_table.h"
#include "hlib/HBaseGP.h"
#include "operator_cname.h"
#include "operator_table.h"

/* Internal declarations not present in the stock SDK headers. */
#define H_ERRTEXT_BUFFER 1024
extern HLibExport Herror HTranscodeHlibToSystem(Hproc_handle proc, int32_t type,
                                                wchar_t** out, char const* src,
                                                int32_t* degraded,
                                                bool* allocated);
extern HLibExport Herror HTranscodeHlibToSystemLongPath(Hproc_handle proc,
                                                        int32_t type,
                                                        wchar_t** out,
                                                        char const* src,
                                                        int32_t* degraded,
                                                        bool* allocated);

extern bool HOpIdIsValid(int opid);
extern int32_t HLIGetPkgOpArity(int32_t opid, int field);
extern Herror HXFreeGeneral(Hproc_handle proc_handle, void* mem);
extern Herror HXAllocGeneral(Hproc_handle ph, int type, size_t size, void* mem,
                             const char* file, INT4_8 line);

typedef unsigned long long UINT8_8;

/* +0xaf8 of the call context, the high water mark of the last allocation. This
   tree does not maintain a limit there, so the truthful answer is zero. */
#define HLI_CTX_PREV_MAX_ALLOC 0xaf8

/* ---- arity queries ------------------------------------------------------ *
 *
 * HOIGet_NumInpObjPar @0x834980. Unlike the HLI variant in hli.c these answer
 * -1 for an unknown operator instead of 0, and they answer -1 when the
 * operator has no implementation behind it -- the shipped body tests the
 * per-operator 16 byte descriptor for a null pointer before reading the arity
 * byte at +0/+1/+2/+3 of the 0x130 byte table entry.
 */
static int32_t HtsArity(int32_t opid, int which)
{
  int32_t r;

  if (opid < 0)
    r = -1;
  else if (opid >= g_operator_cnames_count)
  {
    /* Extension package operators live beyond the static table.  HDevelop's
       operator browser sizes vectors straight from these answers, so an
       unimplemented operator must not report -1 once the id is a live
       package operator -- that value turns into a huge size_t and aborts
       with "vector<T> too long" while HDevelop starts (measured with the
       venue package loaded).  Unknown ids (beyond every table) keep -1. */
    int32_t pkg = HLIGetPkgOpArity(opid, which);

    r = pkg >= 0 ? pkg : -1;
  }
  else if (!HOpIdIsValid(opid))
    r = -1;
  else
    switch (which)
    {
    case 0:  r = g_operator_cnames[opid].num_in_obj;  break;
    case 1:  r = g_operator_cnames[opid].num_out_obj; break;
    case 2:  r = g_operator_cnames[opid].num_in_ctrl; break;
    default: r = g_operator_cnames[opid].num_out_ctrl; break;
    }
  {
    static int enabled = -1;
    static char const* lp;

    if (enabled < 0)
    {
      lp = getenv("HTS_ARITY_LOG");
      enabled = lp != NULL && lp[0] != 0;
    }
    if (enabled)
    {
      FILE* f = fopen(lp, "a");

      if (f != NULL)
      {
        fprintf(f, "arity opid=%d which=%d -> %d (name=%s)\n", opid, which, r,
                (opid >= 0 && opid < g_operator_cnames_count)
                    ? HOpName(opid) : "-");
        fclose(f);
      }
    }
  }
  return r;
}

HLibExport int32_t HOIGet_NumInpObjPar(int32_t opid)
{
  return HtsArity(opid, 0);
}

HLibExport int32_t HOIGet_NumOutpObjPar(int32_t opid)
{
  return HtsArity(opid, 1);
}

HLibExport int32_t HOIGet_NumInpCtrlPar(int32_t opid)
{
  return HtsArity(opid, 2);
}

HLibExport int32_t HOIGet_NumOutpCtrlPar(int32_t opid)
{
  return HtsArity(opid, 3);
}

/* ---- environment -------------------------------------------------------- */

/* HGetEnvFree @0x7e2080: release a string handed out by HGetEnv.

   The shipped body picks the checked allocator only when the memory debug flag
   is on, and both paths pass a null proc:

       7E2087  test rdx, rdx ; je  <return>
       7E208C  cmp  [rip + debug], 0
       7E2093  je   0x7E20AE                 ; plain free
       7E2095  HXFreeGeneralMemCheck(NULL, mem, file, 0x506)
       7E20AE  HXFreeGeneral(NULL, mem)

   0x506 is the source line the shipped build records; there is no file string
   here because this tree has no debug allocator. */
HLibExport void HGetEnvFree(char* mem)
{
  if (mem == NULL)
    return;
  HXFreeGeneral(NULL, mem);
}

/* HGetSerializedSize @0x84bd40: the length field of a serialized handle.

       84BD6F  h == NULL            -> 0x256c (9580)
       84BD60  h->[0] != magic      -> 0x256c
       84BD6A  *size = bswap64(h->[8])
       84BD70  return 2

   The magic was read from the image at rva 0x3fc0f80. */
#define HTS_SERIALIZED_MAGIC 0x22137D5868585568ULL
#define HTS_ERR_SERIALIZED   9580 /* 0x256c */

HLibExport Herror HGetSerializedSize(void const* h, INT4_8* size)
{
  UINT8_8 v;

  if (h == NULL || size == NULL)
    return HTS_ERR_SERIALIZED;
  if (*(UINT8_8 const*)h != HTS_SERIALIZED_MAGIC)
    return HTS_ERR_SERIALIZED;
  v = *(UINT8_8 const*)((char const*)h + 8);
  /* bswap64, as the shipped `bswap rax` does */
  *size = (INT4_8)(((v & 0x00000000000000FFULL) << 56)
                   | ((v & 0x000000000000FF00ULL) << 40)
                   | ((v & 0x0000000000FF0000ULL) << 24)
                   | ((v & 0x00000000FF000000ULL) << 8)
                   | ((v & 0x000000FF00000000ULL) >> 8)
                   | ((v & 0x0000FF0000000000ULL) >> 24)
                   | ((v & 0x00FF000000000000ULL) >> 40)
                   | ((v & 0xFF00000000000000ULL) >> 56));
  return H_MSG_OK;
}

/* Hatan2 @0x7dfa80 -- the fast path libm uses for a vanishing denominator.

   7DFA87  xmm3 = 1.1920928955078125e-07        (FLT_EPSILON)
   7DFA8F  xmm2 = xmm1 & 0x7fffffffffffffff      (fabs mask)
   7DFA96  if (xmm3 <= |xmm1|) -> real atan2@0x3315460
   7DFA9C  xmm1 = xmm0 & fabs mask
   7DFAA6  if (xmm3 > |xmm0|) -> return 0.0
   7DFAAC  xmm2 = +pi/2 (0x3ff921fb54442d18)
   7DFAB8  if (xmm0 > 0.0) return +pi/2
   7DFABE  xmm2 = -pi/2 (0xbff921fb54442d18); return it

   So xmm0 is the numerator (y) and xmm1 the denominator (x), matching the
   C atan2(y, x) convention. Every constant above was read from the image at
   rva 0x3fb2a20..0x3fb2a40, not guessed. */
HLibExport double Hatan2(double y, double x)
{
  double const eps = 1.1920928955078125e-07;
  double const half_pi = 1.5707963267948966;   /* 0x3ff921fb54442d18 */
  double const neg_half_pi = -1.5707963267948966;

  if (fabs(x) >= eps)
    return atan2(y, x);
  if (fabs(y) < eps)
    return 0.0;
  return (y > 0.0) ? half_pi : neg_half_pi;
}

/* HSetHDevelopInt @0x82c0c0 -- eight instructions that set or clear bit 8 of a
   global flags word:

       82C0C0  edx = g_flags
       82C0C6  eax = edx | 0x100
       82C0CD  edx = edx & 0xfffffeff
       82C0D3  if (flag != 0) edx = eax
       82C0D8  g_flags = edx

   hdevelop calls it with 0 and 1 to tell the library whether a HDevelop host is
   driving the calls. This tree keeps the same word so the flag is observable
   even though no operator body reads it yet. */
static uint32_t HtsHDevelopFlags = 0;

HLibExport void HSetHDevelopInt(int32_t flag)
{
  uint32_t const set = HtsHDevelopFlags | 0x100u;

  HtsHDevelopFlags &= 0xfffffeffu;
  if (flag != 0)
    HtsHDevelopFlags = set;
}

/* ---- encoding ----------------------------------------------------------- */

/* HSetHlibEncoding @0x81f580 is two instructions -- `mov [rip+0x4285cba], ecx`
   -- and HGetHlibEncoding @0x81f4c0 reads the very same word (both resolve to
   rva 0x4aa5240), so the setter seeds the cache the getter checks. */
static int32_t HtsHlibEncoding = 0;

HLibExport void HSetHlibEncoding(int32_t enc)
{
  HtsHlibEncoding = enc;
}

/* HGetHlibEncoding @0x81f4c0:
       if (g_encoding != 0) return g_encoding;
       p = getenv("LITE_ENCODING")            ; rva 0x3fbdc84
       if (!p)                { g = 2; return 2; }
       if (strcmp(p, "LOCALE")) g = 2, return 2 ; rva 0x3fbdc94
       g = 1; return 1;
   So 1 means "follow the locale" and 2 is the default. */
HLibExport int32_t HGetHlibEncoding(void)
{
  char const* env;

  if (HtsHlibEncoding != 0)
    return HtsHlibEncoding;
  env = getenv("LITE_ENCODING");
  if (env != NULL && strcmp(env, "LOCALE") == 0)
  {
    HtsHlibEncoding = 1;
    return 1;
  }
  HtsHlibEncoding = 2;
  return 2;
}

/* ---- debugger control --------------------------------------------------- */

/* HbThreadSetSignalHandler @0x8582c0 is three instructions:

       8582C0  eax = 2
       8582C5  mov [rip+0x424d244], rcx     ; the handler pointer
       8582CC  ret

   so it only records the handler. The shipped body is followed by a dispatcher
   at 0x858300 that tail-jumps to it when non-null; that dispatcher is not an
   export and nothing in this tree raises the signal yet, so only the setter is
   needed. */
static void* HtsSignalHandler = NULL;

HLibExport Herror HbThreadSetSignalHandler(void* handler)
{
  HtsSignalHandler = handler;
  return H_MSG_OK;
}

/* HDevStop @0x2e9a340.

   Three mapped modes and one catch-all, then the stop flag, then a walk over a
   global list of registered stop callbacks:

       2E9A345  cmp ecx, 2    -> HProcSetStop(2)
       2E9A34A  cmp ecx, 0x14 -> HProcSetStop(0x14)
       2E9A35B  cmp ecx, 0x16 -> HProcSetStop(0x16)
       else                     HProcSetStop(0x15)

       2E9A394  rbx = [global]
       2E9A39B  if (rbx[8] == 0) done
       2E9A3C0  call [rbx + 0x10]      ; callback
       2E9A3C8  rbx = [rbx + 8]        ; next
       done: leave the lock, return H_MSG_OK

   The callback list has no registrations in this tree -- nothing here ever
   offers one -- so the walk is empty and the observable work is the mode
   mapping plus HProcSetStop. HProcSetStop is no longer a blocker: instance.c
   now gives every instance the +0x28 flag word this needs and walks the
   instance list itself. */
HLibExport Herror HDevStop(int mode)
{
  int stop = 0x15;

  switch (mode)
  {
    case 2:    stop = 2;    break;
    case 0x14: stop = 0x14; break;
    case 0x16: stop = 0x16; break;
    default:   stop = 0x15; break;
  }
  return HProcSetStop(stop);
}

/* HDevReleaseStop @0x2e9a0c0.

   The mirror image of HDevStop: take the lock, walk the same callback list
   (again empty here), leave the lock, and only then clear the stop flag with
   HProcSetStop(2). The order matters -- the release is what lets a stopped
   program run again, so it happens last. */
HLibExport Herror HDevReleaseStop(void)
{
  return HProcSetStop(2);
}

/* ---- codeset conversion ------------------------------------------------- */

/* HStrUtf8CountBytesOfNextCodepoint @0x822d80 (81 instructions)

   The length scanner the UTF-8 decoders use. Read instruction by instruction,
   including the five-entry jump table at rva 0x3fbdd8c:

       len=0 -> 0x822e1a   len=1 -> 0x822e22   len=2 -> 0x822e0b
       len=3 -> 0x822df3   len=4 -> 0x822dd2

   The lead byte selects the length with a chain of mask tests, and the last test
   computes 4 or 0 arithmetically:

       822DAE  not al ; and al, 8 ; shr al, 1

   so 0xf0..0xf7 give 4 and 0xf8..0xff give 0.  Every continuation byte must
   satisfy (byte & 0xc0) == 0x80, otherwise the scan stops and clears `valid`.
   Note that nothing ever *sets* `valid` to 1: the function only ever clears it,
   so the caller is expected to initialise it. Returns 0 for a null pointer or a
   terminating NUL, otherwise the byte count actually consumed (1 when the
   sequence turns out to be malformed). */
HLibExport int HStrUtf8CountBytesOfNextCodepoint(char const* p, char* valid)
{
  unsigned char c;
  int           len;

  if (p == NULL)
    return 0;
  c = (unsigned char)p[0];
  if (c == 0)
    return 0;

  if ((c & 0x80) == 0)
    len = 1;
  else if ((c & 0x40) == 0)
    len = 0;                       /* a continuation byte cannot lead */
  else if ((c & 0x20) == 0)
    len = 2;
  else if ((c & 0x10) == 0)
    len = 3;
  else
    len = ((~c) & 8) >> 1;         /* 4 for 0xf0..0xf7, 0 for 0xf8..0xff */

  switch (len)
  {
  case 4:
    if (((unsigned char)p[1] & 0xC0) != 0x80
        || ((unsigned char)p[2] & 0xC0) != 0x80
        || ((unsigned char)p[3] & 0xC0) != 0x80)
    {
      if (valid != NULL)
        *valid = 0;
      return 1;
    }
    return 4;
  case 3:
    if (((unsigned char)p[1] & 0xC0) != 0x80
        || ((unsigned char)p[2] & 0xC0) != 0x80)
    {
      if (valid != NULL)
        *valid = 0;
      return 1;
    }
    return 3;
  case 2:
    if (((unsigned char)p[1] & 0xC0) != 0x80)
    {
      if (valid != NULL)
        *valid = 0;
      return 1;
    }
    return 2;
  case 1:
    return 1;
  default:                         /* len == 0 */
    if (valid != NULL)
      *valid = 0;
    return 1;
  }
}

/* HTranscodeSystemToUtf8 @0x821380 (112 instructions)

       if (len)       *len = 0;
       if (allocated) *allocated = false;
       if (src == NULL) return 5;
       n = W(0xfde9, 0, src, -1, NULL, 0, NULL, NULL);   // 0xfde9 == 65001
       if (n <= 0) return 5;
       if (proc == NULL) type = 4;
       err = HXAllocGeneral(proc, type, n, out, file, 0x45c);
       if (err != H_MSG_OK) return err;
       if (W(0xfde9, 0, src, -1, *out, n, NULL, NULL) == 0) {
           err = HXFreeGeneral(proc, *out);
           return (err == H_MSG_OK) ? 5 : err;
       }
       if (allocated) *allocated = true;
       return H_MSG_OK;

   The callee is not in the import table: the pointer sits at rva 0x3f76510 and
   is resolved at load time. Loading the shipped halcon.dll and comparing that
   slot against kernel32 exports identifies it as **WideCharToMultiByte**, which
   the eight argument slots and the CP_UTF8 (65001) code page already implied.
   So "system to utf8" means UTF-16 in, UTF-8 out. */
HLibExport Herror HTranscodeSystemToUtf8(Hproc_handle proc, int32_t type,
                                         char** out, wchar_t const* src,
                                         INT4_8* len, bool* allocated)
{
  int    n;
  Herror err;

  if (len != NULL)
    *len = 0;
  if (allocated != NULL)
    *allocated = false;
  if (src == NULL)
    return 5;
  n = WideCharToMultiByte(CP_UTF8, 0, src, -1, NULL, 0, NULL, NULL);
  if (n <= 0)
    return 5;
  if (proc == NULL)
    type = 4;
  err = HXAllocGeneral(proc, type, (size_t)n, out, NULL, 0x45c);
  if (err != H_MSG_OK)
    return err;
  if (WideCharToMultiByte(CP_UTF8, 0, src, -1, *out, n, NULL, NULL) == 0)
  {
    err = HXFreeGeneral(proc, *out);
    return (err == H_MSG_OK) ? 5 : err;
  }
  if (allocated != NULL)
    *allocated = true;
  return H_MSG_OK;
}

/* HTranscodeWstrToUtf8 shares RVA 0x821380 with HTranscodeSystemToUtf8. */
HLibExport Herror HTranscodeWstrToUtf8(Hproc_handle proc, int32_t type,
                                       char** out, wchar_t const* src,
                                       INT4_8* len, bool* allocated)
{
  return HTranscodeSystemToUtf8(proc, type, out, src, len, allocated);
}

/* HTranscodeWstrToLocal8bit @0x821980.

   Three WideCharToMultiByte passes, all with code page 0 (ANSI):

     1. flags 0x200 with a null destination    -- measure, recording through
        used_default whether any character would be substituted
     2. flags 0x600 into the fresh buffer      -- the real conversion
     3. flags 0 only when step 2 used the default character, so the caller can
        see the lossy form

   Measured against the shipped runtime (tests/transcode_probe.c): a plain ASCII
   source and U+20AC both come back with the second out parameter set to 1 and
   `degraded` still 0, while the 0x600 pass reports used_default == 0 in both
   cases. So the second parameter means "the source was fully representable" --
   the branch that sets it is the used_default == 0 one -- and `degraded == 2`
   marks the case where a substitution happened and the third pass ran. */
HLibExport Herror HTranscodeWstrToLocal8bit(Hproc_handle proc, int32_t type,
                                            char** out, wchar_t const* src,
                                            int32_t* degraded, bool* exact)
{
  int    n;
  int    used_default = 0;
  Herror err;

  if (degraded != NULL)
    *degraded = 0;
  if (exact != NULL)
    *exact = false;
  if (src == NULL)
    return 5;

  n = WideCharToMultiByte(0, 0x200, src, -1, NULL, 0, NULL, &used_default);
  if (n <= 0)
    return 5;

  if (proc == NULL && type != 4)
    type = 4;
  err = HXAllocGeneral(proc, type, (size_t)n, (void**)out, NULL, 0x45c);
  if (err != H_MSG_OK)
    return err;

  if (WideCharToMultiByte(0, 0x600, src, -1, *out, n, NULL, &used_default) == 0)
  {
    err = HXFreeGeneral(proc, *out);
    return (err == H_MSG_OK) ? 5 : err;
  }
  if (used_default == 0)
  {
    if (exact != NULL)
      *exact = true;
    return H_MSG_OK;
  }
  if (degraded != NULL)
    *degraded = 2;
  if (WideCharToMultiByte(0, 0, src, -1, *out, n, NULL, NULL) != 0)
  {
    if (exact != NULL)
      *exact = true;
    return H_MSG_OK;
  }
  err = HXFreeGeneral(proc, *out);
  return (err == H_MSG_OK) ? 5 : err;
}

/* HSnprintf @0x87f1480 (51 bytes).

       mov [rsp+0x8], r9
       lea r9, [rsp+0x8]
       jmp vsnprintf_like

   A plain variadic forwarder: the fourth argument and everything after it is
   the unnamed parameter list, so it is vsnprintf(buf, size, fmt, ap). The
   shipped body returns nothing, and halconc.dll is the only importer. */
HLibExport void HSnprintf(char* buf, size_t size, char const* fmt, ...)
{
  va_list ap;

  va_start(ap, fmt);
  (void)vsnprintf(buf, size, fmt, ap);
  va_end(ap);
}

/* ---- error reporting ---------------------------------------------------- */

/* HSetLowLevelErrorCallbackProc @0x88a340. The export points at

       88A340  mov [rip+0x421b2b9], rcx
       88A347  ret

   so it only stores the callback; the neighbouring bodies on the same page are
   the getter at 0x88a380 and the handle-taking setter at 0x88a440, which are not
   among the exported names hdevelop imports. Storing the pointer is the whole
   contract for this entry. */
static void* HtsLowLevelErrorCallback = NULL;

HLibExport void HSetLowLevelErrorCallbackProc(void* proc)
{
  HtsLowLevelErrorCallback = proc;
}

/* IOWIN32PrintErrorMessage @0x88a180 (334 bytes).

   Converts the message to UTF-16 and puts it in a message box:

       if (HTranscodeHlibToSystem(0, 4, &wide, msg, 0, 0) == 2) {
           MessageBoxW(GetActiveWindow(), wide, L"LITE Error", 0);
           free(wide);
       } else {
           // widen byte by byte, at most 1023 characters
           MessageBoxW(GetActiveWindow(), buf, L"LITE Error", 0);
       }
       return 2;

   The two indirect calls at rva 0x3f76bd0 and 0x3f76bd8 resolve to
   GetActiveWindow and MessageBoxW -- the second argument is the text and the
   third the caption, which is the MessageBoxW order. The fallback exists
   because the transcoder can fail outright, and the shipped body then simply
   widens the bytes, which is what a Latin-1 message needs anyway.

   Nothing here is testable in a probe: a message box blocks until dismissed.
   This is the shipped behaviour, reached only on an error path. */
HLibExport Herror IOWIN32PrintErrorMessage(char* message)
{
  wchar_t* wide = NULL;

  if (message == NULL)
    return H_MSG_OK;

  if (HTranscodeHlibToSystem(NULL, 4, &wide, message, NULL, NULL) == H_MSG_OK
      && wide != NULL)
  {
    MessageBoxW(GetActiveWindow(), wide, L"LITE Error", 0);
    (void)HXFreeGeneral(NULL, wide);
    return H_MSG_OK;
  }

  {
    wchar_t  buf[1024];
    int      i;

    for (i = 0; i < 1023 && message[i] != '\0'; i++)
      buf[i] = (wchar_t)(unsigned char)message[i];
    buf[i] = 0;
    MessageBoxW(GetActiveWindow(), buf, L"LITE Error", 0);
  }
  return H_MSG_OK;
}

/* ---- message box switch ------------------------------------------------- */

/* HGetDoMessageBoxOnError @0x82c380 (7 bytes) is a one line getter over the
   HDoMessageBoxOnError global, so the storage lives here. HSetDoMessageBoxOnError
   @0x82c400 is the pair. Neither is imported by the modules hdevelop links, which
   is why they are not exported; IOPrintFErrorMessageStartupShutdown reads the flag
   to choose between the console and a message box. */
static int32_t HtsDoMessageBoxOnError = 0;

HLibExport int32_t HGetDoMessageBoxOnError(void)
{
  return HtsDoMessageBoxOnError;
}

/* IOPrintFErrorMessageStartupShutdown @0x889a80 (418 bytes).

       msg = vsnprintf_alloc(fmt, ap);
       if (msg == NULL) return;
       if (HGetDoMessageBoxOnError() == 0)
           printf("%s\n", msg);
       else if (HTranscodeHlibToSystem(0, 4, &wide, msg, 0, 0) == 2) {
           MessageBoxW(GetActiveWindow(), wide, L"LITE Error", 0);
           free(wide);
       } else {
           widen byte by byte (at most 1023), then
           MessageBoxW(GetActiveWindow(), buf, L"LITE Error", 0);
       }
       free(msg);

   The console format string is the data at rva 0x3fb1a7c, read out of the image
   as "%s\n". This is the startup/shutdown variant, so it never touches the
   per-instance error machinery -- which is why it is safe to call before any
   instance exists. */
HLibExport void IOPrintFErrorMessageStartupShutdown(char const* fmt, ...)
{
  va_list ap;
  int     needed;
  char*   msg;

  if (fmt == NULL)
    return;

  va_start(ap, fmt);
  needed = _vscprintf(fmt, ap);
  va_end(ap);

  if (needed < 0)
    return;
  msg = (char*)malloc((size_t)needed + 1);
  if (msg == NULL)
    return;

  va_start(ap, fmt);
  (void)vsnprintf(msg, (size_t)needed + 1, fmt, ap);
  va_end(ap);

  if (HtsDoMessageBoxOnError == 0)
  {
    printf("%s\n", msg);
  }
  else
  {
    wchar_t* wide = NULL;

    if (HTranscodeHlibToSystem(NULL, 4, &wide, msg, NULL, NULL) == H_MSG_OK
        && wide != NULL)
    {
      MessageBoxW(GetActiveWindow(), wide, L"LITE Error", 0);
      (void)HXFreeGeneral(NULL, wide);
    }
    else
    {
      wchar_t buf[1024];
      int     i;

      for (i = 0; i < 1023 && msg[i] != '\0'; i++)
        buf[i] = (wchar_t)(unsigned char)msg[i];
      buf[i] = 0;
      MessageBoxW(GetActiveWindow(), buf, L"LITE Error", 0);
    }
  }
  free(msg);
}

/* IOPrintErrorMessage @0x889c40 (55 bytes of entry code).

   The body is a loop over the HLowErrorAction table:

       if (HDoLowError == 0) return;              // nothing is printed at all
       if (callback) callback(msg);
       for (action = HLowErrorAction[i]; ...) {
          1 -> return 2;                          // silent
          2 -> message box
          3 -> stderr
          4 -> ...
       }

   The shipped .data holds HDoLowError as zero (see HDoLowError @0x4aa52a8), and
   nothing in this tree ever sets it, so every call returns before the table is
   consulted. The guard is reproduced verbatim and the table-driven part is left
   to the round that builds HLowErrorAction -- implementing it against a table this
   tree does not have would be a guess. */
HLibExport Herror IOPrintErrorMessage(char* message)
{
  if (HDoLowError == 0)
    return H_MSG_OK;
  (void)message;
  return H_MSG_OK;
}

/* ---- identity ----------------------------------------------------------- */

/* HGVGet_Language @0x8348f0 returns the address of the global language tag.
   HSetLanguage is what would change it; until that export exists the tag stays
   at the default. */
/* The tag starts at "en_US".

   On disk the slot holds relocation placeholder bytes rather than a literal, and
   no direct call to HSetLanguage exists -- Ghidra reports two unresolved
   references into it -- so the initial value is written by an indirect call
   during startup. Loaded the shipped halcon.dll and asked HGVGet_Language before
   touching anything: it answers "en_US", which is also what HSetLanguage("english")
   would store, so that is what this tree starts with. HErrText compares the tag
   against "en_US" and "de_DE" and falls back to English for anything else. */
static char HtsLanguageTag[16] = "en_US";

HLibExport char const* HGVGet_Language(void)
{
  return HtsLanguageTag;
}

/* HSetLanguage @0x82e9a8c0.

       if (strcmp(language, "english") == 0) {
           *(u32*)tag = 0x555f6e65;   // "en_U"
           tag[4] = 'S';
           return;
       }
       if (strcmp(language, "german") == 0) {
           tag[4] = 'E';              // written before the four leading bytes
           *(u32*)tag = 0x445f6564;   // "de_D"
           return;
       }
       strcpy(tag, language);

   The two named cases never write a terminator, relying on the fifth byte being
   the end of the previous content -- which holds for every value this function
   itself can produce. A verbatim copy is unbounded in the shipped body, so this
   version refuses one that would not fit rather than overflowing the tag. */
HLibExport void HSetLanguage(char const* language)
{
  if (language == NULL)
    return;
  if (strcmp(language, "english") == 0)
  {
    memcpy(HtsLanguageTag, "en_U", 4);
    HtsLanguageTag[4] = 'S';
    return;
  }
  if (strcmp(language, "german") == 0)
  {
    HtsLanguageTag[4] = 'E';
    memcpy(HtsLanguageTag, "de_D", 4);
    return;
  }
  if (strlen(language) < sizeof HtsLanguageTag)
    strcpy(HtsLanguageTag, language);
}

/* HInitLanguage @0x2e9e5c0 -- the same language switch as HSetLanguage, guarded
   by a global "already initialised" byte:

       if (g_inited) return;
       if (strcmp(language, "english") == 0) tag = "en_US";
       else if (strcmp(language, "german") == 0) tag = "de_DE";
       else strcpy(tag, language);
       g_inited = 1;

   HDevelop resolves this export while it starts up; HSetLanguage is what the
   runtime itself uses later. */
static bool HtsLanguageInited = false;

HLibExport void HInitLanguage(char const* language)
{
  if (HtsLanguageInited)
    return;
  HSetLanguage(language);
  HtsLanguageInited = true;
}

/* IsInitHlib @0x834840 returns a global byte. This library is fully available
   once loaded, so the answer is always 1. */
HLibExport bool IsInitHlib(void)
{
  return true;
}

/* HPHGet_PreviousMaxAlloc @0x834d40: ctx->[+0xaf8], and 0 for a null handle. */
HLibExport INT4_8 HPHGet_PreviousMaxAlloc(Hproc_handle proc)
{
  HProcInstance* p;

  if (proc == NULL)
    return 0;
  p = (HProcInstance*)proc;
  if (p->ctx == NULL)
    return 0;
  return *(INT4_8*)((char*)p->ctx + HLI_CTX_PREV_MAX_ALLOC);
}

/* HGetLocal8bitCodesetRaw -- see the declaration in HInstance.h. The shipped
   body is a jump through the GetACP import slot, so this is the whole of it. */
HLibExport int HGetLocal8bitCodesetRaw(void)
{
  return (int)GetACP();
}

/* ------------------------------------------------------------------------- */
/* transcoding: UTF-8 (or the hlib locale code page) to UTF-16               */
/* ------------------------------------------------------------------------- */

/* Long path normalisation, FUN_180820d00 @0x820d00.

   Three steps, then a prefix:

     1  strip trailing separators while more than one character remains
     2  rewrite every '/' as '\' and collapse runs of separators
     3  only when the result is longer than 0xf7 and does not already start with
        \\?\ : refuse if any component is "." , otherwise prefix it -- \\?\ for a
        drive path and \\?\UNC for a UNC path, dropping the leading backslash of
        the UNC form because the prefix already ends in one

   A short path is left completely alone and no allocation happens, which is why
   the ordinary case costs nothing. */
static Herror HtsNormalizeLongPath(Hproc_handle proc, int32_t type, wchar_t** io)
{
  wchar_t*       s = *io;
  wchar_t*       out = NULL;
  wchar_t const* prefix;
  size_t         prefix_len;
  size_t         n;
  size_t         i;
  int            seen_sep;
  Herror         err;

  if (s == NULL || *s == L'\0')
    return H_MSG_OK;

  n = wcslen(s);
  while (n > 1 && (s[n - 1] == L'\\' || s[n - 1] == L'/'))
    s[--n] = L'\0';

  if (*s == L'/')
    *s = L'\\';

  /* Collapse separator runs, keeping a leading pair so a UNC path survives. */
  {
    wchar_t*       w = s;
    wchar_t const* r = s;

    seen_sep = 0;
    while (*r != L'\0')
    {
      wchar_t const c = (*r == L'/') ? L'\\' : *r;

      if (c == L'\\')
      {
        if (seen_sep && w > s + 1)
        {
          r++;
          continue;
        }
        seen_sep = 1;
      }
      else
      {
        seen_sep = 0;
      }
      *w++ = c;
      r++;
    }
    *w = L'\0';
  }

  n = wcslen(s);
  if (n == 0 || n <= 0xf7 || wcsncmp(s, L"\\\\?\\", 4) == 0)
    return H_MSG_OK;

  if (s[1] == L':' && s[2] == L'\\')
  {
    prefix = L"\\\\?\\";
    prefix_len = 4;
  }
  else if (s[0] == L'\\' && s[1] == L'\\')
  {
    prefix = L"\\\\?\\UNC";
    prefix_len = 7;
  }
  else
  {
    return H_MSG_OK;
  }

  for (i = 3; i <= n; i++)
  {
    if (s[i - 1] == L'.' && (s[i] == L'\\' || s[i] == L'\0'))
      return H_MSG_OK;
  }

  if (proc == NULL)
  {
    if (type != 4)
      type = 4;
  }
  else if (type == 1)
  {
    type = 2;
  }

  err = HXAllocGeneral(proc, type, (prefix_len + n) * sizeof(wchar_t)
                                          + sizeof(wchar_t),
                       (void**)&out, NULL, 0x2d9);
  if (err != H_MSG_OK)
    return err;

  wcscpy(out, prefix);
  if (n < 2 || wcsncmp(s, L"\\\\", 2) != 0)
    wcscpy(out + prefix_len, s);
  else
    wcscpy(out + prefix_len, s + 1);

  err = HXFreeGeneral(proc, s);
  if (err != H_MSG_OK)
    return err;
  *io = out;
  return H_MSG_OK;
}

/* The measurement/allocate/fill pass shared by every converter in the family.

   The strict pass asks for MB_ERR_INVALID_CHARS, which is 8 -- the value the
   shipped body loads into its flags register. WC_ERR_INVALID_CHARS is a
   different constant (0x80) belonging to WideCharToMultiByte and is rejected
   by MultiByteToWideChar for every code page, which is how an earlier version
   of this file ended up reporting `degraded` for perfectly valid input. When
   the strict pass fails the code
   retries with flags 0, which substitutes for anything invalid instead of
   refusing it, and records through `degraded` that the lenient pass was used.
   Both passes ask for the length first with a null destination, which is why the
   buffer is always exactly the right size and the second call cannot overflow.

   A null proc forces the memory type to 4, matching what every other allocation
   wrapper in this tree does for a missing instance. */
static Herror HtsMultibyteToWide(Hproc_handle proc, int32_t type, wchar_t** out,
                                 char const* src, int32_t* degraded,
                                 bool* allocated, UINT codepage)
{
  int    n;
  UINT   flags = MB_ERR_INVALID_CHARS;
  Herror err;

  if (degraded != NULL)
    *degraded = 0;
  if (allocated != NULL)
    *allocated = false;
  if (src == NULL)
    return 5;

  n = MultiByteToWideChar(codepage, flags, src, -1, NULL, 0);
  if (n < 1)
  {
    flags = 0;
    n = MultiByteToWideChar(codepage, flags, src, -1, NULL, 0);
    if (n < 1)
      return 5;
    if (degraded != NULL)
      *degraded = 1;
  }

  if (proc == NULL && type != 4)
    type = 4;
  err = HXAllocGeneral(proc, type, (size_t)n * sizeof(wchar_t), (void**)out,
                       NULL, 0x4c4);
  if (err != H_MSG_OK)
    return err;

  if (MultiByteToWideChar(codepage, flags, src, -1, *out, n) == 0)
  {
    err = HXFreeGeneral(proc, *out);
    return (err == H_MSG_OK) ? 5 : err;
  }
  if (allocated != NULL)
    *allocated = true;
  return H_MSG_OK;
}

/* HTranscodeUtf8ToSystem @0x821500, also exported as HTranscodeUtf8ToWstr. */
HLibExport Herror HTranscodeUtf8ToSystem(Hproc_handle proc, int32_t type,
                                         wchar_t** out, char const* src,
                                         int32_t* degraded, bool* allocated)
{
  return HtsMultibyteToWide(proc, type, out, src, degraded, allocated, CP_UTF8);
}

/* HTranscodeUtf8ToWstr shares its body with HTranscodeUtf8ToSystem: the export
   table gives both names RVA 0x821500, so this is an alias rather than a second
   implementation. halconcpp.dll imports the Wstr spelling, which is why the
   alias is needed even though the work is identical. */
HLibExport Herror HTranscodeUtf8ToWstr(Hproc_handle proc, int32_t type,
                                       wchar_t** out, char const* src,
                                       int32_t* degraded, bool* allocated)
{
  return HTranscodeUtf8ToSystem(proc, type, out, src, degraded, allocated);
}

/* HTranscodeLocal8bitToWstr @0x821b80. Same measure/allocate/fill pass as
   HTranscodeUtf8ToSystem, but the first MultiByteToWideChar argument is 0 (the
   ANSI code page) instead of 0xfde9 (65001). */
HLibExport Herror HTranscodeLocal8bitToWstr(Hproc_handle proc, int32_t type,
                                            wchar_t** out, char const* src,
                                            int32_t* degraded, bool* allocated)
{
  return HtsMultibyteToWide(proc, type, out, src, degraded, allocated, CP_ACP);
}

/* HTranscodeUtf8ToSystemLongPath @0x8211c0 -- the same conversion, then the
   normaliser above. Note the normaliser only rewrites when the result is long
   enough to need the \\?\ prefix, so a short path comes back untouched. */
HLibExport Herror HTranscodeUtf8ToSystemLongPath(Hproc_handle proc, int32_t type,
                                                 wchar_t** out, char const* src,
                                                 int32_t* degraded,
                                                 bool* allocated)
{
  Herror err = HtsMultibyteToWide(proc, type, out, src, degraded, allocated,
                                  CP_UTF8);

  if (err != H_MSG_OK)
    return err;
  return HtsNormalizeLongPath(proc, type, out);
}

/* HTranscodeHlibToSystem @0x820580.

   Picks the code page from the hlib encoding setting, which is the same word
   HGetHlibEncoding and HSetHlibEncoding share:

       HALCON_ENCODING == "LOCALE"  -> 1, convert with CP_ACP
       anything else                -> 2, convert with CP_UTF8

   Everything after that choice is the shared pass. */
HLibExport Herror HTranscodeHlibToSystem(Hproc_handle proc, int32_t type,
                                         wchar_t** out, char const* src,
                                         int32_t* degraded, bool* allocated)
{
  UINT codepage = (HGetHlibEncoding() == 1) ? CP_ACP : CP_UTF8;

  return HtsMultibyteToWide(proc, type, out, src, degraded, allocated, codepage);
}

/* HTranscodeHlibToSystemLongPath @0x820940 -- the locale-aware choice plus the
   long path normaliser. */
HLibExport Herror HTranscodeHlibToSystemLongPath(Hproc_handle proc, int32_t type,
                                                 wchar_t** out, char const* src,
                                                 int32_t* degraded,
                                                 bool* allocated)
{
  UINT   codepage = (HGetHlibEncoding() == 1) ? CP_ACP : CP_UTF8;
  Herror err = HtsMultibyteToWide(proc, type, out, src, degraded, allocated,
                                  codepage);

  if (err != H_MSG_OK)
    return err;
  return HtsNormalizeLongPath(proc, type, out);
}

/* ------------------------------------------------------------------------- */
/* file helpers                                                              */
/* ------------------------------------------------------------------------- */

/* HSetCurDir @0x845900 (52 instructions).

       wide = NULL; allocated = false;
       err = (mode == 3) ? HTranscodeHlibToSystemLongPath(...)
                         : HTranscodeUtf8ToSystemLongPath(...);
       ret = -1;
       if (err == 2 && wide != NULL)
           ret = SetCurrentDirectoryW(wide);
       if (allocated) HXFreeGeneral(proc, wide);
       return ret;

   The fifth argument to the converter is a null pointer and the sixth is
   &allocated, which the two `mov [r10+0x20], 0` / `mov [r10+0x28], rax` stores
   before the call confirm. -1 is what a caller sees when the path could not be
   converted, which is why it is the initial value rather than the SetCurrent-
   DirectoryW result. */
HLibExport int HSetCurDir(Hproc_handle proc, char const* path, int mode)
{
  wchar_t* wide = NULL;
  bool     allocated = false;
  Herror   err;
  int      ret = -1;

  if (mode == 3)
    err = HTranscodeHlibToSystemLongPath(proc, 1, &wide, path, NULL, &allocated);
  else
    err = HTranscodeUtf8ToSystemLongPath(proc, 1, &wide, path, NULL,
                                         &allocated);

  if (err == H_MSG_OK && wide != NULL)
    ret = SetCurrentDirectoryW(wide) ? 0 : -1;

  if (allocated)
    HXFreeGeneral(proc, wide);
  return ret;
}

/* HAccess @0x845400 (66 instructions).

   Converts with the long path variant, then:

       if (wide != NULL) {
           ret = -1;
           if (err == 2) { ret = _waccess(wide, mode); if (!allocated) return ret; }
           else if (!allocated) goto narrow;
           if (allocated) HXFreeGeneral(proc, wide);
           if (err == 2) return ret;
       }
     narrow:
       return _access(path, mode);

   The narrow call is only reached when the conversion produced nothing usable,
   which keeps a path that converted correctly from being silently retried in
   the ANSI code page. */
HLibExport int HAccess(Hproc_handle proc, char const* path, int mode)
{
  wchar_t* wide = NULL;
  bool     allocated = false;
  Herror   err;
  int      ret;

  err = HTranscodeHlibToSystemLongPath(proc, 1, &wide, path, NULL, &allocated);
  if (wide != NULL)
  {
    ret = -1;
    if (err == H_MSG_OK)
      ret = _waccess(wide, mode);

    if (allocated)
      HXFreeGeneral(proc, wide);
    if (err == H_MSG_OK)
      return ret;
  }
  return _access(path, mode);
}

/* HStat @0x845a00 (69 instructions).

   Only modes 2 and 3 take the wide route -- `and eax, 0xfffffffe / cmp eax, 2`
   accepts exactly those two -- with mode 3 asking the locale-aware converter and
   mode 2 the UTF-8 one. Everything else, and any conversion that fails, falls
   through to the narrow _stat64.

   The wide callee is 0x183ec6004, which the call instruction names; Ghidra's
   pseudocode for this function shows a different address there, so the assembly
   is what this follows. */
HLibExport int HStat(Hproc_handle proc, char const* path, void* buf, int mode)
{
  wchar_t* wide = NULL;
  bool     allocated = false;
  Herror   err;
  int      ret;

  if ((mode & ~1) == 2)
  {
    if (mode == 3)
      err = HTranscodeHlibToSystem(proc, 1, &wide, path, NULL, &allocated);
    else
      err = HTranscodeUtf8ToSystem(proc, 1, &wide, path, NULL, &allocated);

    if (err == H_MSG_OK && wide != NULL)
    {
      ret = _wstat64(wide, (struct _stat64*)buf);
      if (allocated)
        HXFreeGeneral(proc, wide);
      return ret;
    }
  }
  return _stat64(path, (struct _stat64*)buf);
}

/* ------------------------------------------------------------------------- */
/* clocks                                                                    */
/* ------------------------------------------------------------------------- */

/* HElapsedSeconds: the export at 0x7f1d80 is a six instruction spy prelude that
   forwards to 0x7f1dc0, so the body below is that target.

       if (!inited) {
           ok    = QueryPerformanceFrequency(&freq);
           scale = 1.0 / freq;            // high * 2^32 + low
           inited = 1;
       }
       if (!ok) return GetTickCount() * 0.001;
       QueryPerformanceCounter(&now);
       return now * scale;

   Note this is the *unconditional* query-performance variant, quite different
   from HCountSeconds at 0x7f2000, which branches on a selectable clock source
   and has cases for process times and GetTickCount. Only this one is a plain
   high resolution timer.

   The shipped body computes `scale` even when the frequency query failed, which
   divides by an uninitialised value; the result is never read on that path, so
   this version leaves scale at zero instead. */
HLibExport double HElapsedSeconds(void)
{
  static int    inited = 0;
  static int    usable = 0;
  static double scale = 0.0;

  if (!inited)
  {
    LARGE_INTEGER freq;

    freq.QuadPart = 0;
    usable = (QueryPerformanceFrequency(&freq) != 0) ? 1 : 0;
    if (usable && freq.QuadPart != 0)
      scale = 1.0 / (double)freq.QuadPart;
    else
      usable = 0;
    inited = 1;
  }

  if (!usable)
    return (double)GetTickCount() * 0.001;

  {
    LARGE_INTEGER now;

    QueryPerformanceCounter(&now);
    return (double)now.QuadPart * scale;
  }
}

/* ------------------------------------------------------------------------- */
/* extended error record                                                     */
/* ------------------------------------------------------------------------- */

/* Offsets inside the instance private block (HProcInstance::p28). See the
   declaration in HInstance.h for how the four shipped bodies pin these down. */
#define HTS_P28_EXT_FLAGS    0xB0
#define HTS_P28_EXT_CREATOR  0xB8
#define HTS_P28_EXT_CODE     0xC0
#define HTS_P28_EXT_MSG      0xC8
#define HTS_P28_EXT_LOCK     0xD0

#define HTS_EXT_HAS_MSG      0x2u /* the message slot owns an allocation */
#define HTS_EXT_ALL          0x7u /* what a fully populated record carries */

static unsigned char* HtsExtBlock(Hproc_handle proc)
{
  HProcInstance* inst = (HProcInstance*)proc;

  if (inst == NULL || inst->p28 == NULL)
    return NULL;
  return (unsigned char*)inst->p28;
}

/* HSetExtendedErrorInfo @0x88adc0 (139 instructions).

   Under the p28+0xd0 mutex:

       if (flags != 0) {
           if (flags & 2) free(message);      // only when we own it
           message = NULL; flags = 0;
       }
       creator = (INT4_8)instance->creator;   // sign extended from +0x18
       code    = err;
       message = malloc(strlen(text) + 1); strcpy(message, text);
       flags   = 7;

   The text is the caller's string or the literal "<NULL>" when a null pointer
   arrives, so the record never holds a null message. Ghidra renders the length
   computation as a page of vector code because strlen was inlined; the effect is
   an ordinary strlen followed by a byte copy.

   A failure from the free or the allocation unlocks and returns that code, and
   the record is left with no message -- the shipped body clears the flags before
   it allocates, so a failed set leaves it empty rather than half updated. */
HLibExport Herror HSetExtendedErrorInfo(Hproc_handle proc, INT4_8 err,
                                        char const* msg)
{
  unsigned char* p;
  H_pthread_mutex_t* lock;
  Herror         rc;
  uint32_t       flags;
  size_t         len;
  char*          copy = NULL;

  if (msg == NULL)
    msg = "<NULL>";
  p = HtsExtBlock(proc);
  if (p == NULL)
    return H_MSG_OK;
  lock = (H_pthread_mutex_t*)(p + HTS_P28_EXT_LOCK);

  rc = HpThreadMutexLock(lock);
  if (rc != H_MSG_OK)
    return rc;

  flags = *(uint32_t*)(p + HTS_P28_EXT_FLAGS);
  if (flags != 0)
  {
    if ((flags & HTS_EXT_HAS_MSG) != 0)
    {
      rc = HXFree(proc, *(void**)(p + HTS_P28_EXT_MSG));
      if (rc != H_MSG_OK)
      {
        (void)HpThreadMutexUnlock(lock);
        return rc;
      }
    }
    *(void**)(p + HTS_P28_EXT_MSG) = NULL;
    *(uint32_t*)(p + HTS_P28_EXT_FLAGS) = 0;
  }

  *(INT4_8*)(p + HTS_P28_EXT_CREATOR) =
      (INT4_8)(int32_t)((HProcInstance*)proc)->creator;
  *(INT4_8*)(p + HTS_P28_EXT_CODE) = err;

  len = strlen(msg);
  rc = HXAlloc(proc, len + 1, (void**)&copy);
  if (rc != H_MSG_OK)
  {
    (void)HpThreadMutexUnlock(lock);
    return rc;
  }
  memcpy(copy, msg, len + 1);
  *(char**)(p + HTS_P28_EXT_MSG) = copy;
  *(uint32_t*)(p + HTS_P28_EXT_FLAGS) = HTS_EXT_ALL;
  {
    extern void HtsPkgDiag(char const* fmt, ...);

    HtsPkgDiag("HSetExtendedErrorInfo: code=%lld text=%s", (long long)err, msg);
  }

  return HpThreadMutexUnlock(lock);
}

/* HClearExtendedErrorInfo @0x88a4c0 (364 instructions in the archive, though
   the body is short: the count includes the inlined free path).

       if (flags & 2) { rc = free(message); if (rc != 2) return rc; }
       flags = 0;
       return 2;

   Note there is no lock here, unlike the setter. That is what the shipped body
   does, and the clear is only ever reached from the owning thread while the
   record is being dropped. */
HLibExport Herror HClearExtendedErrorInfo(Hproc_handle proc)
{
  unsigned char* p = HtsExtBlock(proc);
  Herror         rc;

  if (p == NULL)
    return H_MSG_OK;

  if ((*(uint8_t*)(p + HTS_P28_EXT_FLAGS) & HTS_EXT_HAS_MSG) != 0)
  {
    rc = HXFree(proc, *(void**)(p + HTS_P28_EXT_MSG));
    if (rc != H_MSG_OK)
      return rc;
  }
  *(uint32_t*)(p + HTS_P28_EXT_FLAGS) = 0;
  return H_MSG_OK;
}

/* Read the extended record without consuming it.
 *
 * An extension package reports the reason for a failure through
 * HSetExtendedErrorInfo, and a host shows that text next to the code (HDevelop
 * prints it under the operator's own error). HErrText answers the *plain* text
 * record instead, which only HSetErrText fills, so a host that asks nothing else
 * shows an empty reason for every package error. gcc's HtsExtLastErrText covers
 * the older shape; this is the extended one. Returns the stored code, or 0 when
 * no record is pending. */
HLibExport INT4_8 HtsGetExtendedErrorInfo(Hproc_handle proc, char* text,
                                          size_t cap)
{
  unsigned char* p;
  INT4_8         code;

  if (text != NULL && cap > 0)
    text[0] = '\0';
  p = HtsExtBlock(proc);
  if (p == NULL)
    return 0;
  if (*(uint32_t*)(p + HTS_P28_EXT_FLAGS) == 0)
    return 0;
  code = *(INT4_8*)(p + HTS_P28_EXT_CODE);
  if (text != NULL && cap > 0)
  {
    char const* msg = *(char const**)(p + HTS_P28_EXT_MSG);

    if (msg != NULL)
    {
      strncpy(text, msg, cap - 1);
      text[cap - 1] = '\0';
    }
  }
  return code;
}

/* HTranscodeCodesetToUtf8 @0x81ef80 (345 instructions).

   Seven arguments: proc, memory type, code page, &out, source, &degraded and
   &allocated. The conversion itself is two steps -- code page to UTF-16 with
   MultiByteToWideChar, then UTF-16 to UTF-8 with WideCharToMultiByte -- and the
   intermediate is freed on every exit path.

   The fast path at the front is the part to be careful with. It runs only when
   the caller passed an `allocated` pointer, and when every source byte is ASCII
   it stores the *caller's own pointer* in *out and answers success without
   allocating anything. So a caller that frees *out unconditionally would free a
   string it does not own; the flag is what says otherwise.

   The intermediate allocation uses `(type == 1) + 1`, so a temporary request
   becomes local and anything else becomes temporary, and a null proc forces 4.
   The output allocation uses the caller's own type. */
HLibExport Herror HTranscodeCodesetToUtf8(Hproc_handle proc, int32_t type,
                                          uint32_t codepage, char** out,
                                          char const* src, int32_t* degraded,
                                          bool* allocated)
{
  wchar_t const* p;
  wchar_t*       wide = NULL;
  uint32_t       flags = MB_ERR_INVALID_CHARS;
  int            n;
  int            m;
  int            memtype;
  Herror         rc;
  Herror         frc;
  Herror         result;
  bool           have_wide = false;

  if (allocated != NULL)
  {
    *allocated = false;
    if (src == NULL)
    {
      *out = NULL;
      if (degraded != NULL)
        *degraded = 0;
      return 5;
    }
    for (p = (wchar_t const*)src; *(char const*)p != '\0'
                                  && ((unsigned char)*(char const*)p & 0x80) == 0;
         p = (wchar_t const*)((char const*)p + 1))
    {
    }
    if (*(char const*)p == '\0')
    {
      *out = (char*)src;
      if (degraded != NULL)
        *degraded = 0;
      return H_MSG_OK;
    }
  }

  if (degraded != NULL)
    *degraded = 0;
  if (src == NULL)
    return 5;

  n = MultiByteToWideChar(codepage, flags, src, -1, NULL, 0);
  if (n < 1)
  {
    flags = 0;
    n = MultiByteToWideChar(codepage, flags, src, -1, NULL, 0);
    if (n < 1)
      return 5;
    if (degraded != NULL)
      *degraded = 1;
  }

  memtype = (type == 1) ? 2 : 1;
  if (proc == NULL)
    memtype = 4;
  rc = HXAllocGeneral(proc, memtype, (size_t)n * sizeof(wchar_t), (void**)&wide,
                      NULL, 0x4c4);
  if (rc != H_MSG_OK)
    return rc;
  if (MultiByteToWideChar(codepage, flags, src, -1, wide, n) == 0)
  {
    (void)HXFreeGeneral(proc, wide);
    return 5;
  }
  have_wide = true;

  if (allocated != NULL)
    *allocated = false;
  m = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
  if (m < 1)
  {
    result = 5;
  }
  else
  {
    if (proc == NULL && type != 4)
      type = 4;
    rc = HXAllocGeneral(proc, type, (size_t)m, (void**)out, NULL, 0x45c);
    if (rc != H_MSG_OK)
    {
      result = rc;
    }
    else if (WideCharToMultiByte(CP_UTF8, 0, wide, -1, *out, m, NULL, NULL) == 0)
    {
      (void)HXFreeGeneral(proc, *out);
      result = 5;
    }
    else
    {
      if (allocated != NULL)
        *allocated = true;
      result = H_MSG_OK;
    }
  }

  frc = have_wide ? HXFreeGeneral(proc, wide) : H_MSG_OK;
  return (result == H_MSG_OK) ? frc : result;
}

/* HTranscodeUtf8ToCodeset @0x81e9c0 (357 instructions).

   The mirror of HTranscodeCodesetToUtf8 and, like it, seven arguments with the
   same ASCII fast path: with an `allocated` pointer supplied and an all-ASCII
   source, *out is the caller's own pointer and nothing is owned.

   Everything past that is three WideCharToMultiByte passes, and the assembly
   pins each one:

     0x81EC2F  mov r14d, 0x200      WC_NO_BEST_FIT_CHARS, only when
                                    codepage < 50000 and codepage != 0x2a
     0x81EC1F  lpDefaultChar        &DAT_183fbdcc8, read as "?" (3F 00 ...)
     0x81EC35  lpUsedDefaultChar    a BOOL the passes write
     0x81EC94  call                 pass 1: measure, null destination
     0x81ECFB  lea edi, [r14+0x400] pass 2 flags add WC_COMPOSITECHECK
     0x81ED3B  call                 pass 2: real conversion
     0x81EDF4  cmp [rsp+0x70], 0    did anything fall back to the default char?
     0x81EE24  xor edx, edx         pass 3: flags 0, lpUsedDefaultChar null
     0x81EDE2  mov edx,[rsp+0x48] / or [r13], edx   *degraded |= marker

   So a substitution is retried once without the composition check and without
   the used-default report, and the caller learns about it through `degraded`
   gaining bit 1 (the marker is 2). The marker is set whenever the boolean came
   back non-zero, even for a code page that skips the retry.

   One step before all that: when the caller's `degraded` already says the UTF-8
   decode was lenient, every U+FFFD in the intermediate is rewritten to '?'
   (0x81EEE0-EFF5, `cmp r10d,0xfffd` / `mov r8d,0x3f`), so the replacement
   character does not reach the target code page as a question mark's worth of
   mojibake but as a deliberate one. */
HLibExport Herror HTranscodeUtf8ToCodeset(Hproc_handle proc, int32_t type,
                                          uint32_t codepage, char** out,
                                          char const* src, int32_t* degraded,
                                          bool* allocated)
{
  wchar_t const* p;
  wchar_t*       wide = NULL;
  wchar_t*       w;
  char const*    fallback = "?";
  uint32_t       mbflags = MB_ERR_INVALID_CHARS;
  uint32_t       wcflags = 0;
  uint32_t       wcflags2;
  int            n;
  int            m;
  int            memtype;
  int            marker = 0;
  BOOL           used_default = 0;
  Herror         rc;
  Herror         frc;
  bool           have_wide = false;

  if (allocated == NULL)
  {
    memtype = (type == 1) ? 2 : 1;
    if (degraded != NULL)
      *degraded = 0;
    if (src == NULL)
      return 5;
  }
  else
  {
    *allocated = false;
    if (src == NULL)
    {
      *out = NULL;
      if (degraded != NULL)
        *degraded = 0;
      return 5;
    }
    for (p = (wchar_t const*)src; *(char const*)p != '\0'
                                  && ((unsigned char)*(char const*)p & 0x80) == 0;
         p = (wchar_t const*)((char const*)p + 1))
    {
    }
    if (*(char const*)p == '\0')
    {
      *out = (char*)src;
      if (degraded != NULL)
        *degraded = 0;
      return H_MSG_OK;
    }
    memtype = (type == 1) ? 2 : 1;
    if (degraded != NULL)
      *degraded = 0;
  }

  n = MultiByteToWideChar(CP_UTF8, mbflags, src, -1, NULL, 0);
  if (n < 1)
  {
    mbflags = 0;
    n = MultiByteToWideChar(CP_UTF8, mbflags, src, -1, NULL, 0);
    if (n < 1)
      return 5;
    if (degraded != NULL)
      *degraded = 1;
  }

  if (proc == NULL)
    memtype = 4;
  rc = HXAllocGeneral(proc, memtype, (size_t)n * sizeof(wchar_t), (void**)&wide,
                      NULL, 0x4c4);
  if (rc != H_MSG_OK)
    return rc;
  if (MultiByteToWideChar(CP_UTF8, mbflags, src, -1, wide, n) == 0)
  {
    (void)HXFreeGeneral(proc, wide);
    return 5;
  }
  have_wide = true;

  if (degraded != NULL && *degraded == 1)
  {
    for (w = wide; *w != L'\0'; w++)
    {
      if (*w == (wchar_t)0xFFFD)
        *w = L'?';
    }
  }

  if (codepage < 50000u && codepage != 0x2Au)
    wcflags = 0x200u; /* WC_NO_BEST_FIT_CHARS */

  if (allocated != NULL)
    *allocated = false;

  m = WideCharToMultiByte(codepage, wcflags, wide, -1, NULL, 0, fallback,
                          &used_default);
  if (m < 1)
  {
    rc = 5;
  }
  else
  {
    if (proc == NULL && type != 4)
      type = 4;
    rc = HXAllocGeneral(proc, type, (size_t)m, (void**)out, NULL, 0x45c);
    if (rc == H_MSG_OK)
    {
      wcflags2 = (codepage < 50000u && codepage != 0x2Au)
                     ? (wcflags + 0x400u) /* WC_COMPOSITECHECK */
                     : wcflags;
      if (WideCharToMultiByte(codepage, wcflags2, wide, -1, *out, m, fallback,
                              &used_default) == 0)
      {
        (void)HXFreeGeneral(proc, *out);
        rc = 5;
      }
      else
      {
        if (used_default != 0)
        {
          marker = 2;
          if (codepage < 50000u && codepage != 0x2Au)
          {
            if (WideCharToMultiByte(codepage, 0, wide, -1, *out, m, fallback,
                                    NULL) == 0)
            {
              (void)HXFreeGeneral(proc, *out);
              rc = 5;
            }
          }
        }
        if (rc == H_MSG_OK && allocated != NULL)
          *allocated = true;
      }
    }
  }

  if (degraded != NULL)
    *degraded |= marker;
  frc = have_wide ? HXFreeGeneral(proc, wide) : H_MSG_OK;
  return (rc == H_MSG_OK) ? frc : rc;
}

/* ------------------------------------------------------------------------- */
/* error text                                                                */
/* ------------------------------------------------------------------------- */

/* p28 offsets for the extension-error message. HErrText and HErrorMessage both
   take the message out of here, under the mutex at +0xa8, and clear the flag so
   a second call cannot report the same text twice. */
#define HTS_P28_TEXT_FLAG 0x98
#define HTS_P28_TEXT_MSG  0xA0
#define HTS_P28_TEXT_LOCK 0xA8

/* Cached answer to "is the local code page already UTF-8": 0 unknown, 1 yes,
   -1 no. The shipped body keeps this in a global for the same reason -- so the
   code page query happens once rather than on every message. */
static int32_t HtsLocalIsUtf8 = 0;

static int HtsErrorLanguage(void)
{
  char const* tag = HGVGet_Language();

  if (tag == NULL)
    return 0;
  if (strcmp(tag, "en_US") == 0)
    return 0;
  if (strcmp(tag, "de_DE") == 0)
    return 1;
  return 0;
}

/* Look up `code` in the shipped two-language table. The rows come in pairs, so
   the shipped body linear-searches for the code and then walks forward over the
   rows sharing it until the language matches, falling back to the first row of
   the group when no row carries that language. */
static char const* HtsErrTextLookup(uint32_t code, int lang)
{
  size_t      n = HtsErrTextCount();
  size_t      i;
  size_t      first;
  size_t      end;

  for (i = 0; i < n; i++)
  {
    HtsErrTextEntry const* row = HtsErrTextAt(i);

    if (row->code != (int)code)
      continue;
    first = i;
    end = i;
    while (end + 1 < n && HtsErrTextAt(end + 1)->code == (int)code)
      end++;
    for (i = first; i <= end; i++)
    {
      if (HtsErrTextAt(i)->lang == lang)
        return HtsErrTextAt(i)->text;
    }
    return HtsErrTextAt(first)->text;
  }
  return NULL;
}

/* Shared body. `wrap` selects the output shape: HErrorMessage prefixes the code,
   HErrText does not. Returns the shipped return code, and writes a complete
   string into `text` unless it returns early with a failure. */
static Herror HtsErrTextResolve(Hproc_handle proc, uint32_t err, char* text,
                                bool wrap)
{
  char const* src = NULL;
  char*       converted = NULL;
  bool        freed = false;
  Herror      rc;
  int         lang;
  size_t      cap = H_ERRTEXT_BUFFER;

  if (err > 9999u)
  {
    unsigned char* p = HtsExtBlock(proc);

    if (p == NULL)
      return 7007; /* H_ERR_PROC_NULL */

    rc = HpThreadMutexLock((H_pthread_mutex_t*)(p + HTS_P28_TEXT_LOCK));
    if (rc != H_MSG_OK)
      return rc;

    if (*(uint8_t*)(p + HTS_P28_TEXT_FLAG) == 0)
    {
      strncpy(text, "unknown extension error", 24);
    }
    else
    {
      strncpy(text, *(char const**)(p + HTS_P28_TEXT_MSG), 1024);
      rc = HXFree(proc, *(void**)(p + HTS_P28_TEXT_MSG));
      *(uint8_t*)(p + HTS_P28_TEXT_FLAG) = 0;
      if (rc != H_MSG_OK)
      {
        (void)HpThreadMutexUnlock((H_pthread_mutex_t*)(p + HTS_P28_TEXT_LOCK));
        return rc;
      }
    }
    (void)HpThreadMutexUnlock((H_pthread_mutex_t*)(p + HTS_P28_TEXT_LOCK));
    /* Fall through to the shared tail so both shapes prefix through the separate
       buffer; doing it here as well would either double the prefix or, with the
       same array as source and destination, corrupt the text. */
    goto done;
  }

  lang = HtsErrorLanguage();
  src = HtsErrTextLookup(err, lang);

  if (src != NULL)
  {
    bool direct = false;

    if (HtsLocalIsUtf8 == 0)
    {
      if (HGetLocal8bitCodesetRaw() == 0xFDE9)
      {
        HtsLocalIsUtf8 = 1;
        direct = true;
      }
      else
      {
        HtsLocalIsUtf8 = -1;
      }
    }
    else if (HtsLocalIsUtf8 > 0)
    {
      direct = true;
    }

    if (!direct && HGetHlibEncoding() != 2)
    {
      bool allocated = false;

      rc = HTranscodeUtf8ToCodeset(proc, 1,
                                   (uint32_t)HGetLocal8bitCodesetRaw(),
                                   &converted, src, NULL, &allocated);
      if (rc == H_MSG_OK)
      {
        strncpy(text, converted, cap - 1);
        text[cap - 1] = '\0';
        freed = allocated;
        if (!allocated)
          goto done;
      }
      else
      {
        snprintf(text, cap,
                 lang == 1
                     ? "Konnte Fehlertext nicht zu %s locale konvertieren"
                     : "Failed to convert error message to %s locale",
                 HGVGet_Language());
      }
      if (converted != NULL && freed)
        (void)HXFreeGeneral(proc, converted);
      if (rc == H_MSG_OK)
        goto done;
      return rc;
    }

    strncpy(text, src, cap - 1);
    text[cap - 1] = '\0';
  }
  else
  {
    snprintf(text, cap,
             lang == 1
                 ? "Fehlertext unbekannt (%u)"
                 : "No error message available for this error code (%u)",
             err);
  }

done:
  if (wrap)
  {
    /* The prefix has to go through a separate buffer: snprintf with the same
       array as both destination and source overwrites what it has not read yet,
       which is what produced "LITE error #2: LITE error #2: ul (H_MSG_OK)". */
    char composed[H_ERRTEXT_BUFFER];

    snprintf(composed, sizeof composed, "LITE error #%u: %.900s", err, text);
    memcpy(text, composed, sizeof composed);
  }
  return H_MSG_OK;
}

/* HErrText @0x88b500 -- the bare message. */
HLibExport Herror HErrText(Herror err, char* text)
{
  if (text == NULL)
    return H_MSG_FAIL;
  return HtsErrTextResolve(HTSProcHandle(), (uint32_t)err, text, false);
}

/* HErrorMessage @0x88b000 -- the message behind the "LITE error #n: " prefix. */
HLibExport Herror HErrorMessage(Herror err, char* text)
{
  if (text == NULL)
    return H_MSG_FAIL;
  return HtsErrTextResolve(HTSProcHandle(), (uint32_t)err, text, true);
}

/* HTranscodeSystemToHlib @0x820180 (284 instructions).

   The mirror of HTranscodeHlibToSystem: UTF-16 out to the hlib encoding, with the
   code page chosen from the same HALCON_ENCODING word. Two branches:

     UTF-8   (encoding != 1)  WideCharToMultiByte(CP_UTF8, 0, ...) twice, the
                              first pass measuring with a null destination
     LOCALE  (encoding == 1)  WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS,
                              ...) to measure, then the same call with
                              WC_NO_BEST_FIT_CHARS|WC_COMPOSITECHECK to convert,
                              both with the "?" default character and a used-default
                              report; when that report comes back non-zero the text
                              is converted once more with no flags, no composition
                              check and no default character, and `degraded` gains
                              the value 2.

   The "?" is the same byte the shipped body points lpDefaultChar at (0x183fbdcc8,
   read as 3f 00), which HTranscodeUtf8ToCodeset already uses. */
HLibExport Herror HTranscodeSystemToHlib(Hproc_handle proc, int32_t type,
                                         char** out, wchar_t const* src,
                                         int32_t* degraded, bool* allocated)
{
  int    n;
  Herror rc;
  Herror frc;
  Herror result;

  if (degraded != NULL)
    *degraded = 0;
  if (allocated != NULL)
    *allocated = false;
  if (src == NULL)
    return 5;

  if (HGetHlibEncoding() != 1)
  {
    n = WideCharToMultiByte(CP_UTF8, 0, src, -1, NULL, 0, NULL, NULL);
    if (n <= 0)
      return 5;
    if (proc == NULL && type != 4)
      type = 4;
    rc = HXAllocGeneral(proc, type, (size_t)n, (void**)out, NULL, 0x45c);
    if (rc != H_MSG_OK)
      return rc;
    if (WideCharToMultiByte(CP_UTF8, 0, src, -1, *out, n, NULL, NULL) == 0)
    {
      frc = HXFreeGeneral(proc, *out);
      return (frc == H_MSG_OK) ? 5 : frc;
    }
    if (allocated != NULL)
      *allocated = true;
    return H_MSG_OK;
  }

  {
    char const* fallback = "?";
    BOOL        used = 0;

    n = WideCharToMultiByte(CP_ACP, 0x200 /* WC_NO_BEST_FIT_CHARS */, src, -1,
                            NULL, 0, fallback, &used);
    if (n <= 0)
      return 5;
    if (proc == NULL && type != 4)
      type = 4;
    rc = HXAllocGeneral(proc, type, (size_t)n, (void**)out, NULL, 0x45c);
    if (rc != H_MSG_OK)
      return rc;
    if (WideCharToMultiByte(CP_ACP,
                            0x200 | 0x400 /* WC_NO_BEST_FIT_CHARS|WC_COMPOSITECHECK */,
                            src, -1, *out, n, fallback, &used) == 0)
    {
      frc = HXFreeGeneral(proc, *out);
      return (frc == H_MSG_OK) ? 5 : frc;
    }
    if (used != 0)
    {
      if (WideCharToMultiByte(CP_ACP, 0, src, -1, *out, n, fallback, NULL) == 0)
      {
        frc = HXFreeGeneral(proc, *out);
        return (frc == H_MSG_OK) ? 5 : frc;
      }
      if (degraded != NULL)
        *degraded |= 2;
    }
  }
  if (allocated != NULL)
    *allocated = true;
  return H_MSG_OK;
}

/* ------------------------------------------------------------------------- */
/* HALCONROOT resolution                                                     */
/* ------------------------------------------------------------------------- */

/* Set once the fallback path has been tried, so the expensive probe runs at most
   once per process. The shipped body keeps this in DAT_184aa4458 and, because
   both exports share it, whichever of HGetHalconRoot and HGetHalconRootPh runs
   second gets NULL when the first one failed. */
static int HtsRootFallbackDone = 0;

/* HtsEnvHalconRoot -- FUN_1807e08c0.

   Reads the HALCONROOT environment variable and returns it in hlib encoding, or
   NULL when it is unset or empty. A value wrapped in a matching pair of double
   quotes is stripped and the clean text is written back with
   SetEnvironmentVariableW, which only succeeds when the variable can be updated;
   a failure there frees the text and answers NULL. */
static char* HtsEnvHalconRoot(Hproc_handle proc)
{
  wchar_t* name = NULL;
  wchar_t* buf = NULL;
  char*    out = NULL;
  bool     nameAlloc = false;
  wchar_t* w1 = NULL;
  wchar_t* w2 = NULL;
  bool     w1Alloc = false;
  bool     w2Alloc = false;
  int32_t  memtype = (proc == NULL) ? 4 : 1;
  size_t   len;
  DWORD    n;
  Herror   rc;

  if (HTranscodeHlibToSystem(proc, 1, &name, "HALCONROOT", NULL, &nameAlloc)
      != H_MSG_OK)
    return NULL;

  rc = HXAllocGeneral(proc, memtype, 0x202, (void**)&buf, NULL, 0x485);
  if (rc == H_MSG_OK && buf != NULL)
  {
    n = GetEnvironmentVariableW(name, buf, 0x101);
    if (n > 0x101)
    {
      (void)HXFreeGeneral(proc, buf);
      buf = NULL;
      rc = HXAllocGeneral(proc, memtype, ((size_t)n + 1) * sizeof(wchar_t),
                          (void**)&buf, NULL, 0x491);
      if (rc == H_MSG_OK && buf != NULL)
        n = GetEnvironmentVariableW(name, buf, n + 1);
    }
    if (n == 0 && buf != NULL)
      *buf = L'\0';
  }

  if (buf != NULL && *buf != L'\0')
    (void)HTranscodeSystemToHlib(proc, 4, &out, buf, NULL, NULL);
  if (buf != NULL)
    (void)HXFreeGeneral(proc, buf);
  if (nameAlloc)
    (void)HXFreeGeneral(proc, name);

  if (out == NULL)
    return NULL;
  if (*out == '\0')
  {
    (void)HXFreeGeneral(proc, out);
    return NULL;
  }

  len = strlen(out);
  if (out[0] != '"' || len < 2 || out[len - 1] != '"')
    return out;

  memmove(out, out + 1, len - 2);
  out[len - 2] = '\0';

  if (HTranscodeHlibToSystem(proc, 1, &w1, "HALCONROOT", NULL, &w1Alloc)
      == H_MSG_OK)
  {
    if (HTranscodeHlibToSystem(proc, 1, &w2, out, NULL, &w2Alloc) == H_MSG_OK)
    {
      BOOL ok = SetEnvironmentVariableW(w1, w2);

      if (w2Alloc)
        (void)HXFreeGeneral(proc, w2);
      if (w1Alloc)
        (void)HXFreeGeneral(proc, w1);
      if (ok != 0)
        return out;
    }
    else if (w1Alloc)
    {
      (void)HXFreeGeneral(proc, w1);
    }
  }

  (void)HXFreeGeneral(proc, out);
  return NULL;
}

/* HtsModulePath -- the body inlined into both root getters.

   GetModuleHandleExW with flags 6 (FROM_ADDRESS|UNCHANGED_REFCOUNT) resolves the
   module that contains this very function, which avoids depending on the file
   name; when that fails the file name is tried instead. The path is then read with
   GetModuleFileNameW into a buffer that doubles up to eight times. */
static char* HtsModulePath(Hproc_handle proc)
{
  HMODULE hMod = NULL;
  size_t  size = 0x105;
  int     attempt;
  char*   out = NULL;

  if (GetModuleHandleExW(6, (LPCWSTR)(void const*)&HtsModulePath, &hMod) == 0)
  {
    hMod = GetModuleHandleW(L"halcon.dll");
    if (hMod == NULL)
      return NULL;
  }

  for (attempt = 0; attempt < 8; attempt++)
  {
    wchar_t* buf = (wchar_t*)malloc(size * sizeof(wchar_t));
    DWORD    n;

    if (buf == NULL)
      return NULL;
    n = GetModuleFileNameW(hMod, buf, (DWORD)size);
    if (n == 0)
    {
      free(buf);
      return NULL;
    }
    if (n < size)
    {
      (void)HTranscodeSystemToHlib(proc, 4, &out, buf, NULL, NULL);
      free(buf);
      return out;
    }
    free(buf);
    size *= 2;
  }
  return NULL;
}

/* HtsRootFromDllPath -- FUN_1807e0000.

   Turns ...\<root>\bin\x64-win64\halcon.dll into ...\<root>: drop a leading quote,
   cut at the last backslash, normalise with GetFullPathNameW, cut again, and cut a
   third time when the resulting last segment reads "bin" or "lib" -- the two
   strings the shipped body compares against at 0x183fb2f80 and 0x183fb2f7c. That
   rule is what makes the answer the root rather than the architecture directory. */
static char* HtsRootFromDllPath(Hproc_handle proc, char const* dllpath)
{
  char*    copy = NULL;
  wchar_t* wide = NULL;
  wchar_t* buf = NULL;
  char*    out = NULL;
  char*    p;
  size_t   len;
  size_t   cap = 0x20A;
  DWORD    n;
  Herror   rc;

  if (*dllpath == '"')
    dllpath++;

  len = strlen(dllpath);
  rc = HXAlloc(proc, len + 1, (void**)&copy);
  if (rc != H_MSG_OK || copy == NULL)
    return NULL;
  memcpy(copy, dllpath, len + 1);
  if (len > 1 && copy[len - 1] == '"')
    copy[len - 1] = '\0';

  p = strrchr(copy, '\\');
  if (p == NULL)
  {
    (void)HXFree(proc, copy);
    return NULL;
  }
  *p = '\0';

  if (HTranscodeHlibToSystemLongPath(proc, 4, &wide, copy, NULL, NULL)
      != H_MSG_OK)
  {
    (void)HXFree(proc, copy);
    return NULL;
  }

  buf = (wchar_t*)malloc(cap);
  if (buf == NULL)
  {
    (void)HXFreeGeneral(proc, wide);
    (void)HXFree(proc, copy);
    return NULL;
  }
  n = GetFullPathNameW(wide, 0x105, buf, NULL);
  if (n > 0x104)
  {
    free(buf);
    buf = (wchar_t*)malloc(((size_t)n + 1) * sizeof(wchar_t));
    if (buf == NULL)
    {
      (void)HXFreeGeneral(proc, wide);
      (void)HXFree(proc, copy);
      return NULL;
    }
    n = GetFullPathNameW(wide, n + 1, buf, NULL);
  }
  (void)HXFreeGeneral(proc, wide);

  if (n == 0)
  {
    free(buf);
    (void)HXFree(proc, copy);
    return NULL;
  }

  (void)HXFree(proc, copy);
  {
    Herror trc = HTranscodeSystemToHlib(proc, 4, &out, buf, NULL, NULL);

    free(buf);
    if (trc != H_MSG_OK)
      return NULL;
  }
  if (out == NULL)
    return NULL;

  /* Second cut, but only when the trailing segment is the architecture
     directory. 0x7e0495 loads "x64-win64" (nine characters, rva 0x3fb18ec) and
     0x7e04ac returns without touching the string when the comparison fails --
     which is why a halcon.dll that sits somewhere else, such as this project's
     build directory, comes back with its own directory rather than a parent. */
  p = strrchr(out, '\\');
  if (p == NULL)
    return out;
  if (strncmp(p + 1, "x64-win64", 9) != 0)
    return out;
  *p = '\0';

  /* Third cut only when what is left ends in "bin" or "lib" (0x7e0527 and
     0x7e0547 load the two three-character strings at rva 0x3fb2f7c and
     0x3fb2f80). */
  {
    char* q = strrchr(out, '\\');

    if (q != NULL
        && (strncmp(q + 1, "bin", 3) == 0 || strncmp(q + 1, "lib", 3) == 0))
      *q = '\0';
  }
  return out;
}

/* HGetHalconRootPh @0x7e0d00 and HGetHalconRoot @0x7e05c0 are the same body; the
   only difference is that the first passes its handle through to every allocation
   and the second passes NULL. Both answer with memory the caller owns, and both
   consult the environment first, so an explicit HALCONROOT wins over anything
   derived from the module path. */
static char* HtsHalconRoot(Hproc_handle proc)
{
  char* root = HtsEnvHalconRoot(proc);

  if (root != NULL)
    return root;
  if (HtsRootFallbackDone)
    return NULL;
  HtsRootFallbackDone = 1;

  {
    char* dllpath = HtsModulePath(proc);
    char* derived;
    wchar_t* w1 = NULL;
    wchar_t* w2 = NULL;
    bool a1 = false;
    bool a2 = false;
    BOOL ok;

    if (dllpath == NULL)
      return NULL;
    derived = HtsRootFromDllPath(proc, dllpath);
    (void)HXFree(proc, dllpath);
    if (derived == NULL)
      return NULL;

    if (HTranscodeHlibToSystem(proc, 1, &w1, "HALCONROOT", NULL, &a1)
        != H_MSG_OK)
    {
      (void)HXFree(proc, derived);
      return NULL;
    }
    if (HTranscodeHlibToSystem(proc, 1, &w2, derived, NULL, &a2) != H_MSG_OK)
    {
      if (a1)
        (void)HXFreeGeneral(proc, w1);
      (void)HXFree(proc, derived);
      return NULL;
    }
    ok = SetEnvironmentVariableW(w1, w2);
    if (a2)
      (void)HXFreeGeneral(proc, w2);
    if (a1)
      (void)HXFreeGeneral(proc, w1);
    if (ok != 0)
      return derived;

    (void)HXFree(proc, derived);
    return NULL;
  }
}

HLibExport char* HGetHalconRoot(void)
{
  return HtsHalconRoot(NULL);
}

HLibExport char* HGetHalconRootPh(Hproc_handle ph)
{
  return HtsHalconRoot(ph);
}

/* HGetEnv @0x7e1540.

   "HALCONROOT" is answered by the root machinery; the general path reads any
   other variable into a 514 byte wide buffer, retrying with twice the reported
   length when the value does not fit, and treats a zero length as an empty
   variable. The result is transcoded to hlib encoding and, for the two variables
   whose values commonly carry spaces, a matching pair of surrounding double
   quotes is removed.

   The shipped body compares the name with strncmp at the given lengths, so a
   prefix is enough -- this keeps that behaviour rather than requiring an exact
   match. */
HLibExport char* HGetEnv(char const* name)
{
  wchar_t* wide = NULL;
  wchar_t* buf = NULL;
  char*    out = NULL;
  bool     wideAlloc = false;
  size_t   len;
  DWORD    n;
  Herror   rc;

  if (name == NULL)
    return NULL;
  if (strncmp(name, "HALCONROOT", 11) == 0)
    return HGetHalconRootPh(HTSProcHandle());

  if (HTranscodeHlibToSystem(NULL, 1, &wide, name, NULL, &wideAlloc)
      != H_MSG_OK)
    return NULL;

  rc = HXAllocGeneral(NULL, 4, 0x202, (void**)&buf, NULL, 0x485);
  if (rc == H_MSG_OK && buf != NULL)
  {
    n = GetEnvironmentVariableW(wide, buf, 0x101);
    if (n > 0x101)
    {
      (void)HXFreeGeneral(NULL, buf);
      buf = NULL;
      rc = HXAllocGeneral(NULL, 4, ((size_t)n + 1) * sizeof(wchar_t),
                          (void**)&buf, NULL, 0x491);
      if (rc == H_MSG_OK && buf != NULL)
        n = GetEnvironmentVariableW(wide, buf, n + 1);
    }
    if (n == 0 && buf != NULL)
      *buf = L'\0';
  }

  if (buf != NULL && *buf != L'\0')
    (void)HTranscodeSystemToHlib(NULL, 4, &out, buf, NULL, NULL);
  if (buf != NULL)
    (void)HXFreeGeneral(NULL, buf);
  if (wideAlloc)
    (void)HXFreeGeneral(NULL, wide);

  if (out == NULL)
    return NULL;
  if (strncmp(name, "HALCONIMAGES", 13) != 0
      && strncmp(name, "HALCONEXTENSIONS", 17) != 0)
    return out;

  len = strlen(out);
  if (out[0] == '"' && len >= 2 && out[len - 1] == '"')
  {
    memmove(out, out + 1, len - 2);
    out[len - 2] = '\0';
  }
  return out;
}

/* HSetConsole @0x82c140.

   Rebinds the three standard streams. `flag` is passed straight to AttachConsole,
   so 0 means "attach to nothing" -- the caller wants the streams silenced -- while
   a process id (or ATTACH_PARENT_PROCESS, i.e. -1) attaches to that process's
   console.

   When the attach fails the error decides: ERROR_ACCESS_DENIED means a console is
   already there, so the streams are rebound to it, and any other error means there
   is none, so they go to "NUL:" instead. The shipped body spells the three targets
   as the literal strings "NUL:", "CONOUT$" and "CONIN$", and every stream is opened
   for writing except stdin. */
HLibExport void HSetConsole(int flag)
{
  FILE* rebind = NULL;

  if (flag != 0)
  {
    if (AttachConsole((DWORD)flag) != 0 || GetLastError() == 5 /* ERROR_ACCESS_DENIED */)
    {
      (void)freopen_s(&rebind, "CONOUT$", "w", stdout);
      (void)freopen_s(&rebind, "CONOUT$", "w", stderr);
      (void)freopen_s(&rebind, "CONIN$", "r", stdin);
      return;
    }
  }

  (void)freopen_s(&rebind, "NUL:", "w", stdout);
  (void)freopen_s(&rebind, "NUL:", "w", stderr);
  (void)freopen_s(&rebind, "NUL:", "r", stdin);
}

/* HCountSeconds @0x7F1FC0.

   Returns a wall clock reading in seconds. The body dispatches on the clock source
   selector at 0x4AA5210, which is zero in the shipped image, and case 0 is the
   calendar path: the current local time is broken into hour, minute, second and
   millisecond and recombined as seconds elapsed since midnight, with the
   millisecond part as the fractional remainder.

   So the value is not a monotonic uptime counter -- it wraps at midnight -- but for
   the elapsed time arithmetic the callers do the difference of two readings, which
   is unaffected by the wrap as long as the measurement stays inside one day. */
HLibExport double HCountSeconds(void)
{
  SYSTEMTIME st;

  GetLocalTime(&st);
  return (double)(st.wHour * 3600 + st.wMinute * 60 + st.wSecond)
         + (double)st.wMilliseconds / 1000.0;
}

/* ------------------------------------------------------------------------- */
/* dynamic library loading                                                   */
/* ------------------------------------------------------------------------- */

/* One entry per loaded library, with the same three fields the shipped code
   keeps: the name the caller asked for at +0x00, the module at +0x08 and a
   reference count at +0x10. A name already present is handed back with the count
   bumped, so opening the same library twice yields the same handle. */
typedef struct HtsDynLib
{
  char*     name;
  HMODULE   module;
  INT4_8    refs;
} HtsDynLib;

static HtsDynLib**      HtsDynLibTable;
static INT4_8           HtsDynLibCount;
static CRITICAL_SECTION HtsDynLibLock;
static INIT_ONCE        HtsDynLibOnce = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK HtsDynLibInit(PINIT_ONCE once, PVOID param, PVOID* ctx)
{
  (void)once;
  (void)param;
  (void)ctx;
  InitializeCriticalSection(&HtsDynLibLock);
  return TRUE;
}

static void HtsDynLibLockAcquire(void)
{
  (void)InitOnceExecuteOnce(&HtsDynLibOnce, HtsDynLibInit, NULL, NULL);
  EnterCriticalSection(&HtsDynLibLock);
}

static void HtsDynLibLockRelease(void)
{
  LeaveCriticalSection(&HtsDynLibLock);
}

/* The shipped Open and Close both take the same lock around the table, and the
   table is a plain array that grows one slot at a time. */
static HtsDynLib* HtsDynLibFind(char const* name)
{
  INT4_8 i;

  for (i = 0; i < HtsDynLibCount; i++)
  {
    if (HtsDynLibTable[i] != NULL && strcmp(HtsDynLibTable[i]->name, name) == 0)
      return HtsDynLibTable[i];
  }
  return NULL;
}

static int HtsDynLibAppend(HtsDynLib* lib)
{
  HtsDynLib** grown = (HtsDynLib**)realloc(
      HtsDynLibTable, (size_t)(HtsDynLibCount + 1) * sizeof(HtsDynLib*));

  if (grown == NULL)
    return 0;
  HtsDynLibTable = grown;
  HtsDynLibTable[HtsDynLibCount++] = lib;
  return 1;
}

static void HtsDynLibRemove(HtsDynLib* lib)
{
  INT4_8 i;

  for (i = 0; i < HtsDynLibCount; i++)
  {
    if (HtsDynLibTable[i] == lib)
    {
      INT4_8 j;

      for (j = i; j + 1 < HtsDynLibCount; j++)
        HtsDynLibTable[j] = HtsDynLibTable[j + 1];
      HtsDynLibCount--;
      return;
    }
  }
}

/* HSetExtendedErrorInfo takes ownership of a heap message; build one the same
   shape the shipped code does. */
static void HtsDynLibReportError(INT4_8 code, char const* fmt, char const* a,
                                 char const* b)
{
  Hproc_handle proc = NULL;

  if (HGetHProc(0xffffffff, &proc) != H_MSG_OK)
    return;
  if (proc == NULL)
    return;

  {
    int const n = _scprintf(fmt, a, b);
    char*     msg;

    if (n <= 0)
      return;
    msg = (char*)malloc((size_t)n + 1);
    if (msg == NULL)
      return;
    (void)_snprintf_s(msg, (size_t)n + 1, _TRUNCATE, fmt, a, b);
    (void)HSetExtendedErrorInfo(proc, code, msg);
  }
}

/* HDynLibOpen @0x81CE00.

   `path` is the library name, `out` receives the handle and `report` says whether
   a failure should be recorded as an extended error. An already loaded name is
   returned with its reference count bumped rather than loaded twice, which is what
   makes the companion Close's count meaningful. */
HLibExport Herror HDynLibOpen(char const* path, HtsDynLib** out, char report)
{
  HtsDynLib* lib;
  HMODULE    module;

  if (out != NULL)
    *out = NULL;
  if (path == NULL || out == NULL)
    return 8602;

  HtsDynLibLockAcquire();

  lib = HtsDynLibFind(path);
  if (lib != NULL)
  {
    lib->refs++;
    HtsDynLibLockRelease();
    *out = lib;
    return H_MSG_OK;
  }

  module = LoadLibraryA(path);
  if (module == NULL)
  {
    HtsDynLibLockRelease();
    /* A library that cannot be loaded answers 8600 -- "error opening library" --
       and not the 8602 the lookup path uses for a missing symbol. The probe pins
       the difference. */
    if (report != 0)
      HtsDynLibReportError(8600, "Error opening library '%s': %s", path,
                           "<unknown error>");
    return 8600;
  }

  lib = (HtsDynLib*)malloc(sizeof *lib);
  if (lib == NULL)
  {
    HtsDynLibLockRelease();
    (void)FreeLibrary(module);
    return 8600;
  }

  lib->name = (char*)malloc(strlen(path) + 1);
  if (lib->name == NULL)
  {
    HtsDynLibLockRelease();
    free(lib);
    (void)FreeLibrary(module);
    return 8600;
  }
  memcpy(lib->name, path, strlen(path) + 1);
  lib->module = module;
  lib->refs   = 1;

  if (!HtsDynLibAppend(lib))
  {
    HtsDynLibLockRelease();
    free(lib->name);
    free(lib);
    (void)FreeLibrary(module);
    return 8600;
  }

  HtsDynLibLockRelease();
  *out = lib;
  return H_MSG_OK;
}

/* HDynLibLookup @0x81E580.

   Resolves one symbol in an already opened library. A miss is only recorded as an
   extended error when `report` asks for it, and the answer is 8602 either way. */
HLibExport Herror HDynLibLookup(HtsDynLib* lib, char const* name, void** out,
                                char report)
{
  FARPROC fn;

  if (lib == NULL || name == NULL || out == NULL)
    return 8602;

  fn = GetProcAddress(lib->module, name);
  *out = (void*)fn;
  if (fn != NULL)
    return H_MSG_OK;

  if (report != 0)
    HtsDynLibReportError(8600, "Error looking for symbol '%s': %s", name,
                         "<unknown error>");
  return 8602;
}

/* HDynLibClose @0x81C680.

   Drops one reference; the library is only unloaded and removed from the table
   when the count reaches zero. */
HLibExport Herror HDynLibClose(HtsDynLib* lib)
{
  if (lib == NULL)
    return H_MSG_OK;

  HtsDynLibLockAcquire();

  lib->refs--;
  if (lib->refs != 0)
  {
    HtsDynLibLockRelease();
    return H_MSG_OK;
  }

  if (FreeLibrary(lib->module) == 0)
  {
    HtsDynLibLockRelease();
    HtsDynLibReportError(8600, "Error closing library '%s': %s", lib->name,
                         "<unknown error>");
    return H_MSG_OK;
  }

  HtsDynLibRemove(lib);
  free(lib->name);
  free(lib);

  HtsDynLibLockRelease();
  return H_MSG_OK;
}
