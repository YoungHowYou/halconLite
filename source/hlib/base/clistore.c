/*****************************************************************************
 * clistore.c -- output control parameter retrieval (halcon.dll)
 *****************************************************************************
 *
 * The halconc stores (HcStoreOCL/OCD/OCS) are pure trampolines into these
 * functions, so the semantics below are the contract the C interface exposes.
 *
 *   CLIStoreOCL @0x1807630c0
 *     arr  = *(HProcParam***)(ctx+0x660);  slot = arr[par];
 *     out == NULL            -> return err unchanged
 *     err != H_MSG_OK        -> *out = -1, return err
 *     slot == NULL || num!=1 -> *out = -1, return 7001 (0x1b59)
 *     type == LONG           -> *out = elem.l[0]
 *     type == DOUBLE         -> *out = (Hlong)elem.d[0]      (cvttsd2si)
 *     type == HANDLE         -> handle conversion, then the slot is cleared
 *                               and the initialized bit is dropped
 *     else                   -> return 7002 (0x1b5a)
 *
 *   CLIStoreOCD @0x1807631c0   same, but a DOUBLE result and -1.0 on failure
 *   CLIStoreOCS @0x180763240   same, but copies the string and clears the slot
 *
 * The HANDLE branch needs the handle layer (0x18085fd40 = handle -> pointer),
 * which does not exist yet; it reports 7002 exactly like any unsupported type.
 *
 *****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <stdlib.h>

#include "Halcon.h"
#include "hlib/HInstance.h"

#include "hproc_internal.h"

extern Herror HctFreeArray(Hproc_handle proc, HProcParam* t);

#define HERRLITE_BAD_OUTPUT_PARAM   7001 /* 0x1b59: slot missing or not scalar */
#define HERRLITE_BAD_OUTPUT_TYPE    7002 /* 0x1b5a: type not convertible       */

static HProcParam* HprocOutCtrlSlot(HProcContext* ctx, int par)
{
  HProcParam** arr =
      (HProcParam**)*(void**)(void*)((unsigned char*)ctx +
                                     HPROC_CTX_OUT_CTRL_BASE);
  if (arr == NULL)
    return NULL;
  return arr[par];
}

/* 0x180869800 clears a parameter slot; the initialized bit follows after. */
static void HprocClearOutputSlot(HProcContext* ctx, int par, HProcParam* slot)
{
  slot->value.p = NULL;
  slot->type = 0;
  slot->num = 0;
  slot->capacity = 0;
  slot->flags = 0;
  /* Clearing a slot after handing its contents over is a different operation from
     resetting a tuple: `elem` must go NULL so a second release cannot follow a
     stale pointer. tests/clistore.c pins this. */
  slot->elem.p = NULL;
  *(uint32_t*)(void*)((unsigned char*)ctx + HPROC_CTX_INIT_OC_BITS) &=
      ~(1u << par);
}

/* True when the slot lives inside the call context, i.e. the operator wrote a
   private output slot instead of a caller tuple bound with HcInitOCT. Only then
   does this function own the element block and have to release it. */
static bool HprocSlotIsEmbedded(HProcContext* ctx, HProcParam* slot)
{
  unsigned char* p    = (unsigned char*)slot;
  unsigned char* base = (unsigned char*)ctx + HPROC_CTX_OUT_PARAM;
  unsigned char* end  = (unsigned char*)ctx + HPROC_CTX_INIT_OC_BITS;

  return p >= base && p < end;
}

/* CLIStoreOCT @0x180763580 -- hand a finished output tuple back to the caller.
 *
 *   out == NULL || err != H_MSG_OK   -> return err unchanged   (0x180763592)
 *   tuple type 8 (MIXED) / 16 (HANDLE) -> each handle element is translated to
 *                                        a pointer with 0x18085fd40
 *   then ctx->[0xac8] loses bit `par`                         (0x180763702)
 *
 * There is no copy: when the operator wrote into a caller tuple bound with
 * HcInitOCT the data is already where the caller wants it. When it wrote its
 * own slot, the block it allocated must be released here because the context
 * is plain memory in HalconLite and has no destructor.
 */
