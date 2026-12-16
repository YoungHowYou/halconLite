/*****************************************************************************
 * tuple_register.c -- registration of the tuple operator bodies
 *****************************************************************************
 *
 * Operator ids come from tuple_opid.h, which tools/gen_tuple_opid.py generates
 * from baseline/operator_cnames.txt. Never guess them.
 *
 *****************************************************************************/

#include "Halcon.h"

#include "opdispatch.h"
#include "tuple_opid.h"

/* basic (tuple_basic.c) */
extern void HtsOpTupleLength(Hproc_handle);
extern void HtsOpTupleRand(Hproc_handle);
extern void HtsOpTupleType(Hproc_handle);
extern void HtsOpTupleAbs(Hproc_handle);
extern void HtsOpTupleMin(Hproc_handle);
extern void HtsOpTupleMax(Hproc_handle);
extern void HtsOpTupleSum(Hproc_handle);
extern void HtsOpTupleMean(Hproc_handle);

/* arithmetic (tuple_arith.c) */
extern void HtsOpTupleAdd(Hproc_handle);
extern void HtsOpTupleSub(Hproc_handle);
extern void HtsOpTupleMult(Hproc_handle);
extern void HtsOpTupleDiv(Hproc_handle);
extern void HtsOpTupleMod(Hproc_handle);
extern void HtsOpTupleFmod(Hproc_handle);
extern void HtsOpTuplePow(Hproc_handle);
extern void HtsOpTupleMin2(Hproc_handle);
extern void HtsOpTupleMax2(Hproc_handle);
extern void HtsOpTupleAtan2(Hproc_handle);
extern void HtsOpTupleHypot(Hproc_handle);
extern void HtsOpTupleLdexp(Hproc_handle);
extern void HtsOpTupleFabs(Hproc_handle);
extern void HtsOpTupleCeil(Hproc_handle);
extern void HtsOpTupleFloor(Hproc_handle);
extern void HtsOpTupleSqrt(Hproc_handle);
extern void HtsOpTupleCbrt(Hproc_handle);
extern void HtsOpTupleExp(Hproc_handle);
extern void HtsOpTupleLog(Hproc_handle);
extern void HtsOpTupleLog2(Hproc_handle);
extern void HtsOpTupleLog10(Hproc_handle);
extern void HtsOpTupleSin(Hproc_handle);
extern void HtsOpTupleCos(Hproc_handle);
extern void HtsOpTupleTan(Hproc_handle);
extern void HtsOpTupleAsin(Hproc_handle);
extern void HtsOpTupleAcos(Hproc_handle);
extern void HtsOpTupleAtan(Hproc_handle);
extern void HtsOpTupleSinh(Hproc_handle);
extern void HtsOpTupleCosh(Hproc_handle);
extern void HtsOpTupleTanh(Hproc_handle);
extern void HtsOpTupleAsinh(Hproc_handle);
extern void HtsOpTupleAcosh(Hproc_handle);
extern void HtsOpTupleAtanh(Hproc_handle);
extern void HtsOpTupleErf(Hproc_handle);
extern void HtsOpTupleErfc(Hproc_handle);
extern void HtsOpTupleLgamma(Hproc_handle);
extern void HtsOpTupleTgamma(Hproc_handle);
extern void HtsOpTupleRad(Hproc_handle);
extern void HtsOpTupleDeg(Hproc_handle);
extern void HtsOpTupleExp2(Hproc_handle);
extern void HtsOpTupleExp10(Hproc_handle);
extern void HtsOpTupleNeg(Hproc_handle);
extern void HtsOpTupleInsert(Hproc_handle);
extern void HtsOpTupleReplace(Hproc_handle);
extern void HtsOpTupleStrReplace(Hproc_handle);
extern void HtsOpTupleHistoRange(Hproc_handle);
extern void HtsOpTupleStrDistance(Hproc_handle);
extern void HtsOpTupleSgn(Hproc_handle);
extern void HtsOpTupleInt(Hproc_handle);
extern void HtsOpTupleRound(Hproc_handle);

