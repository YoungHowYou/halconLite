/* clibind.c test -- parameter binding into the call context (halconc.dll)
 *
 * The parameter area is an array of embedded Hctuple scalars; these checks pin
 * the offsets and the five fields the shipped stores write, so a layout drift
 * (cpdefs / HBase.h change) fails here instead of at runtime.
 */

#include <stdio.h>
#include <string.h>

#include "HalconC.h"

#include "cproc_params.h"

#if HPROC_IN_PARAM_SLOTS < 20
#error "the input parameter area must hold at least 20 slots"
#endif
#if HPROC_OUT_PARAM_SLOTS < 20
#error "the output parameter area must hold at least 20 slots"
#endif

/* A parameter slot *is* an Hctuple, so the stride has to match exactly. */
typedef char clibind_slot_size_check
    [(sizeof(Hctuple) == HPROC_PARAM_SLOT_SIZE) ? 1 : -1];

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

int main(void)
{
  Hproc_handle    ph = NULL;
  HProcInstance*  proc;
  HProcContext*   ctx;
  Hctuple         ext = HCTUPLE_INITIALIZER;


  CHECK(HcPreCall(1110, &ph) == H_MSG_OK);
  CHECK(ph != NULL);
  proc = (HProcInstance*)ph;
  ctx  = proc->ctx;
  CHECK(ctx != NULL);

  /* --- integer input ---------------------------------------------------- */
  CHECK(HcStoreICL(ph, 3, 42) == H_MSG_OK);
  {
    Hctuple* slot = HProcInParamSlot(ctx, 3);
    CHECK(HProcInCtrlPtrs(ctx)[3] == slot);
    CHECK(slot->val.type == INT_PAR);
    CHECK(slot->val.par.l == 42);
    CHECK(slot->num == 1);
    CHECK(slot->capacity == 0);
    CHECK(slot->flags == 0);
    CHECK(slot->elem.cpar == &slot->val);
  }

  /* --- double input ----------------------------------------------------- */
  CHECK(HcStoreICD(ph, 4, 2.5) == H_MSG_OK);
  {
    Hctuple* slot = HProcInParamSlot(ctx, 4);
    CHECK(HProcInCtrlPtrs(ctx)[4] == slot);
    CHECK(slot->val.type == DOUBLE_PAR);
    CHECK(slot->val.par.d == 2.5);
  }

  /* --- string input, including the NULL -> "" default ------------------- */
  CHECK(HcStoreICS(ph, 5, "row") == H_MSG_OK);
  {
    Hctuple* slot = HProcInParamSlot(ctx, 5);
    CHECK(slot->val.type == STRING_PAR);
    CHECK(strcmp(slot->val.par.s, "row") == 0);
  }
  CHECK(HcStoreICS(ph, 6, NULL) == H_MSG_OK);
  {
    Hctuple* slot = HProcInParamSlot(ctx, 6);
    CHECK(slot->val.type == STRING_PAR);
    CHECK(slot->val.par.s != NULL && slot->val.par.s[0] == '\0');
  }

  /* --- tuple input is bound by reference, not copied -------------------- */
  ext.val.par.l = 7;
  ext.val.type  = INT_PAR;
  ext.num       = 1;
  CHECK(HcStoreICT(ph, 7, &ext) == H_MSG_OK);
  CHECK(HProcInCtrlPtrs(ctx)[7] == &ext);
  CHECK(ext.elem.cpar == &ext.val);

  /* --- output slots ----------------------------------------------------- */
  *HProcInitOcBits(ctx) = 0;
  HcInitOCL(ph, 2);
  {
    Hctuple* slot = HProcOutParamSlot(ctx, 2);
    CHECK(HProcOutCtrlPtrs(ctx)[2] == slot);
    CHECK(slot->val.type == UNDEF_PAR);
    CHECK(slot->num == 0);
    CHECK(slot->capacity == 0);
    CHECK(slot->elem.cpar == &slot->val);
    CHECK((*HProcInitOcBits(ctx) & 4u) != 0);
  }

  /* HcInitOCT binds the caller tuple as the output slot */
  {
    Hctuple out = HCTUPLE_INITIALIZER;
    HcInitOCT(ph, 3, &out);
    CHECK(HProcOutCtrlPtrs(ctx)[3] == &out);
    CHECK(out.val.type == UNDEF_PAR);
    CHECK((*HProcInitOcBits(ctx) & 8u) != 0);
  }

  CHECK(HcPostCall(ph, H_MSG_OK) == H_MSG_OK);

  if (failures == 0)
  {
    printf("clibind: OK\n");
    return 0;
  }
  printf("clibind: %d failure(s)\n", failures);
  return 1;
}