HLibExport Herror CLIStoreOCT(Hproc_handle proc, int par, void* out_tuple, Herror err)
{
  HProcContext* ctx;
  HProcParam*   slot;
  HProcParam**  arr;

  if (out_tuple == NULL || err != H_MSG_OK)
    return err;

  ctx = ((HProcInstance*)proc)->ctx;
  arr = (HProcParam**)*(void**)(void*)((unsigned char*)ctx +
                                       HPROC_CTX_OUT_CTRL_BASE);
  slot = arr != NULL ? arr[par] : NULL;

  if (slot != NULL && HprocSlotIsEmbedded(ctx, slot))
    (void)HctFreeArray(proc, slot);

  *(uint32_t*)(void*)((unsigned char*)ctx + HPROC_CTX_INIT_OC_BITS) &=
      ~(1u << par);
  return H_MSG_OK;
}
/* CLIStoreOCTEnc @0x1807638?? -- same contract with an extra encoding flag. */
HLibExport Herror CLIStoreOCTEnc(Hproc_handle proc, int par, void* out_tuple, Herror err,
                      bool encoded)
{
  (void)encoded;
  return CLIStoreOCT(proc, par, out_tuple, err);
}

HLibExport Herror CLIStoreOCL(Hproc_handle proc, int par, Hlong* out, Herror err)
{
  HProcContext* ctx;
  HProcParam*   slot;

  if (proc == NULL)
    return err;
  ctx  = ((HProcInstance*)proc)->ctx;
  slot = HprocOutCtrlSlot(ctx, par);

  if (out == NULL)
    return err;
  if (err != H_MSG_OK)
  {
    *out = -1;
    return err;
  }
  if (slot == NULL || slot->num != 1)
  {
    *out = -1;
    return HERRLITE_BAD_OUTPUT_PARAM;
  }

  if (slot->type == HPROC_PARAM_TYPE_LONG)
  {
    *out = slot->elem.l[0];
    return err;
  }
  if (slot->type == HPROC_PARAM_TYPE_DOUBLE)
  {
    *out = (Hlong)slot->elem.d[0];
    return err;
  }
  return HERRLITE_BAD_OUTPUT_TYPE;
}

HLibExport Herror CLIStoreOCD(Hproc_handle proc, int par, double* out, Herror err)
{
  HProcContext* ctx;
  HProcParam*   slot;

  if (proc == NULL)
    return err;
  ctx  = ((HProcInstance*)proc)->ctx;
  slot = HprocOutCtrlSlot(ctx, par);

  if (out == NULL)
    return err;
  if (err != H_MSG_OK)
  {
    *out = -1.0;
    return err;
  }
  if (slot == NULL || slot->num != 1)
  {
    *out = -1.0;
    return HERRLITE_BAD_OUTPUT_PARAM;
  }

  if (slot->type == HPROC_PARAM_TYPE_LONG)
  {
    *out = (double)slot->elem.l[0];
    return err;
  }
  if (slot->type == HPROC_PARAM_TYPE_DOUBLE)
  {
    *out = slot->elem.d[0];
    return err;
  }
  return HERRLITE_BAD_OUTPUT_TYPE;
}

HLibExport Herror CLIStoreOCS(Hproc_handle proc, int par, char* out, Herror err)
{
  HProcContext* ctx;
  HProcParam*   slot;

  if (proc == NULL)
    return err;
  ctx  = ((HProcInstance*)proc)->ctx;
  slot = HprocOutCtrlSlot(ctx, par);

  if (out == NULL)
    return err;
  if (err != H_MSG_OK)
  {
    *out = '\0';
    return err;
  }
  if (slot == NULL || slot->num != 1)
  {
    *out = '\0';
    return HERRLITE_BAD_OUTPUT_PARAM;
  }
  if (slot->type != HPROC_PARAM_TYPE_STRING)
    return HERRLITE_BAD_OUTPUT_TYPE;

  strcpy(out, slot->elem.s[0] != NULL ? slot->elem.s[0] : "");
  HprocClearOutputSlot(ctx, par, slot);
  return err;
}

/* CLIStoreOCSEnc -- the encoded variant. The encoding flag only selects the
   string transcoding, which HalconLite already performs as UTF-8. */
HLibExport Herror CLIStoreOCSEnc(Hproc_handle proc, int par, char* out, Herror err,
                      bool encoded)
{
  (void)encoded;
  return CLIStoreOCS(proc, par, out, err);
}

/* CLIIsLicenseError -- transcribes the two range tests at 0x180767980. The
   second comparison is unsigned after `add ecx, 0xfffff704`, so a code below
   2300 wraps to a huge value and correctly falls through to zero instead of
   landing inside the window. */
