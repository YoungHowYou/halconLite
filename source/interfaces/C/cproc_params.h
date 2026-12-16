/*****************************************************************************
 * cproc_params.h
 *****************************************************************************
 *
 * Project:     HalconLite
 * Description: Layout of the operator call parameter area inside a HALCON
 *              call context (Hproc_handle -> [+0x20]).
 *
 * Recovered from the shipped halconc.dll:
 *
 *   HcStoreICL  @0x180001340   slot = ctx + 0x1a8 + par*0x30
 *                              ctx->[0x108 + par*8] = slot
 *                              slot->type = 1  (INT_PAR),   num = 1
 *   HcStoreICD  @0x1800013c0   same with type 2 (DOUBLE_PAR)
 *   HcStoreICS  @0x180001440   same with type 4 (STRING_PAR)
 *   HcStoreICT  @0x180001500   ctx->[0x108 + par*8] = caller tuple (no copy)
 *   HcInitOC*   @0x180001800   slot = ctx + 0x708 + par*0x30
 *                              ctx->[0x668 + par*8] = slot
 *                              type = num = capacity = flags = 0
 *                              ctx->[0xac8] |= 1 << par
 *   HcInitOCT   @0x180001780   ctx->[0x668 + par*8] = caller tuple
 *   HcGetICL    @0x180001580   reads ctx->[0x570 + par*8] and requires
 *                              ctx->[0x5c0 + par*8] == 1  -- these two blocks
 *                              hold the **output objects** (Hobject) of the
 *                              call, not control parameters (T_threshold
 *                              @0x180037f7b uses it to return Region)
 *
 * The stride 0x30 is exactly sizeof(Hctuple) and the field offsets written by
 * the shipped code (type@0x08, num@0x10, capacity@0x18, flags@0x20, elem@0x28)
 * match Hctuple, so a parameter slot *is* an embedded Hctuple scalar.
 *
 *****************************************************************************/

#ifndef HALCONLITE_CPROC_PARAMS_H
#define HALCONLITE_CPROC_PARAMS_H

#include "Halcon.h"
#include "HalconCDefs.h"

#include "hproc_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HPROC_CTX_IN_CTRL_PTR   0x108 /* Hctuple* [20] input parameters   */
#define HPROC_CTX_IN_PARAM      0x1a8 /* Hctuple  [20] input slots        */
#define HPROC_CTX_OUT_OBJ_PTR   0x570 /* INT4_8* [20] output objects      */
#define HPROC_CTX_OUT_OBJ_DEF   0x5c0 /* INT4_8  [20] 1 == object defined */
#define HPROC_CTX_OUT_CTRL_PTR  0x668 /* Hctuple* [20] output parameters  */
#define HPROC_CTX_OUT_PARAM     0x708 /* Hctuple  [20] output slots       */
#define HPROC_CTX_INIT_OC_BITS  0xac8 /* uint32: one bit per initialized
                                         output slot (HcInitOC*)          */

#define HPROC_PARAM_SLOT_SIZE   0x30 /* == sizeof(Hctuple)               */
#define HPROC_MAX_CTRL_PAR      20

/* Number of embedded parameter slots that fit before the next block. */
#define HPROC_IN_PARAM_SLOTS                                                    ((HPROC_CTX_OUT_OBJ_PTR - HPROC_CTX_IN_PARAM) / HPROC_PARAM_SLOT_SIZE)
#define HPROC_OUT_PARAM_SLOTS                                                   ((HPROC_CTX_INIT_OC_BITS - HPROC_CTX_OUT_PARAM) / HPROC_PARAM_SLOT_SIZE)

/* Build the empty scalar state the shipped stores produce for one slot. */
void HctProcSlotInit(Hctuple* slot, int type);

/* Parameter area of a call context. */
static __inline Hctuple* HProcInParamSlot(HProcContext* ctx, int par)
{
  return (Hctuple*)(void*)((unsigned char*)ctx + HPROC_CTX_IN_PARAM +
                           (size_t)par * HPROC_PARAM_SLOT_SIZE);
}

static __inline Hctuple* HProcOutParamSlot(HProcContext* ctx, int par)
{
  return (Hctuple*)(void*)((unsigned char*)ctx + HPROC_CTX_OUT_PARAM +
                           (size_t)par * HPROC_PARAM_SLOT_SIZE);
}

static __inline Hctuple** HProcInCtrlPtrs(HProcContext* ctx)
{
  return (Hctuple**)(void*)((unsigned char*)ctx + HPROC_CTX_IN_CTRL_PTR);
}

static __inline Hctuple** HProcOutCtrlPtrs(HProcContext* ctx)
{
  return (Hctuple**)(void*)((unsigned char*)ctx + HPROC_CTX_OUT_CTRL_PTR);
}

static __inline uint32_t* HProcInitOcBits(HProcContext* ctx)
{
  return (uint32_t*)(void*)((unsigned char*)ctx + HPROC_CTX_INIT_OC_BITS);
}

#ifdef __cplusplus
}
#endif

#endif /* HALCONLITE_CPROC_PARAMS_H */
