/*****************************************************************************
 * operator_cname.h -- access to the generated implementation name table
 *****************************************************************************/

#ifndef HALCONLITE_OPERATOR_CNAME_H
#define HALCONLITE_OPERATOR_CNAME_H

#include "Halcon.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct HOpCNameSpec
{
  char const* cname;       /* C function implementing the operator   */
  char const* kind;        /* operator kind, e.g. "system"          */
  int32_t     num_in_obj;
  int32_t     num_out_obj;
  int32_t     num_in_ctrl;
  int32_t     num_out_ctrl;
} HOpCNameSpec;

extern HOpCNameSpec const g_operator_cnames[];
extern int const          g_operator_cnames_count;

#ifdef __cplusplus
}
#endif

#endif /* HALCONLITE_OPERATOR_CNAME_H */