bool CLIIsLicenseError(Herror err)
{
  unsigned int const code = (unsigned int)err;

  if (code >= 2003u && code <= 2003u + 0x58u)
    return true;
  if (code - 2300u <= 0x54u && code >= 2300u)
    return true;
  return false;
}

/* CLIStoreICTEnc @0x762B80.

   Installs an input control tuple into the call context, transcoding its strings
   on the way when the caller's encoding and the library's disagree.

   The tuple is always published into the pointer array at ctx+0x108+par*8, and a
   scalar has its element pointer re-seated on the tuple itself first. That part is
   unconditional -- it happens even when no transcoding is needed.

   Transcoded text is written into the slot *body* at ctx+0x1A8+par*0x30, which the
   pointer array then points at. The shipped body reaches that address by
   arithmetic rather than through the array, and does it once: after the first
   element has caused the whole array to be installed in the slot, further elements
   are patched in place.

   Only string (type 4) and mixed (type 8) tuples are considered, and inside a mixed
   only the elements whose own tag is 4. `encoded` selects the direction: false
   means the caller speaks the system codeset and the library wants UTF-8, true is
   the reverse. */
HLibExport Herror CLIStoreICTEnc(Hproc_handle proc, int par, HProcParam* tuple,
                                 bool encoded)
{
  static int    local8bit_is_utf8; /* 0 undecided, 1 yes, -1 no */
  HProcContext* ctx;
  HProcParam*   slot;
  INT4_8        num;
  INT4_8        i;
  Herror        err;

  if (proc == NULL)
    return 0xB10;

  ctx = ((HProcInstance*)proc)->ctx;

  if (local8bit_is_utf8 == 0)
    local8bit_is_utf8 = (HGetLocal8bitCodesetRaw() == 0xFDE9) ? 1 : -1;

  if (local8bit_is_utf8 > 0 || tuple == NULL)
    goto publish;

  num = tuple->num;
  if ((int)encoded == (HGetHlibEncoding() == 2))
    goto publish;
  if (num <= 0)
    goto publish;
  if (tuple->type != HPROC_PARAM_TYPE_STRING
      && tuple->type != HPROC_PARAM_TYPE_MIXED)
    goto publish;

  slot = (HProcParam*)(void*)((char*)ctx + HPROC_CTX_IN_CTRL_SLOT
                              + (size_t)par * 0x30);

  if (tuple->type == HPROC_PARAM_TYPE_STRING)
  {
    char** src = (char**)tuple->elem.p;
    char** dst = NULL;

    for (i = 0; i < num; i++)
    {
      char* converted = NULL;
      char  changed = 0;

      if (!encoded)
        err = HTranscodeCodesetToUtf8(proc, 2, HGetLocal8bitCodesetRaw(),
                                      &converted, src[i], 0, &changed);
      else
        err = HTranscodeUtf8ToCodeset(proc, 2, HGetLocal8bitCodesetRaw(),
                                      &converted, src[i], 0, &changed);
      if (err != H_MSG_OK)
        return err;
      if (!changed)
        continue;

      if (dst == NULL)
      {
        if (tuple == slot)
        {
          dst = (char**)tuple->elem.p;
        }
        else
        {
          err = HctSetArrayFromCopy(proc, slot, HPROC_PARAM_TYPE_STRING,
                                    tuple->elem.p, num, 0);
          if (err != H_MSG_OK)
            return err;
          dst = (char**)slot->elem.p;
        }
      }
      dst[i] = converted;
    }
  }
  else
  {
    /* Mixed elements are 16 bytes: the value first, then its own type tag. */
    char*  src = (char*)tuple->elem.p;
    char** dst = NULL;

    for (i = 0; i < num; i++)
    {
      char const* value = *(char* const*)(void*)(src + (size_t)i * 16);
      int const   tag   = *(int const*)(void*)(src + (size_t)i * 16 + 8);
      char*       converted = NULL;
      char        changed = 0;

      if (tag != HPROC_PARAM_TYPE_STRING)
        continue;

      if (!encoded)
        err = HTranscodeCodesetToUtf8(proc, 2, HGetLocal8bitCodesetRaw(),
                                      &converted, value, 0, &changed);
      else
        err = HTranscodeUtf8ToCodeset(proc, 2, HGetLocal8bitCodesetRaw(),
                                      &converted, value, 0, &changed);
      if (err != H_MSG_OK)
        return err;
      if (!changed)
        continue;

      if (dst == NULL)
      {
        if (tuple == slot)
        {
          dst = (char**)tuple->elem.p;
        }
        else
        {
          err = HctSetArrayFromCopy(proc, slot, HPROC_PARAM_TYPE_MIXED,
                                    tuple->elem.p, num, 0);
          if (err != H_MSG_OK)
            return err;
          dst = (char**)slot->elem.p;
        }
      }
      *(char**)(void*)((char*)dst + (size_t)i * 16) = converted;
    }
  }

publish:
  if (tuple != NULL && tuple->capacity == 0)
    tuple->elem.p = tuple;
  *(void**)(void*)((char*)ctx + HPROC_CTX_IN_CTRL_PTR + (size_t)par * 8) = tuple;
  return H_MSG_OK;
}

