#include <string.h>

#include "Halcon.h"
#include "hproc_internal.h"
#include "hlib/IOSpy.h"

static HProcParam* HtsInputSlot(Hproc_handle ph, int par)
{
  HProcInstance* inst = (HProcInstance*)ph;
  HProcParam** slots;
  if (inst == NULL || inst->ctx == NULL || par < 1 || par > HPROC_MAX_CTRL_PAR)
    return NULL;
  slots = (HProcParam**)*(void**)((unsigned char*)inst->ctx + HPROC_CTX_IN_CTRL_BASE);
  return slots != NULL ? slots[par - 1] : NULL;
}

static Herror HtsCopyStringTmp(Hproc_handle ph, char const* src, char** out)
{
  HProcInstance* inst = (HProcInstance*)ph;
  size_t n = src != NULL ? strlen(src) + 1 : 1;
  unsigned char* next = inst->ctx->string_next;
  if (next == NULL || inst->ctx->string_end == NULL ||
      next + n >= inst->ctx->string_end)
    return 0x1b5e;
  if (src != NULL)
    memcpy(next, src, n);
  else
    next[0] = '\0';
  *out = (char*)next;
  inst->ctx->string_next = next + n;
  return H_MSG_OK;
}

static Herror HtsWriteNumber(Hproc_handle ph, int par, int wanted,
                             INT4_8 type, Hpar value, Hcpar* out)
{
  /* Cross-type requests are satisfied by conversion (the shipped HLI
     accepts HGetSPar(..., DOUBLE_PAR) for an integer argument and vice
     versa); only genuinely incompatible kinds fail with #120n. */
  if (type == LONG_PAR && (wanted & DOUBLE_PAR) != 0)
  {
    out->par.d = (double)value.l;
    out->type = DOUBLE_PAR;
  }
  else if (type == DOUBLE_PAR && (wanted & LONG_PAR) != 0)
  {
    out->par.l = (INT4_8)(value.d >= 0.0 ? value.d + 0.5 : value.d - 0.5);
    out->type = LONG_PAR;
  }
  else if ((wanted & type) == 0)
    return par + 0x4b0;
  else
  {
    out->par = value;
    out->type = (int)type;
  }
  return H_MSG_OK;
}

Herror HPGetCPar(Hproc_handle ph, int par, int wanted, Hcpar* val,
                 INT4_8 min, INT4_8 max, INT4_8* num)
{
  HProcParam* slot = HtsInputSlot(ph, par);
  INT4_8 i;
  if (slot == NULL)
    return 0x899;
  if (slot->num < min || slot->num > max)
    return par + 0x578;
  if (num != NULL)
    *num = slot->num;
  for (i = 0; i < slot->num; i++)
  {
    Herror err;
    if (slot->type == HPROC_PARAM_TYPE_MIXED)
    {
      Hcpar* src = (Hcpar*)slot->elem.p;
      if (src[i].type == STRING_PAR)
      {
        if ((wanted & STRING_PAR) == 0)
          return par + 0x4b0;
        err = HtsCopyStringTmp(ph, src[i].par.s, &val[i].par.s);
        if (err != H_MSG_OK)
          return err;
        val[i].type = STRING_PAR;
      }
      else if (src[i].type == HANDLE_PAR)
      {
        if ((wanted & HANDLE_PAR) == 0)
          return par + 0x4b0;
        val[i].par.h = src[i].par.h;
        val[i].type = HANDLE_PAR;
      }
      else
      {
        Hpar value = src[i].par;
        err = HtsWriteNumber(ph, par, wanted, src[i].type, value, &val[i]);
        if (err != H_MSG_OK)
          return err;
      }
    }
    else if (slot->type == HPROC_PARAM_TYPE_STRING)
    {
      char const* s = slot->capacity == 0 ? slot->value.s : slot->elem.s[i];
      if ((wanted & STRING_PAR) == 0)
        return par + 0x4b0;
      err = HtsCopyStringTmp(ph, s, &val[i].par.s);
      if (err != H_MSG_OK)
        return err;
      val[i].type = STRING_PAR;
    }
    else if (slot->type == HPROC_PARAM_TYPE_HANDLE)
    {
      void* const* handles = (void* const*)slot->elem.p;

      if ((wanted & HANDLE_PAR) == 0)
        return par + 0x4b0;
      val[i].par.h = (Hphandle)(slot->capacity == 0 ? slot->value.p
                                                    : handles[i]);
      val[i].type = HANDLE_PAR;
    }
    else if (slot->type == HPROC_PARAM_TYPE_LONG)
    {
      Hpar value;
      value.l = slot->capacity == 0 ? slot->value.l : slot->elem.l[i];
      err = HtsWriteNumber(ph, par, wanted, LONG_PAR, value, &val[i]);
      if (err != H_MSG_OK)
        return err;
    }
    else if (slot->type == HPROC_PARAM_TYPE_DOUBLE)
    {
      Hpar value;
      value.d = slot->capacity == 0 ? slot->value.d : slot->elem.d[i];
      err = HtsWriteNumber(ph, par, wanted, DOUBLE_PAR, value, &val[i]);
      if (err != H_MSG_OK)
        return err;
    }
    else
      return par + 0x4b0;
  }
  return H_MSG_OK;
}

