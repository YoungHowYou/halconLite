/*****************************************************************************
 * hproc_internal.h
 *****************************************************************************
 *
 * Project:     HalconLite
 * Description: Internal layout of a HALCON operator call instance
 *              (Hproc_handle) and its per-instance context.
 *
 * Layout recovered from the shipped halcon.dll:
 *
 *   0x180837f40  instance allocation: 0x60 bytes, zeroed, [+0x58] = 0
 *   0x180837fee  context allocation : 0xb68 bytes, memset 0
 *   0x180835bb0  HGetHProc : ctx->refcount ([+0xb20]), creator = proc_index
 *                            only while refcount == 0
 *   0x18083656d  HPutHProc : ctx->refcount--, [+0x58] = 1
 *   0x1808375e9  HTSHProcIndepend writes the creator at [+0x18]
 *   0x1807750a7  DBInitRoots reads creator back as a 16 bit value
 *
 * Only the fields that are proven by those sites are named. The remaining
 * space stays as opaque placeholders so the offsets and the two object sizes
 * cannot drift.
 *
 *****************************************************************************/

#ifndef HALCONLITE_HPROC_INTERNAL_H
#define HALCONLITE_HPROC_INTERNAL_H

#include "Halcon.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HPROC_INSTANCE_SIZE 0x60
#define HPROC_CONTEXT_SIZE  0xb68
#define HPROC_CONTEXT_REFCOUNT_OFFSET 0xb20

typedef struct HProcContext
{
  unsigned char opaque[0xad0];
  unsigned char* string_next; /* +0xad0: next byte in the string tmp block */
  unsigned char* string_end;  /* +0xad8: end of the string tmp block       */
  void*           tmp_blocks; /* +0xae0: temporary blocks owned by this call */
  unsigned char   tmp_tail[0xb00 - 0xae8];
  void*           db;         /* +0xb00: DBHandle of this instance, see
                             DBStoreTuple @0x180770e59 (`[proc+0x20]` then
                             `[ctx+0xb00]`) and DBFreeObjectTuple @0x18076a9e6 */
  unsigned char between[HPROC_CONTEXT_REFCOUNT_OFFSET - 0xb08];
  int32_t       refcount; /* +0xb20: instance usage counter            */
  unsigned char tail[HPROC_CONTEXT_SIZE - HPROC_CONTEXT_REFCOUNT_OFFSET -
                     (int)sizeof(int32_t)];
} HProcContext;

/* Control parameter area of a call context.
 *
 *   0x1808382b8  lea r10,[ctx+0x108] ; mov [r10-8],r10    -> [+0x100] = &[+0x108]
 *   0x1808386d3  lea rdx,[ctx+0x668] ; mov [rdx-8],rdx    -> [+0x660] = &[+0x668]
 *   0x1808382c8  mov byte ptr [ctx+0x568], r15b
 *   0x180838658  mov [ctx+0x570], r9
 *   0x180838676  mov [ctx+0x5c0 + par*8], rbp
 *   0x1807630df  CLIStoreOCL: [ctx+0x660] -> Htuple*[] -> slot = arr[par]
 *
 * A slot is an embedded tuple object with the shipped 0x30 byte stride:
 * value@0x00, type@0x08, num@0x10, capacity@0x18, flags@0x20, elem@0x28.
 * Hctuple (the C interface type) has exactly the same layout, which is why
 * halconc can hand a slot to halcon without any conversion.
 */

/* Object parameters (Hobject) of the call.
 *
 *   0x18074fffd  CStoreInpKeyPar: ctx[par*8 + 0x000] = DBFetchObject result
 *   0x18075002f                   ctx[par*8 + 0x0a0] = its count
 *   0x180750040                   non-DB object: ctx[par*8 + 0x050] = object,
 *                                 ctx[par*8 + 0x000] = &ctx[par*8 + 0x050]
 *   0x180001580  halconc reads an output object back from ctx[par*8 + 0x570]
 *                                 after checking ctx[par*8 + 0x5c0] == 1
 *
 * Ten slots each, which matches the HALCON limit of ten object parameters.
 */
