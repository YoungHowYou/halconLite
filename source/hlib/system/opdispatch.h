/*****************************************************************************
 * opdispatch.h -- registration of operator bodies
 *****************************************************************************/

#ifndef HALCONLITE_OPDISPATCH_H
#define HALCONLITE_OPDISPATCH_H

#include "Halcon.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Register one operator body for an operator id. Bodies are called with the
   call instance and read/write the parameter slots themselves. */
void HtsRegisterOperator(int opid, void (*fn)(Hproc_handle));

#ifdef __cplusplus
}
#endif

#endif /* HALCONLITE_OPDISPATCH_H */