/* comparison and type inspection (tuple_cmp.c) */
extern void HtsOpTupleEqual(Hproc_handle);
extern void HtsOpTupleNotEqual(Hproc_handle);
extern void HtsOpTupleGreater(Hproc_handle);
extern void HtsOpTupleLess(Hproc_handle);
extern void HtsOpTupleGreaterEqual(Hproc_handle);
extern void HtsOpTupleLessEqual(Hproc_handle);
extern void HtsOpTupleEqualElem(Hproc_handle);
extern void HtsOpTupleNotEqualElem(Hproc_handle);
extern void HtsOpTupleGreaterElem(Hproc_handle);
extern void HtsOpTupleLessElem(Hproc_handle);
extern void HtsOpTupleGreaterEqualElem(Hproc_handle);
extern void HtsOpTupleLessEqualElem(Hproc_handle);
extern void HtsOpTupleIsInt(Hproc_handle);
extern void HtsOpTupleIsReal(Hproc_handle);
extern void HtsOpTupleIsString(Hproc_handle);
extern void HtsOpTupleIsNumber(Hproc_handle);
extern void HtsOpTupleIsMixed(Hproc_handle);
extern void HtsOpTupleIsIntElem(Hproc_handle);
extern void HtsOpTupleIsRealElem(Hproc_handle);
extern void HtsOpTupleIsStringElem(Hproc_handle);
extern void HtsOpTupleTypeElem(Hproc_handle);

/* string, semantic type and predicate operators (tuple_str.c) */
extern void HtsOpTupleStrlen(Hproc_handle);
extern void HtsOpTupleChr(Hproc_handle);
extern void HtsOpTupleChrt(Hproc_handle);
extern void HtsOpTupleOrd(Hproc_handle);
extern void HtsOpTupleOrds(Hproc_handle);
extern void HtsOpTupleStrBitSelect(Hproc_handle);
extern void HtsOpTupleStrFirstN(Hproc_handle);
extern void HtsOpTupleStrLastN(Hproc_handle);
extern void HtsOpTupleStrchr(Hproc_handle);
extern void HtsOpTupleStrrchr(Hproc_handle);
extern void HtsOpTupleStrstr(Hproc_handle);
extern void HtsOpTupleStrrstr(Hproc_handle);
extern void HtsOpTupleJoin(Hproc_handle);
extern void HtsOpTupleEnvironment(Hproc_handle);
extern void HtsOpTupleString(Hproc_handle);
extern void HtsOpTupleReal(Hproc_handle);
extern void HtsOpTupleSemType(Hproc_handle);
extern void HtsOpTupleSemTypeElem(Hproc_handle);
extern void HtsOpTupleIsHandle(Hproc_handle);
extern void HtsOpTupleIsHandleElem(Hproc_handle);
extern void HtsOpTupleIsSerializable(Hproc_handle);
extern void HtsOpTupleIsSerializableElem(Hproc_handle);
extern void HtsOpTupleIsNanElem(Hproc_handle);
extern void HtsOpTupleSplit(Hproc_handle);
extern void HtsOpTupleSubstr(Hproc_handle);

/* list, set, bit and statistics operators (tuple_list.c) */
extern void HtsOpTupleConcat(Hproc_handle);
extern void HtsOpTupleInverse(Hproc_handle);
extern void HtsOpTupleSort(Hproc_handle);
extern void HtsOpTupleSortIndex(Hproc_handle);
extern void HtsOpTupleUniq(Hproc_handle);
extern void HtsOpTupleGenConst(Hproc_handle);
extern void HtsOpTupleRepeat(Hproc_handle);
extern void HtsOpTupleRepeatElem(Hproc_handle);
extern void HtsOpTupleFirstN(Hproc_handle);
extern void HtsOpTupleLastN(Hproc_handle);
extern void HtsOpTupleSelect(Hproc_handle);
extern void HtsOpTupleSelectRange(Hproc_handle);
extern void HtsOpTupleSelectMask(Hproc_handle);
extern void HtsOpTupleSelectRank(Hproc_handle);
extern void HtsOpTupleRemove(Hproc_handle);
extern void HtsOpTupleFind(Hproc_handle);
extern void HtsOpTupleFindFirst(Hproc_handle);
extern void HtsOpTupleFindLast(Hproc_handle);
extern void HtsOpTupleUnion(Hproc_handle);
extern void HtsOpTupleIntersection(Hproc_handle);
extern void HtsOpTupleDifference(Hproc_handle);
extern void HtsOpTupleSymmdiff(Hproc_handle);
extern void HtsOpTupleBand(Hproc_handle);
extern void HtsOpTupleBor(Hproc_handle);
extern void HtsOpTupleBxor(Hproc_handle);
extern void HtsOpTupleBnot(Hproc_handle);
extern void HtsOpTupleLsh(Hproc_handle);
extern void HtsOpTupleRsh(Hproc_handle);
extern void HtsOpTupleAnd(Hproc_handle);
extern void HtsOpTupleOr(Hproc_handle);
extern void HtsOpTupleXor(Hproc_handle);
extern void HtsOpTupleNot(Hproc_handle);
extern void HtsOpTupleDeviation(Hproc_handle);
extern void HtsOpTupleMedian(Hproc_handle);
extern void HtsOpTupleGenSequence(Hproc_handle);
extern void HtsOpTupleCumul(Hproc_handle);
extern void HtsOpTupleNumber(Hproc_handle);