#define HPROC_CTX_IN_OBJ_DATA   0x000 /* void*   [10] resolved object data     */
#define HPROC_CTX_IN_OBJ_SLOT   0x050 /* Hobject [10] object handles           */
#define HPROC_CTX_IN_OBJ_COUNT  0x0a0 /* INT4_8  [10] element counts           */
#define HPROC_CTX_OUT_OBJ_CELL  0x610 /* Hkey    [10] output object handles    */
                                      /* HalconLite storage: the shipped code  */
                                      /* allocates per-call cells elsewhere;   */
                                      /* 0x610..0x660 is the only free run of  */
                                      /* ten pointers between the object and   */
                                      /* control parameter areas.              */
#define HPROC_CTX_OUT_OBJ_DATA  0x570 /* void*   [10] pointers to those cells  */
#define HPROC_CTX_OUT_OBJ_DEF   0x5c0 /* INT4_8  [10] 1 == object was set      */
#define HPROC_MAX_OBJ_PAR       10

#define HPROC_CTX_IN_CTRL_BASE  0x100 /* void*: points at +0x108            */
#define HPROC_CTX_IN_CTRL_PTR   0x108 /* HProcParam* [20]                   */
/* The slot bodies those pointers point at, stride 0x30. The shipped
   CLIStoreICTEnc computes them as ctx+0x1A8+par*0x30 and stores the pointer
   back into the array at ctx+0x108+par*8, which is the same pairing. */
#define HPROC_CTX_IN_CTRL_SLOT  0x1a8
#define HPROC_CTX_IN_PARAM      0x1a8 /* HProcParam  [20], 0x30 each        */
#define HPROC_CTX_IN_END        0x568 /* byte flag right behind the slots   */
#define HPROC_CTX_OUT_OBJ_PTR   0x570 /* void* [10]                         */
#define HPROC_CTX_OUT_OBJ_DEF   0x5c0 /* INT4_8 [20]: 1 == object defined   */
#define HPROC_CTX_OUT_CTRL_BASE 0x660 /* void*: points at +0x668            */
#define HPROC_CTX_OUT_CTRL_PTR  0x668 /* HProcParam* [20]                   */
#define HPROC_CTX_OUT_PARAM     0x708 /* HProcParam  [20], 0x30 each        */
#define HPROC_CTX_INIT_OC_BITS  0xac8 /* uint32: initialized output slots   */

#define HPROC_PARAM_SIZE        0x30
#define HPROC_MAX_CTRL_PAR      20
/* HalconLite marks an element block it allocated itself, so that the output
   store helpers (CLIStoreOCT) can release it again after halconc has copied the
   data out. The shipped runtime never needs this because its two DLLs share one
   heap. */
/* Bit 1 of the flags word means "the element block carries a 0x10 byte
   reference-count header", which is exactly the shipped meaning --
   HctFreeArray frees `elem - 0x10` only when this bit is set. HalconLite used
   its own 0x4 here, which halconc's F_destroy_tuple does not recognise: it then
   takes neither the element-release path nor the block-release path, so the
   result leaks. Bit 0 keeps its shipped meaning too ("the element bodies must be
   released") and is set only where that is true. */
#define HPROC_PARAM_FLAG_HTS_BLOCK 0x2
/* Set on an output slot whose handle elements hold a reference this tree
   took with HHandleCopy when publishing them.  The slot release clears the
   flag and drops exactly that reference, which is what keeps the count
   balanced: publish +1, slot release -1, caller keeps its own. */
#define HPROC_PARAM_FLAG_HTS_HANDLE_REF 0x4
#define HPROC_PARAM_TYPE_LONG   1
#define HPROC_PARAM_TYPE_DOUBLE 2
#define HPROC_PARAM_TYPE_STRING 4
#define HPROC_PARAM_TYPE_MIXED  8
#define HPROC_PARAM_TYPE_HANDLE 0x10

