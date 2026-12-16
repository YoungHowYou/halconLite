/*****************************************************************************
 * imgpro.c -- C wrappers of the image file operators
 *****************************************************************************
 *
 * Recovered from halconc.dll:
 *
 *   T_read_image @0x18008d980  HcPreCall(1652) -> HcStoreICTEnc(0,FileName) ->
 *                              CCallHProc -> HcStoreOO(1,Image,err) ->
 *                              HcPostCall
 *
 * The output goes through HcStoreOO, not an OCT call: read_image returns an
 * object, and the shipped body reads object slot 1.  Note that both the ict
 * store and the call are skipped once an earlier step failed, but HcStoreOO and
 * HcPostCall always run, which is what keeps the process context refcount
 * balanced on the error path.
 *
 *****************************************************************************/

#include "HalconC.h"

/* the dispatch entry lives in halcon.dll and is not part of HalconC.h */
extern Herror CCallHProc(Hproc_handle proc_handle);

Herror T_read_image(Hobject* Image, const Htuple FileName)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(1652, &proc);
  if (err == H_MSG_OK)
  {
    err = HcStoreICTEnc(proc, 0, &FileName);
    if (err == H_MSG_OK)
      err = CCallHProc(proc);
  }
  err = HcStoreOO(proc, 1, Image, err);
  HcPostCall(proc, err);
  return err;
}