/*****************************************************************************
 * operator_params.h -- access to the generated parameter information table
 *****************************************************************************
 *
 * sem_type and type_list of every parameter, dumped from the shipped runtime by
 * tools/gen_operator_params.py.  get_param_info answers them.
 *
 *****************************************************************************/

#ifndef HALCONLITE_OPERATOR_PARAMS_H
#define HALCONLITE_OPERATOR_PARAMS_H

#include "Halcon.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The record list of one operator, or NULL when it is unknown.  Records are
   NUL separated triples (param, sem_type, type_list) after the name. */
char const* HtsOpParamTable(char const* name);

/* One parameter by name: returns sem_type and stores the '|' separated
   type_list, or NULL when the parameter does not exist. */
char const* HtsOpParamInfo(char const* entry, char const* param,
                           char const** type_list);

extern int const g_operator_params_count;

#ifdef __cplusplus
}
#endif

#endif /* HALCONLITE_OPERATOR_PARAMS_H */
