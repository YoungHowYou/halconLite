/*****************************************************************************
 * ctuple_internal.h
 *****************************************************************************
 *
 * Project:     HalconLite
 * Description: Internal helpers for the Htuple C layer (HalconC).
 *
 * Reconstructed from the shipped halconc.dll (see baseline/evidence/
 * halconc-tuple.json). Hctuple itself is a published type, so its layout is
 * fixed by include/HBase.h. The state model below mirrors the shipped
 * implementation:
 *
 *   capacity == 0  ->  scalar fast path, the single element lives in `val`
 *   capacity  > 0  ->  element array behind `elem`, `val.type` describes it
 *                      (a concrete type for homogeneous arrays, MIXED_PAR for
 *                      per-element typed arrays)
 *   elem always points at `val` when capacity == 0 (self reference)
 *
 *****************************************************************************/

#ifndef HALCONLITE_CTUPLE_INTERNAL_H
#define HALCONLITE_CTUPLE_INTERNAL_H

#include "Halcon.h"
#include "HalconCDefs.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Hctuple.flags bits */
#define HCT_TUP_OWNED  0x1 /* tuple owns heap strings / the element block   */
#define HCT_TUP_SHARED 0x2 /* element block carries a reference count       */

/* Shared immutable empty string used for strings that were never assigned. */
extern char const HctTupEmptyString_[1];

/* Reinitialize to the empty state (does not free: use HctTupFree first). */
void HctTupInit(Htuple* t);

/* Create len elements of the given type (UNDEF_PAR/MIXED_PAR -> per-element). */
Herror HctTupCreate(Htuple* t, Hlong len, int type);

/* Grow/shrink in place, keeping existing elements. */
Herror HctTupResize(Htuple* t, Hlong len);

/* Release owned memory and reset to the empty state. */
void HctTupFree(Htuple* t);

/* Deep copy that shares homogeneous element blocks through a refcount. */
Herror HctTupCopy(Htuple const* src, Htuple* dst);

/* Move src into dst; src is left empty. */
void HctTupAttach(Htuple* src, Htuple* dst);

Herror HctTupSetL(Htuple* t, Hlong idx, Hlong value);
Herror HctTupSetD(Htuple* t, Hlong idx, double value);
Herror HctTupSetS(Htuple* t, Hlong idx, char const* value);
Herror HctTupSetSLen(Htuple* t, Hlong idx, Hlong len);
Herror HctTupSetH(Htuple* t, Hlong idx, Hphandle value);

Hlong       HctTupGetL(Htuple const* t, Hlong idx);
double      HctTupGetD(Htuple const* t, Hlong idx);
char const* HctTupGetS(Htuple const* t, Hlong idx);
Hphandle    HctTupGetH(Htuple const* t, Hlong idx);
int         HctTupGetType(Htuple const* t, Hlong idx);

#ifdef __cplusplus
}
#endif

#endif /* HALCONLITE_CTUPLE_INTERNAL_H */