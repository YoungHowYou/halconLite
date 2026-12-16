/* opdispatch.c test -- CCallHProc and the get_operator_name operator (1110)
 *
 * This is the first end-to-end operator run: the instance is created for opid
 * 1110, the pattern goes into the input slot exactly like HcStoreICS writes it,
 * CCallHProc dispatches to the operator, and the resulting name list is read
 * back out of the output slot.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"
#include "hlib/HInstance.h"

#include "hproc_internal.h"

static int failures = 0;

#define CHECK(cond)                                                           \
  do                                                                          \
  {                                                                           \
    if (!(cond))                                                              \
    {                                                                         \
      printf("FAIL line %d: %s\n", __LINE__, #cond);                          \
      failures++;                                                             \
    }                                                                         \
  } while (0)

static HProcParam* in_slot(HProcContext* ctx, int par)
{
  HProcParam** arr = (HProcParam**)*(void**)(void*)((unsigned char*)ctx +
                                                    HPROC_CTX_IN_CTRL_BASE);
  HProcParam*  slot = (HProcParam*)(void*)((unsigned char*)ctx +
                                           HPROC_CTX_IN_PARAM +
                                           (size_t)par * HPROC_PARAM_SIZE);
  arr[par] = slot;
  return slot;
}

static HProcParam* out_slot(HProcContext* ctx, int par)
{
  HProcParam** arr = (HProcParam**)*(void**)((unsigned char*)ctx +
                                             HPROC_CTX_OUT_CTRL_BASE);
  HProcParam*  slot = (HProcParam*)(void*)((unsigned char*)ctx +
                                           HPROC_CTX_OUT_PARAM +
                                           (size_t)par * HPROC_PARAM_SIZE);
  arr[par] = slot;
  return slot;
}

static void bind_string(HProcParam* slot, char** cell, char const* value)
{
  *cell = (char*)value;
  slot->value.p  = NULL;
  slot->type     = HPROC_PARAM_TYPE_STRING;
  slot->num      = 1;
  slot->capacity = 0;
  slot->flags    = 0;
  slot->elem.s   = cell;
}

int main(void)
{
  Hproc_handle   ph = NULL;
  HProcInstance* proc;
  HProcContext*  ctx;
  HProcParam*    in;
  HProcParam*    out;
  static char*   cell = NULL;

  /* --- a real run of operator 1110 ------------------------------------- */
  CHECK(HCreateHProc(1110, &ph) == H_MSG_OK);
  proc = (HProcInstance*)ph;
  ctx  = proc->ctx;
  CHECK(ctx != NULL);

  in = in_slot(ctx, 0);
  bind_string(in, &cell, "threshold");

  out = out_slot(ctx, 0);
  CHECK(CCallHProc(ph) == H_MSG_OK);
  CHECK(out->type == HPROC_PARAM_TYPE_STRING);
  CHECK(out->num >= 1);
  CHECK(out->capacity == out->num);
  CHECK(out->num <= 2312);
  {
    int   i;
    int   found = 0;
    for (i = 0; i < (int)out->num; i++)
    {
      CHECK(out->elem.s[i] != NULL);
      if (strstr(out->elem.s[i], "threshold") != NULL)
        found = 1;
    }
    CHECK(found == 1);
  }
  /* the operator hands the slot an owning block (every element pointer is
     released by the tuple layer when the call context is dropped), so the
     test leaves it to that path instead of freeing elem.s here */

  /* --- every name is produced for the empty pattern -------------------- */
  bind_string(in, &cell, "");
  out->num = 0;
  out->type = 0;
  CHECK(CCallHProc(ph) == H_MSG_OK);
  CHECK(out->num == HGVGet_NumOp());
  /* the operator hands the slot an owning block (every element pointer is
     released by the tuple layer when the call context is dropped), so the
     test leaves it to that path instead of freeing elem.s here */

  CHECK(HDeleteHProc(ph, false, H_MSG_OK) == H_MSG_OK);

  /* --- an operator without an implementation answers via the shared stub -
   * every signature slot now points at HtsOpNotImplemented (see the 1713-op
   * crash-protection sweep), which reports 5056 at engine level; 9055 is
   * reserved for fn == NULL, which no longer occurs after the sweep. */
  ph = NULL;
  CHECK(HCreateHProc(0, &ph) == H_MSG_OK);
  CHECK(CCallHProc(ph) == 5056);
  CHECK(HDeleteHProc(ph, false, H_MSG_OK) == H_MSG_OK);

  CHECK(CCallHProc(NULL) == H_MSG_FAIL);

  if (failures == 0)
  {
    printf("opdispatch: OK\n");
    return 0;
  }
  printf("opdispatch: %d failure(s)\n", failures);
  return 1;
}