/* CLIStoreICSEnc @0x762900 (364 bytes) and CLIStoreICWS @0x762a80 (240 bytes).

   Both publish a ONE ELEMENT string scalar into input control slot `par`, which
   is the same slot arithmetic CLIStoreICTEnc uses:

       slot = ctx + 0x1a8 + par * 0x30
       ctx[0x108 + par * 8] = slot
       slot->value = text ? text : s_default
       slot->type = 4   (string)   num = 1   capacity = 0   flags = 0
       slot->elem = slot

   The difference is where the text comes from and whether it needs converting.

   ICSEnc takes a narrow string plus a flag saying whether the caller's bytes are
   already UTF-8. It keeps a three-state memory of whether the local 8 bit code
   page is UTF-8 (0 undecided, 1 yes, -1 no) so the check runs once, and then
   converts only when the flag disagrees with the current hlib encoding. A failed
   conversion leaves the original pointer published.

   ICWS takes a wide string, converts it with HTranscodeSystemToHlib, and
   publishes only when nothing had to be substituted; otherwise it reports the
   transcoding failure and publishes nothing. */
extern HLibExport char* s_default;

static void HtsStoreICString(Hproc_handle proc, int par, char const* text)
{
  HProcContext* ctx = ((HProcInstance*)proc)->ctx;
  HProcParam*   slot = (HProcParam*)(void*)((char*)ctx + HPROC_CTX_IN_CTRL_SLOT
                                            + (size_t)par * 0x30);

  *(void**)(void*)((char*)ctx + HPROC_CTX_IN_CTRL_PTR + (size_t)par * 8) = slot;
  slot->value.s  = (char*)((text != NULL) ? text : s_default);
  slot->type     = HPROC_PARAM_TYPE_STRING;
  slot->num      = 1;
  slot->capacity = 0;
  slot->flags    = 0;
  slot->elem.p   = slot;
}

/* The shipped body has no declared return type; the register left in EAX is the
   last conversion's status, which no caller reads. */
HLibExport void CLIStoreICSEnc(Hproc_handle proc, int par, char const* text,
                               bool encoded)
{
  static int local8bit_is_utf8; /* 0 undecided, 1 yes, -1 no */
  char const* publish = text;

  if (proc == NULL)
    return;

  if (local8bit_is_utf8 == 0)
    local8bit_is_utf8 = (HGetLocal8bitCodesetRaw() == 0xFDE9) ? 1 : -1;
  else if (local8bit_is_utf8 > 0)
    goto publish_now;

  if ((bool)encoded != (HGetHlibEncoding() == 2) && text != NULL && text[0] != '\0')
  {
    char* converted = NULL;
    char  changed   = 0;
    Herror err;

    if (!encoded)
      err = HTranscodeCodesetToUtf8(proc, 2, HGetLocal8bitCodesetRaw(), &converted,
                                    text, NULL, &changed);
    else
      err = HTranscodeUtf8ToCodeset(proc, 2, HGetLocal8bitCodesetRaw(), &converted,
                                    text, NULL, &changed);
    if (err == H_MSG_OK && changed)
      publish = converted;
  }

publish_now:
  HtsStoreICString(proc, par, publish);
}

HLibExport void CLIStoreICWS(Hproc_handle proc, int par, wchar_t const* text)
{
  char*  converted = NULL;
  int32_t changed  = 0;

  if (proc == NULL)
    return;
  if (HTranscodeSystemToHlib(proc, 2, &converted, text, &changed, NULL)
      != H_MSG_OK)
    converted = "wide string to hlib encoding failed";
  if (changed != 0)
    return; /* the shipped body reports a transcoding error and publishes nothing */
  HtsStoreICString(proc, par, converted);
}