#define REG(id, fn) HtsRegisterOperator(id, fn)

void HtsRegisterTupleOperators(void)
{
  REG(HTS_OPID_TUPLE_LENGTH, HtsOpTupleLength);
  REG(HTS_OPID_TUPLE_RAND, HtsOpTupleRand);
  REG(HTS_OPID_TUPLE_TYPE, HtsOpTupleType);
  REG(HTS_OPID_TUPLE_ABS, HtsOpTupleAbs);
  REG(HTS_OPID_TUPLE_MIN, HtsOpTupleMin);
  REG(HTS_OPID_TUPLE_MAX, HtsOpTupleMax);
  REG(HTS_OPID_TUPLE_SUM, HtsOpTupleSum);
  REG(HTS_OPID_TUPLE_MEAN, HtsOpTupleMean);

  REG(HTS_OPID_TUPLE_ADD, HtsOpTupleAdd);
  REG(HTS_OPID_TUPLE_SUB, HtsOpTupleSub);
  REG(HTS_OPID_TUPLE_MULT, HtsOpTupleMult);
  REG(HTS_OPID_TUPLE_DIV, HtsOpTupleDiv);
  REG(HTS_OPID_TUPLE_MOD, HtsOpTupleMod);
  REG(HTS_OPID_TUPLE_FMOD, HtsOpTupleFmod);
  REG(HTS_OPID_TUPLE_POW, HtsOpTuplePow);
  REG(HTS_OPID_TUPLE_MIN2, HtsOpTupleMin2);
  REG(HTS_OPID_TUPLE_MAX2, HtsOpTupleMax2);
  REG(HTS_OPID_TUPLE_ATAN2, HtsOpTupleAtan2);
  REG(HTS_OPID_TUPLE_HYPOT, HtsOpTupleHypot);
  REG(HTS_OPID_TUPLE_LDEXP, HtsOpTupleLdexp);
  REG(HTS_OPID_TUPLE_FABS, HtsOpTupleFabs);
  REG(HTS_OPID_TUPLE_CEIL, HtsOpTupleCeil);
  REG(HTS_OPID_TUPLE_FLOOR, HtsOpTupleFloor);
  REG(HTS_OPID_TUPLE_SQRT, HtsOpTupleSqrt);
  REG(HTS_OPID_TUPLE_CBRT, HtsOpTupleCbrt);
  REG(HTS_OPID_TUPLE_EXP, HtsOpTupleExp);
  REG(HTS_OPID_TUPLE_LOG, HtsOpTupleLog);
  REG(HTS_OPID_TUPLE_LOG2, HtsOpTupleLog2);
  REG(HTS_OPID_TUPLE_LOG10, HtsOpTupleLog10);
  REG(HTS_OPID_TUPLE_SIN, HtsOpTupleSin);
  REG(HTS_OPID_TUPLE_COS, HtsOpTupleCos);
  REG(HTS_OPID_TUPLE_TAN, HtsOpTupleTan);
  REG(HTS_OPID_TUPLE_ASIN, HtsOpTupleAsin);
  REG(HTS_OPID_TUPLE_ACOS, HtsOpTupleAcos);
  REG(HTS_OPID_TUPLE_ATAN, HtsOpTupleAtan);
  REG(HTS_OPID_TUPLE_SINH, HtsOpTupleSinh);
  REG(HTS_OPID_TUPLE_COSH, HtsOpTupleCosh);
  REG(HTS_OPID_TUPLE_TANH, HtsOpTupleTanh);
  REG(HTS_OPID_TUPLE_ASINH, HtsOpTupleAsinh);
  REG(HTS_OPID_TUPLE_ACOSH, HtsOpTupleAcosh);
  REG(HTS_OPID_TUPLE_ATANH, HtsOpTupleAtanh);
  REG(HTS_OPID_TUPLE_ERF, HtsOpTupleErf);
  REG(HTS_OPID_TUPLE_ERFC, HtsOpTupleErfc);
  REG(HTS_OPID_TUPLE_LGAMMA, HtsOpTupleLgamma);
  REG(HTS_OPID_TUPLE_TGAMMA, HtsOpTupleTgamma);
  REG(HTS_OPID_TUPLE_RAD, HtsOpTupleRad);
  REG(HTS_OPID_TUPLE_DEG, HtsOpTupleDeg);
  REG(HTS_OPID_TUPLE_EXP2, HtsOpTupleExp2);
  REG(HTS_OPID_TUPLE_EXP10, HtsOpTupleExp10);
  REG(HTS_OPID_TUPLE_NEG, HtsOpTupleNeg);
  REG(HTS_OPID_TUPLE_SGN, HtsOpTupleSgn);
  REG(HTS_OPID_TUPLE_INT, HtsOpTupleInt);
  REG(HTS_OPID_TUPLE_ROUND, HtsOpTupleRound);

  REG(HTS_OPID_TUPLE_EQUAL, HtsOpTupleEqual);
  REG(HTS_OPID_TUPLE_NOT_EQUAL, HtsOpTupleNotEqual);
  REG(HTS_OPID_TUPLE_GREATER, HtsOpTupleGreater);
  REG(HTS_OPID_TUPLE_LESS, HtsOpTupleLess);
  REG(HTS_OPID_TUPLE_GREATER_EQUAL, HtsOpTupleGreaterEqual);
  REG(HTS_OPID_TUPLE_LESS_EQUAL, HtsOpTupleLessEqual);
  REG(HTS_OPID_TUPLE_EQUAL_ELEM, HtsOpTupleEqualElem);
  REG(HTS_OPID_TUPLE_NOT_EQUAL_ELEM, HtsOpTupleNotEqualElem);
  REG(HTS_OPID_TUPLE_GREATER_ELEM, HtsOpTupleGreaterElem);
  REG(HTS_OPID_TUPLE_LESS_ELEM, HtsOpTupleLessElem);
  REG(HTS_OPID_TUPLE_GREATER_EQUAL_ELEM, HtsOpTupleGreaterEqualElem);
  REG(HTS_OPID_TUPLE_LESS_EQUAL_ELEM, HtsOpTupleLessEqualElem);
  REG(HTS_OPID_TUPLE_IS_INT, HtsOpTupleIsInt);
  REG(HTS_OPID_TUPLE_IS_REAL, HtsOpTupleIsReal);
  REG(HTS_OPID_TUPLE_IS_STRING, HtsOpTupleIsString);
  REG(HTS_OPID_TUPLE_IS_NUMBER, HtsOpTupleIsNumber);
  REG(HTS_OPID_TUPLE_IS_MIXED, HtsOpTupleIsMixed);
  REG(HTS_OPID_TUPLE_IS_INT_ELEM, HtsOpTupleIsIntElem);
  REG(HTS_OPID_TUPLE_IS_REAL_ELEM, HtsOpTupleIsRealElem);
  REG(HTS_OPID_TUPLE_IS_STRING_ELEM, HtsOpTupleIsStringElem);
  REG(HTS_OPID_TUPLE_TYPE_ELEM, HtsOpTupleTypeElem);

  REG(HTS_OPID_TUPLE_CONCAT, HtsOpTupleConcat);
  REG(HTS_OPID_TUPLE_INVERSE, HtsOpTupleInverse);
  REG(HTS_OPID_TUPLE_SORT, HtsOpTupleSort);
  REG(HTS_OPID_TUPLE_SORT_INDEX, HtsOpTupleSortIndex);
  REG(HTS_OPID_TUPLE_UNIQ, HtsOpTupleUniq);
  REG(HTS_OPID_TUPLE_GEN_CONST, HtsOpTupleGenConst);
  REG(HTS_OPID_TUPLE_REPEAT, HtsOpTupleRepeat);
  REG(HTS_OPID_TUPLE_REPEAT_ELEM, HtsOpTupleRepeatElem);
  REG(HTS_OPID_TUPLE_FIRST_N, HtsOpTupleFirstN);
  REG(HTS_OPID_TUPLE_LAST_N, HtsOpTupleLastN);
  REG(HTS_OPID_TUPLE_SELECT, HtsOpTupleSelect);
REG(HTS_OPID_TUPLE_SELECT_RANGE, HtsOpTupleSelectRange);
  REG(HTS_OPID_TUPLE_SELECT_MASK, HtsOpTupleSelectMask);
  REG(HTS_OPID_TUPLE_INSERT, HtsOpTupleInsert);
  REG(HTS_OPID_TUPLE_REPLACE, HtsOpTupleReplace);
  REG(HTS_OPID_TUPLE_STR_REPLACE, HtsOpTupleStrReplace);
  REG(HTS_OPID_TUPLE_HISTO_RANGE, HtsOpTupleHistoRange);
  REG(HTS_OPID_TUPLE_STR_DISTANCE, HtsOpTupleStrDistance);
  REG(HTS_OPID_TUPLE_SELECT_RANK, HtsOpTupleSelectRank);
  REG(HTS_OPID_TUPLE_REMOVE, HtsOpTupleRemove);
  REG(HTS_OPID_TUPLE_FIND, HtsOpTupleFind);
  REG(HTS_OPID_TUPLE_FIND_FIRST, HtsOpTupleFindFirst);
  REG(HTS_OPID_TUPLE_FIND_LAST, HtsOpTupleFindLast);
  REG(HTS_OPID_TUPLE_UNION, HtsOpTupleUnion);
  REG(HTS_OPID_TUPLE_INTERSECTION, HtsOpTupleIntersection);
  REG(HTS_OPID_TUPLE_DIFFERENCE, HtsOpTupleDifference);
  REG(HTS_OPID_TUPLE_SYMMDIFF, HtsOpTupleSymmdiff);
  REG(HTS_OPID_TUPLE_BAND, HtsOpTupleBand);
  REG(HTS_OPID_TUPLE_BOR, HtsOpTupleBor);
  REG(HTS_OPID_TUPLE_BXOR, HtsOpTupleBxor);
  REG(HTS_OPID_TUPLE_BNOT, HtsOpTupleBnot);
  REG(HTS_OPID_TUPLE_LSH, HtsOpTupleLsh);
  REG(HTS_OPID_TUPLE_RSH, HtsOpTupleRsh);
  REG(HTS_OPID_TUPLE_AND, HtsOpTupleAnd);
  REG(HTS_OPID_TUPLE_OR, HtsOpTupleOr);
  REG(HTS_OPID_TUPLE_XOR, HtsOpTupleXor);
  REG(HTS_OPID_TUPLE_NOT, HtsOpTupleNot);
  REG(HTS_OPID_TUPLE_DEVIATION, HtsOpTupleDeviation);
  REG(HTS_OPID_TUPLE_MEDIAN, HtsOpTupleMedian);
  REG(HTS_OPID_TUPLE_GEN_SEQUENCE, HtsOpTupleGenSequence);
  REG(HTS_OPID_TUPLE_CUMUL, HtsOpTupleCumul);
  REG(HTS_OPID_TUPLE_NUMBER, HtsOpTupleNumber);

  REG(HTS_OPID_TUPLE_STRLEN, HtsOpTupleStrlen);
  REG(HTS_OPID_TUPLE_CHR, HtsOpTupleChr);
  REG(HTS_OPID_TUPLE_CHRT, HtsOpTupleChrt);
  REG(HTS_OPID_TUPLE_ORD, HtsOpTupleOrd);
  REG(HTS_OPID_TUPLE_ORDS, HtsOpTupleOrds);
  REG(HTS_OPID_TUPLE_STR_BIT_SELECT, HtsOpTupleStrBitSelect);
  REG(HTS_OPID_TUPLE_STR_FIRST_N, HtsOpTupleStrFirstN);
  REG(HTS_OPID_TUPLE_STR_LAST_N, HtsOpTupleStrLastN);
  REG(HTS_OPID_TUPLE_STRCHR, HtsOpTupleStrchr);
  REG(HTS_OPID_TUPLE_STRRCHR, HtsOpTupleStrrchr);
  REG(HTS_OPID_TUPLE_STRSTR, HtsOpTupleStrstr);
  REG(HTS_OPID_TUPLE_STRRSTR, HtsOpTupleStrrstr);
  REG(HTS_OPID_TUPLE_JOIN, HtsOpTupleJoin);
  REG(HTS_OPID_TUPLE_ENVIRONMENT, HtsOpTupleEnvironment);
  REG(HTS_OPID_TUPLE_STRING, HtsOpTupleString);
  REG(HTS_OPID_TUPLE_REAL, HtsOpTupleReal);
  REG(HTS_OPID_TUPLE_SEM_TYPE, HtsOpTupleSemType);
  REG(HTS_OPID_TUPLE_SEM_TYPE_ELEM, HtsOpTupleSemTypeElem);
  REG(HTS_OPID_TUPLE_IS_HANDLE, HtsOpTupleIsHandle);
  REG(HTS_OPID_TUPLE_IS_HANDLE_ELEM, HtsOpTupleIsHandleElem);
  REG(HTS_OPID_TUPLE_IS_SERIALIZABLE, HtsOpTupleIsSerializable);
  REG(HTS_OPID_TUPLE_IS_SERIALIZABLE_ELEM, HtsOpTupleIsSerializableElem);
  REG(HTS_OPID_TUPLE_IS_NAN_ELEM, HtsOpTupleIsNanElem);
  REG(HTS_OPID_TUPLE_SPLIT, HtsOpTupleSplit);
  REG(HTS_OPID_TUPLE_SUBSTR, HtsOpTupleSubstr);
}