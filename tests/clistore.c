/* clistore.c test -- output control parameter retrieval (halcon.dll)
 *
 * The halconc side (HcStoreOCL/OCD/OCS) only trampolines into these three
 * functions, so this pins the whole contract: the base pointer at ctx+0x660,
 * the 0x30 stride of the slots, the conversion rules and the error codes.
 */

#define _CRT_SECURE_NO_WARNINGS

#include <stdio.h>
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

int main(void)
{
  Hproc_handle   ph = NULL;
  HProcInstance* proc;
  HProcContext*  ctx;
  HProcParam**   outArr;
  HProcParam*    slot0;
  HProcParam*    slot1;
  static INT4_8  v42 = 42;
  static double  v25  = 2.5;
  static char    text[] = "area";
  static char*   textPtr = text;
  Hlong          lout;
  double         dout;
  char           sout[64];
  uint32_t*      bits;

  CHECK(HCreateHProc(0, &ph) == H_MSG_OK);
  CHECK(ph != NULL);
  proc = (HProcInstance*)ph;
  ctx  = proc->ctx;
  CHECK(ctx != NULL);

  /* the base pointer installed at creation resolves to the pointer array */
  outArr = (HProcParam**)*(void**)(void*)((unsigned char*)ctx +
                                          HPROC_CTX_OUT_CTRL_BASE);
  CHECK(outArr == (HProcParam**)(void*)((unsigned char*)ctx +
                                        HPROC_CTX_OUT_CTRL_PTR));
  bits = (uint32_t*)(void*)((unsigned char*)ctx + HPROC_CTX_INIT_OC_BITS);

  slot0 = (HProcParam*)(void*)((unsigned char*)ctx + HPROC_CTX_OUT_PARAM);
  slot1 = (HProcParam*)(void*)((unsigned char*)slot0 + HPROC_PARAM_SIZE);
  CHECK((unsigned char*)slot1 - (unsigned char*)ctx ==
        HPROC_CTX_OUT_PARAM + HPROC_PARAM_SIZE);

  /* --- LONG slot -------------------------------------------------------- */
  slot0->type = HPROC_PARAM_TYPE_LONG;
  slot0->num  = 1;
  slot0->elem.l = &v42;
  outArr[0] = slot0;
  *bits = 1u;
  lout = 0;
  CHECK(CLIStoreOCL(ph, 0, &lout, H_MSG_OK) == H_MSG_OK);
  CHECK(lout == 42);

  /* --- DOUBLE slot read as long (cvttsd2si) and as double --------------- */
  slot1->type = HPROC_PARAM_TYPE_DOUBLE;
  slot1->num  = 1;
  slot1->elem.d = &v25;
  outArr[1] = slot1;
  lout = 0;
  CHECK(CLIStoreOCL(ph, 1, &lout, H_MSG_OK) == H_MSG_OK);
  CHECK(lout == 2);
  dout = 0.0;
  CHECK(CLIStoreOCD(ph, 1, &dout, H_MSG_OK) == H_MSG_OK);
  CHECK(dout == 2.5);
  dout = 0.0;
  CHECK(CLIStoreOCD(ph, 0, &dout, H_MSG_OK) == H_MSG_OK);
  CHECK(dout == 42.0);

  /* --- a string slot cannot be read as a number ------------------------- */
  slot1->type = HPROC_PARAM_TYPE_STRING;
  slot1->elem.s = &textPtr;
  lout = 0;
  CHECK(CLIStoreOCL(ph, 1, &lout, H_MSG_OK) == 7002);
  dout = 0.0;
  CHECK(CLIStoreOCD(ph, 1, &dout, H_MSG_OK) == 7002);

  /* --- string retrieval copies and then clears the slot ----------------- */
  *bits = 0x3u;
  sout[0] = '\0';
  CHECK(CLIStoreOCS(ph, 1, sout, H_MSG_OK) == H_MSG_OK);
  CHECK(strcmp(sout, "area") == 0);
  CHECK(slot1->type == 0 && slot1->num == 0 && slot1->elem.p == NULL);
  CHECK((*bits & 2u) == 0);
  CHECK((*bits & 1u) != 0);

  /* --- an operator error is passed through, output set to -1 / empty ---- */
  lout = 7;
  CHECK(CLIStoreOCL(ph, 0, &lout, H_MSG_FAIL) == H_MSG_FAIL);
  CHECK(lout == -1);
  dout = 7.0;
  CHECK(CLIStoreOCD(ph, 0, &dout, H_MSG_FAIL) == H_MSG_FAIL);
  CHECK(dout == -1.0);
  strcpy(sout, "keep");
  CHECK(CLIStoreOCS(ph, 0, sout, H_MSG_FAIL) == H_MSG_FAIL);
  CHECK(sout[0] == '\0');

  /* --- a missing or non scalar slot reports 7001 ------------------------ */
  outArr[2] = NULL;
  lout = 0;
  CHECK(CLIStoreOCL(ph, 2, &lout, H_MSG_OK) == 7001);
  CHECK(lout == -1);
  slot0->num = 2;
  CHECK(CLIStoreOCD(ph, 0, &dout, H_MSG_OK) == 7001);
  CHECK(dout == -1.0);

  /* --- CLIStoreOCT only drops the initialized bit (no copy happens) ----- */
  {
    HProcParam ext;
    unsigned char* extRaw = (unsigned char*)&ext;
    memset(&ext, 0, sizeof ext);
    ext.type = HPROC_PARAM_TYPE_LONG;
    ext.num  = 1;
    *bits = 0x5u;
    CHECK(CLIStoreOCT(ph, 0, extRaw, H_MSG_OK) == H_MSG_OK);
    CHECK((*bits & 1u) == 0);
    CHECK((*bits & 4u) != 0);
    CHECK(ext.type == HPROC_PARAM_TYPE_LONG && ext.num == 1);
    /* an error or a NULL tuple is handed back untouched, bit included */
    *bits = 0x1u;
    CHECK(CLIStoreOCT(ph, 0, extRaw, H_MSG_FAIL) == H_MSG_FAIL);
    CHECK((*bits & 1u) != 0);
    CHECK(CLIStoreOCT(ph, 0, NULL, H_MSG_OK) == H_MSG_OK);
    CHECK((*bits & 1u) != 0);
    CHECK(CLIStoreOCTEnc(ph, 0, extRaw, H_MSG_OK, true) == H_MSG_OK);
    CHECK((*bits & 1u) == 0);
  }

  /* --- NULL output variable still returns the incoming error ------------ */
  CHECK(CLIStoreOCL(ph, 0, NULL, H_MSG_OK) == H_MSG_OK);
  CHECK(CLIStoreOCS(ph, 0, NULL, H_MSG_FAIL) == H_MSG_FAIL);

  CHECK(HDeleteHProc(ph, false, H_MSG_OK) == H_MSG_OK);

  if (failures == 0)
  {
    printf("clistore: OK\n");
    return 0;
  }
  printf("clistore: %d failure(s)\n", failures);
  return 1;
}