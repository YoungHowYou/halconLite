/*****************************************************************************
 * tuple_op.h
 *****************************************************************************
 *
 * Project:     HalconLite
 * Description: Element access for the tuple_* operators.
 *
 * A control parameter slot (HProcParam) and a Hctuple have the same 0x30 byte
 * layout, so the tuple operators read and write the slots directly:
 *
 *   type == LONG_PAR(1)   scalar / homogeneous long array, elem.l
 *   type == DOUBLE_PAR(2) scalar / homogeneous double array, elem.d
 *   type == STRING_PAR(4) scalar / homogeneous string array, elem.s
 *   type == MIXED_PAR(8)  per element Hcpar array, elem.cpar
 *
 *****************************************************************************/

#ifndef HALCONLITE_TUPLE_OP_H
#define HALCONLITE_TUPLE_OP_H

#include "Halcon.h"
#include "hlib/DBNew.h"

#include "hproc_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Input control parameter slot of a call (0-based). */
HLibExport HProcParam* HtsInCtrl(Hproc_handle proc_handle, int par);

/* Output control parameter slot of a call (0-based). */
HProcParam* HtsOutCtrl(Hproc_handle proc_handle, int par);

/* Element access. Strings return NULL for non string elements. */
HLibExport double      HtsElemDouble(HProcParam const* t, INT4_8 i);
HLibExport INT4_8      HtsElemLong(HProcParam const* t, INT4_8 i);
HLibExport char const* HtsElemString(HProcParam const* t, INT4_8 i);

/* True when element i exists and is a string. */
HLibExport bool HtsElemIsString(HProcParam const* t, INT4_8 i);

/* Element type: 1 integer, 2 real, 4 string (0 when i is out of range).
   Mixed tuples report each element's own type. */
int HtsElemType(HProcParam const* t, INT4_8 i);

/* Publish results. With num == 1 the scalar form is used (val carries the
   value), otherwise an element block is allocated and tagged so CLIStoreOCT
   releases it. */
HLibExport Herror HtsOutLongs(Hproc_handle proc_handle, int par, INT4_8 const* values,
                   INT4_8 num);
HLibExport Herror HtsOutDoubles(Hproc_handle proc_handle, int par, double const* values,
                     INT4_8 num);
HLibExport Herror HtsOutStrings(Hproc_handle proc_handle, int par,
                     char const* const* values, INT4_8 num);

/* The same, into a slot the caller resolved itself (see HtsOutCtrl).  The
   slot owns everything it is given, so the values are copied. */
Herror HtsOutStringsSlot(HProcParam* slot, char const* const* values,
                         INT4_8 num);

/* Publish numeric results; with num == 1 and prefer_long the long form is used. */
Herror HtsOutNumbers(Hproc_handle proc_handle, int par, double const* values,
                     INT4_8 num, bool prefer_long);

/* Publish handle elements (HANDLE_PAR, type 16). */
Herror HtsOutHandles(Hproc_handle proc_handle, int par, void* const* values,
                     INT4_8 num);
Herror HtsOutOwnedHandles(Hproc_handle proc_handle, int par,
                          void* const* values, INT4_8 num);

/* One element of a heterogeneous result. */
typedef struct
{
  int         kind; /* 0 long, 1 double, 2 string, 3 handle */
  INT4_8      l;
  double      d;
  char const* s;
  void*       h;
} HtsOutElem;

/* Publish a heterogeneous result the way the dict operators do: a single
   element keeps its own type, several elements become a MIXED tuple. */
Herror HtsOutMixedTuple(Hproc_handle proc_handle, int par,
                        HtsOutElem const* elems, INT4_8 num);

/* Read a whole input slot as element views (long / double / string / handle).
 * The result is a newly allocated array the caller frees with free(); the
 * string pointers alias the slot, so nothing is copied. Returns NULL when the
 * slot is empty or out of memory -- check *num to tell those apart. */
HtsOutElem* HtsInElems(HProcParam const* slot, INT4_8* num);
HtsOutElem* HtsInElemsPar(Hproc_handle proc_handle, int par, INT4_8* num);

#ifdef __cplusplus
}
#endif

#endif /* HALCONLITE_TUPLE_OP_H */