Herror HPGetCParNum(Hproc_handle ph, int par, INT4_8* num)
{
  HProcParam* slot = HtsInputSlot(ph, par);
  if (slot == NULL)
    return 0x899;
  if (num != NULL)
    *num = slot->num;
  return H_MSG_OK;
}

HLibExport void HPGetPElem(Hproc_handle ph, int par, void const** elem,
                           INT4_8* num, int* type)
{
  HProcParam* slot = HtsInputSlot(ph, par);

  if (elem != NULL)
    *elem = NULL;
  if (num != NULL)
    *num = 0;
  if (type != NULL)
    *type = 0;
  if (slot == NULL)
    return;
  if (elem != NULL)
    *elem = slot->capacity == 0 ? (void const*)&slot->value : slot->elem.p;
  if (num != NULL)
    *num = slot->num;
  if (type != NULL)
    *type = slot->type;
}

HLibExport Herror HPGetPElemD(Hproc_handle ph, int par, int convert,
                              double const* H_RESTRICT* elem, INT4_8* num)
{
  HProcParam* slot = HtsInputSlot(ph, par);
  double* converted;
  INT4_8 i;
  Herror err;

  if (slot == NULL)
    return 0x899;
  if (elem == NULL || num == NULL)
    return H_MSG_FAIL;
  *elem = NULL;
  *num = slot->num;
  /* An empty tuple satisfies every element read: the shipped runtime answers
     0 elements here (measured: cv_lm_fit passes Z := [] into HPGetPElemD). */
  if (slot->num == 0)
    return H_MSG_OK;
  if (slot->type == HPROC_PARAM_TYPE_DOUBLE)
  {
    *elem = slot->capacity == 0 ? &slot->value.d : slot->elem.d;
    return H_MSG_OK;
  }
  if (convert == CONV_NONE ||
      (slot->type != HPROC_PARAM_TYPE_LONG && slot->type != HPROC_PARAM_TYPE_MIXED))
    return par + 0x4b0;
  err = HXAllocTmp(ph, &converted, (size_t)slot->num * sizeof(double),
                   __FILE__, __LINE__);
  if (err != H_MSG_OK)
    return err;
  for (i = 0; i < slot->num; i++)
  {
    if (slot->type == HPROC_PARAM_TYPE_LONG)
      converted[i] = (double)(slot->capacity == 0 ? slot->value.l : slot->elem.l[i]);
    else
    {
      Hcpar const* value = (Hcpar const*)slot->elem.p + i;
      if (value->type == LONG_PAR)
        converted[i] = (double)value->par.l;
      else if (value->type == DOUBLE_PAR)
        converted[i] = value->par.d;
      else
        return par + 0x4b0;
    }
  }
  *elem = converted;
  return H_MSG_OK;
}

