/*****************************************************************************
 * op_signatures.h -- HDevelop argument table
 *****************************************************************************
 *
 * Every operator the shipped runtime knows, with the kind of each HDevelop
 * argument in call order. Generated data lives in op_signatures.c.
 *
 * The table is the parameter binding contract of the script engine: argument i
 * of a call maps to argument i of the T_ prototype, which decides whether the
 * value is an input object, an output object, an input control parameter or an
 * output control parameter.
 *
 *****************************************************************************/

#ifndef HENGINE_OP_SIGNATURES_H
#define HENGINE_OP_SIGNATURES_H

#include "Halcon.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct HOpSig
{
  char const* name;      /* operator name as HDevelop writes it          */
  int32_t     opid;      /* operator id used by HcPreCall                */
  int32_t     argc;      /* number of HDevelop arguments                 */
  char const* kinds;     /* one character per argument, see above        */
} HOpSig;

extern HOpSig const* g_op_signatures;
extern int           g_op_signatures_count;

/* Append one package operator; the name and kinds pointers are stored
   verbatim (package lifetime). Returns the table index or -1. */
HLibExport int HtsOpSigAppend(char const* name, int opid, char const* kinds);

/* Rebuild the lookup index after appends. */
HLibExport void HtsOpSigRebuild(void);

/* Lookup by name; NULL when the operator is unknown. */
HLibExport HOpSig const* HOpSigFind(char const* name);

/* Lookup by operator id; NULL when out of range. */
HLibExport HOpSig const* HOpSigById(int32_t opid);

#ifdef __cplusplus
}
#endif

#endif /* HENGINE_OP_SIGNATURES_H */