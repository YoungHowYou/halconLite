/*****************************************************************************
 * operator_names.h -- access to the generated operator parameter name table
 *****************************************************************************
 *
 * The four parameter name lists of an operator are not part of the type table
 * in operator_info.c; they live in the shipped help database and are dumped by
 * tools/gen_operator_names.py.
 *
 *****************************************************************************/

#ifndef HALCONLITE_OPERATOR_NAMES_H
#define HALCONLITE_OPERATOR_NAMES_H

#include "Halcon.h"

#ifdef __cplusplus
extern "C" {
#endif

/* NUL separated fields of one operator: name, in_obj, out_obj, in_ctrl,
   out_ctrl.  NULL when the operator is unknown.  The pointer stays valid for
   the lifetime of the process; it points into the static table. */
char const* HtsOpParamNames(char const* name);

extern int const g_operator_param_names_count;

#ifdef __cplusplus
}
#endif

#endif /* HALCONLITE_OPERATOR_NAMES_H */