bool IOGetSpyProcCallSwitch(void) { return false; }
void IOSpyProcCall(const char* proc, INT4_8 line, const char* file)
{
  (void)proc;
  (void)line;
  (void)file;
}
Herror IOSpyCPar(Hproc_handle proc_handle, int par, Hcpar const* val,
                 INT4_8 num, bool input)
{
  (void)proc_handle;
  (void)par;
  (void)val;
  (void)num;
  (void)input;
  return H_MSG_OK;
}
Herror HProcessErr(const char* proc, Herror err, INT4_8 line, const char* file)
{
  /* The shipped HCkP reports a failing call through here before handing the
     code back, so this is where an extension package's first failure becomes
     visible in source terms. HTS_XPKG_LOG records it (see extpkg.c). */
  extern void HtsPkgDiag(char const* fmt, ...);

  HtsPkgDiag("HProcessErr: %s failed with %d (%s:%lld)",
             proc != NULL ? proc : "?", (int)err, file != NULL ? file : "?",
             (long long)line);
  return err;
}

/* HPGetPPar @0x755780: array of Hcpar value structs for a mixed-typed read of
   an input control parameter. The HProcParam slot is layout-compatible with
   Hcpar (value @0x00, type @0x08), so the single inline value answers as the
   slot itself; pure arrays are copied into proc tmp memory with the type tag
   filled in; a MIXED slot already stores Hcpar elements and is handed out
   directly. Wrong kinds fail with #120n like HPGetCPar. */
HLibExport Herror HPGetPPar(Hproc_handle ph, int par,
                            Hcpar const* H_RESTRICT* val, INT4_8* num)
{
  HProcParam* slot = HtsInputSlot(ph, par);
  Hcpar*      out;
  INT4_8      i;
  Herror      err;

  if (val == NULL || num == NULL)
    return H_MSG_FAIL;
  *val = NULL;
  *num = 0;
  if (slot == NULL)
    return 0x899;
  if (slot->capacity + slot->num == 1)
  {
    *val = (Hcpar const*)slot;
    *num = slot->num;
    return H_MSG_OK;
  }
  switch (slot->type)
  {
    case 0:
      if (slot->num == 0)
        return H_MSG_OK;
      return par + 0x4b0;
    case HPROC_PARAM_TYPE_MIXED:
      *val = (Hcpar const*)slot->elem.p;
      *num = slot->num;
      return H_MSG_OK;
    case HPROC_PARAM_TYPE_LONG:
    case HPROC_PARAM_TYPE_DOUBLE:
    case HPROC_PARAM_TYPE_STRING:
    case HPROC_PARAM_TYPE_HANDLE:
    {
      size_t count = slot->num > 0 ? (size_t)slot->num : 1;

      err = HXAllocTmp(ph, &out, count * sizeof(Hcpar),
                       "../../source/hlib/base/CORE1.c", 0x74);
      if (err != H_MSG_OK)
        return err;
      for (i = 0; i < slot->num; i++)
      {
        if (slot->type == HPROC_PARAM_TYPE_LONG)
        {
          out[i].par.l = slot->elem.l[i];
          out[i].type  = LONG_PAR;
        }
        else if (slot->type == HPROC_PARAM_TYPE_DOUBLE)
        {
          out[i].par.d = slot->elem.d[i];
          out[i].type  = DOUBLE_PAR;
        }
        else if (slot->type == HPROC_PARAM_TYPE_STRING)
        {
          out[i].par.s = slot->elem.s[i];
          out[i].type  = STRING_PAR;
        }
        else
        {
          void* const* handles = (void* const*)slot->elem.p;

          out[i].par.h = (Hphandle)handles[i];
          out[i].type  = HANDLE_PAR;
        }
      }
      *val = out;
      *num = slot->num;
      return H_MSG_OK;
    }
    default:
      return par + 0x4b0;
  }
}
