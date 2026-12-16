/*****************************************************************************
 * operator_info.h -- access to the generated operator type table
 *****************************************************************************/

#ifndef HALCONLITE_OPERATOR_INFO_H
#define HALCONLITE_OPERATOR_INFO_H

#include "Halcon.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct HOpTypeSpec
{
  char const* in_ctrl_types;  /* '|' separated type names of the inputs  */
  char const* out_ctrl_types; /* '|' separated type names of the outputs */
} HOpTypeSpec;

extern HOpTypeSpec const g_operator_types[];
extern int const          g_operator_types_count;

#ifdef __cplusplus
}
#endif

#endif /* HALCONLITE_OPERATOR_INFO_H */
