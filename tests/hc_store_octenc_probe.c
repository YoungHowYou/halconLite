/*****************************************************************************
 * hc_store_octenc_probe.c -- differential probe for the HcStoreOCTEnc path
 *
 * The shipped hdevenginecpp writes an operator's control outputs back through
 * halconc's HcStoreOCTEnc after CCallHProc, without HcInitOCT binding (the
 * slots stay the dispatch core's default slots).  Under HalconLite's halconc
 * the FIRST control output of every operator comes back empty while the
 * remaining outputs are correct.  This probe replays that exact sequence
 * against one operator with six control outputs:
 *
 *   HcPreCall(hom_mat2d_identity)  -> CCallHProc -> HcStoreOCTEnc(0)
 *   HcPreCall(hom_mat2d_to_affine_par) -> HcStoreICT(0) -> CCallHProc
 *       -> HcStoreOCTEnc(0..5)
 *
 * Build once, run with the shipped halconc and with HalconLite's halconc in
 * front of the same shipped halcon.dll, and diff the output.
 *****************************************************************************/

#include <stdio.h>
#include <windows.h>

#include "HalconC.h"

/* halcon.dll export (include/hlib/HInstance.h). */
extern Herror CCallHProc(Hproc_handle proc_handle);

int main(void)
{
  Hproc_handle proc = NULL;
  Herror       err;
  Htuple       hm   = (Htuple)HCTUPLE_INITIALIZER;
  Htuple       out[6];
  int          i;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (getenv("PROBE_PRELOAD_ENGINE") != NULL)
    printf("preload engine -> %p\n",
           (void*)LoadLibraryA("hdevenginecpp.dll"));
  if (getenv("PROBE_PRELOAD_CONCPP") != NULL)
    printf("preload concpp -> %p\n", (void*)LoadLibraryA("halconcpp.dll"));
  for (i = 0; i < 6; i++)
    out[i] = (Htuple)HCTUPLE_INITIALIZER;

  /* opid 288 = hom_mat2d_identity ( : : : HomMat2DIdentity ) */
  err = HcPreCall(288, &proc);
  printf("pre(identity) err=%d proc=%p\n", (int)err, (void*)proc);
  err = HcCall(proc);
  printf("call(identity via HcCall) err=%d\n", (int)err);
  err = HcStoreOCTEnc(proc, 0, &hm, err);
  printf("store hm err=%d num=%lld type=%d\n", (int)err, (long long)hm.num,
         hm.num > 0 ? (int)hm.val.type : -1);
  HcPostCall(proc, H_MSG_OK);

  /* opid 263 = hom_mat2d_to_affine_par ( HomMat2D : : : Sx,Sy,Angle,Tx,Ty,.. ) */
  err = HcPreCall(263, &proc);
  printf("pre(affine) err=%d proc=%p\n", (int)err, (void*)proc);
  printf("storeict err=%d\n", (int)HcStoreICT(proc, 0, &hm));
  err = HcCall(proc);
  printf("call(affine) err=%d\n", (int)err);
  for (i = 0; i < 6; i++)
  {
    err = HcStoreOCTEnc(proc, i, &out[i], err);
    printf("out%d err=%d num=%lld", i, (int)err, (long long)out[i].num);
    if (out[i].num > 0)
    {
      if (out[i].val.type == DOUBLE_PAR)
        printf(" d=%g", out[i].val.par.d);
      else if (out[i].val.type == LONG_PAR)
        printf(" l=%lld", (long long)out[i].val.par.l);
      else
        printf(" type=%d", (int)out[i].val.type);
    }
    printf("\n");
  }
  HcPostCall(proc, H_MSG_OK);

  for (i = 0; i < 6; i++)
    F_destroy_tuple(&out[i]);
  F_destroy_tuple(&hm);
  return 0;
}