typedef struct HProcParam
{
  union
  {
    INT4_8 l;
    double d;
    char*  s;
    void*  p;
  } value;              /* +0x00 */
  int32_t type;         /* +0x08 */
  int32_t pad0c;        /* +0x0c */
  INT4_8  num;          /* +0x10 */
  INT4_8  capacity;     /* +0x18 */
  int32_t flags;        /* +0x20 */
  int32_t pad24;        /* +0x24 */
  union
  {
    INT4_8* l;
    double* d;
    char**  s;
    void*   p;
  } elem;               /* +0x28 */
} HProcParam;

typedef struct HProcInstance
{
  struct HProcInstance* pred;    /* +0x00 management list                    */
  struct HProcInstance* succ;    /* +0x08                                    */
  void*                 p10;     /* +0x10                                    */
  uint32_t              creator; /* +0x18 operator index that owns the call  */
  uint32_t              p1c;     /* +0x1c                                    */
  HProcContext*         ctx;     /* +0x20                                    */
  void*                 p28;     /* +0x28                                    */
  void*                 p30;     /* +0x30                                    */
  void*                 p38;     /* +0x38                                    */
  void*                 p40;     /* +0x40                                    */
  void*                 p48;     /* +0x48                                    */
  void*                 p50;     /* +0x50                                    */
  int32_t               p58;     /* +0x58 set to 1 when the call is returned */
  uint32_t              p5c;     /* +0x5c operator body result, see below     */
} HProcInstance;

/* Operator body result.
 *
 * The shipped operator bodies return their Herror in EAX and CCallHProc
 * (@0x180750c40) hands that value straight back to halconc. Every HalconLite
 * body is declared `void HtsOp*(Hproc_handle)` instead, so a body that fails
 * records the code here and CCallHProc answers it instead of H_MSG_OK. The
 * slot is HProcInstance+0x5c, which the shipped layout reserves and which
 * HalconLite never used. CCallHProc clears it before every dispatch, so a
 * body that returns normally still reports H_MSG_OK. */
#define HPROC_INSTANCE_ERROR(proc_handle)                                     \
  (((HProcInstance*)(proc_handle))->p5c)

static __inline void HProcFail(Hproc_handle proc_handle, Herror err)
{
  if (proc_handle != NULL)
    HPROC_INSTANCE_ERROR(proc_handle) = (uint32_t)err;
}

static __inline Herror HProcResult(Hproc_handle proc_handle)
{
  if (proc_handle == NULL)
    return H_MSG_FAIL;
  return (Herror)HPROC_INSTANCE_ERROR(proc_handle);
}

#if defined(__cplusplus)
static_assert(sizeof(HProcParam) == HPROC_PARAM_SIZE,
              "a control parameter slot must keep the shipped 0x30 stride");
static_assert(sizeof(HProcInstance) == HPROC_INSTANCE_SIZE,
              "Hproc_handle layout must match the shipped 0x60 bytes");
static_assert(sizeof(HProcContext) == HPROC_CONTEXT_SIZE,
              "instance context must match the shipped 0xb68 bytes");
#else
/* MSVC's traditional C mode has no _Static_assert, so the size check is a
   negative array bound: it fails to compile if a size ever drifts. */
typedef char HtsSizeCheckParam
    [(sizeof(HProcParam) == HPROC_PARAM_SIZE) ? 1 : -1];
typedef char HtsSizeCheckInstance
    [(sizeof(HProcInstance) == HPROC_INSTANCE_SIZE) ? 1 : -1];
typedef char HtsSizeCheckContext
    [(sizeof(HProcContext) == HPROC_CONTEXT_SIZE) ? 1 : -1];
#endif

#ifdef __cplusplus
}
#endif

#endif /* HALCONLITE_HPROC_INTERNAL_H */