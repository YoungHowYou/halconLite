/*****************************************************************************
 * operator_table.h
 *****************************************************************************
 *
 * Project:     HalconLite
 * Description: Internal access to the operator name table.
 *
 * The table itself (operator_table.c) is generated from baseline/operators.txt,
 * which was dumped from the shipped runtime. Ids are indices into that table
 * and follow the shipped order, so name -> id resolution matches the original
 * linear walk of HFindProcNumber (@0x182e56a40).
 *
 *****************************************************************************/

#ifndef HALCONLITE_OPERATOR_TABLE_H
#define HALCONLITE_OPERATOR_TABLE_H

#include "Halcon.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Name of an operator id, or NULL when the id is out of range. */
char const* HOpName(int opid);

/* Id of an operator name, or -1 when the name is unknown. */
int HOpIdByName(char const* name);

#ifdef __cplusplus
}
#endif

#endif /* HALCONLITE_OPERATOR_TABLE_H */