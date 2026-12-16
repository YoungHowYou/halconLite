/*****************************************************************************
 * operator_docs.h -- access to the generated operator documentation table
 *****************************************************************************
 *
 * get_operator_info answers a handful of documentation strings that live in the
 * shipped help database; tools/gen_operator_docs.py dumps them.
 *
 *****************************************************************************/

#ifndef HALCONLITE_OPERATOR_DOCS_H
#define HALCONLITE_OPERATOR_DOCS_H

#include "Halcon.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Seven NUL separated fields of one operator: name, module, parallelization,
   parallel_method, short, see_also, attention.  NULL when the operator is
   unknown.  A list field keeps its elements separated by 0x01 and 0x02 marks a
   line break inside one element. */
char const* HtsOpDocInfo(char const* name);

extern int const g_operator_docs_count;

#ifdef __cplusplus
}
#endif

#endif /* HALCONLITE_OPERATOR_DOCS_H */
