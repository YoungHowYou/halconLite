/* roundtrip.c -- one operator call across the DLL boundary.
 *
 * halconc binds the input parameters (HcStoreICL), halcon reads the same slots
 * through its own HProcParam view, and the result comes back through the
 * trampolines HcStoreOCL/HcStoreOCD/HcStoreOCS. This is the test that would
 * catch the two sides disagreeing about the context layout.
 */

#define _CRT_SECURE_NO_WARNINGS

#include <stdio.h>
#include <string.h>

#include "HalconC.h"

#include "cproc_params.h"   /* halconc view: Hctuple parameters */
#include "hproc_internal.h" /* halcon  view: HProcParam parameters */

/* Both views must describe the very same 0x30 byte block. */
typedef char roundtrip_size_check
    [(sizeof(Hctuple) == sizeof(HProcParam)) ? 1 : -1];
typedef char roundtrip_stride_check
    [(sizeof(HProcParam) == HPROC_PARAM_SIZE) ? 1 : -1];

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
  Hproc_handle   ph = NULL;
  HProcInstance* proc;
  HProcContext*  ctx;
  HProcParam*    in0;
  HProcParam*    out0;
  HProcParam**   outArr;
  static INT4_8  v1 = 11;
  static double  v2 = 22.0;
  static char    str[] = "col";
  static char*   strPtr = str;
  Hlong          lout = 0;
  double         dout = 0.0;
  char           sout[32];

  CHECK(HcPreCall(1110, &ph) == H_MSG_OK);
  proc = (HProcInstance*)ph;
  ctx  = proc->ctx;
  CHECK(ctx != NULL);

  /* halconc writes slot 0, halcon must see it at its own offset */
  CHECK(HcStoreICL(ph, 0, 42) == H_MSG_OK);
  in0 = (HProcParam*)(void*)((unsigned char*)ctx + HPROC_CTX_IN_PARAM);
  CHECK(in0->type == HPROC_PARAM_TYPE_LONG);
  CHECK(in0->num == 1);
  CHECK(in0->capacity == 0);
  CHECK(in0->elem.l != NULL && in0->elem.l[0] == 42);

  CHECK(HcStoreICS(ph, 1, "col") == H_MSG_OK);
  {
    HProcParam* in1 = (HProcParam*)(void*)((unsigned char*)in0 +
                                           HPROC_PARAM_SIZE);
    CHECK(in1->type == HPROC_PARAM_TYPE_STRING);
    CHECK(strcmp(in1->elem.s[0], "col") == 0);
  }

  /* an operator would fill the output slots; emulate one here */
  outArr = (HProcParam**)*(void**)(void*)((unsigned char*)ctx +
                                          HPROC_CTX_OUT_CTRL_BASE);
  out0 = (HProcParam*)(void*)((unsigned char*)ctx + HPROC_CTX_OUT_PARAM);
  outArr[0] = out0;
  out0->type = HPROC_PARAM_TYPE_LONG;
  out0->num  = 1;
  out0->elem.l = &v1;
  outArr[1] = (HProcParam*)(void*)((unsigned char*)out0 + HPROC_PARAM_SIZE);
  outArr[1]->type = HPROC_PARAM_TYPE_DOUBLE;
  outArr[1]->num  = 1;
  outArr[1]->elem.d = &v2;
  outArr[2] = (HProcParam*)(void*)((unsigned char*)outArr[1] + HPROC_PARAM_SIZE);
  outArr[2]->type = HPROC_PARAM_TYPE_STRING;
  outArr[2]->num  = 1;
  outArr[2]->elem.s = &strPtr;

  /* ... and halconc reads them back through the trampolines */
  CHECK(HcStoreOCL(ph, 0, &lout, H_MSG_OK) == H_MSG_OK);
  CHECK(lout == 11);
  CHECK(HcStoreOCD(ph, 1, &dout, H_MSG_OK) == H_MSG_OK);
  CHECK(dout == 22.0);
  sout[0] = '\0';
  CHECK(HcStoreOCS(ph, 2, sout, H_MSG_OK) == H_MSG_OK);
  CHECK(strcmp(sout, "col") == 0);

  CHECK(HcPostCall(ph, H_MSG_OK) == H_MSG_OK);

  if (failures == 0)
  {
    printf("roundtrip: OK\n");
    return 0;
  }
  printf("roundtrip: %d failure(s)\n", failures);
  return 1;
}