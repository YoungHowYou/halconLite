/*****************************************************************************
 * cpp_tuple_methods.cpp -- machine generated HTuple member bodies: each
 * Tuple* method forwards to the matching tuple operator through the
 * standard five step sequence (the implicit *this is control input 0,
 * the returned tuple is control output 0).
 ****************************************************************************/

#include "halconcpp/HalconCpp.h"
#include "halconcpp/HalconAPI.h"

namespace HalconCpp {
/* tuple_union: opid 96 */
HTuple HTuple::TupleUnion(const HTuple& Set2) const
{
  Hproc_handle proc = HalconAPI::PreCall(96);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Set2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_intersection: opid 97 */
HTuple HTuple::TupleIntersection(const HTuple& Set2) const
{
  Hproc_handle proc = HalconAPI::PreCall(97);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Set2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_difference: opid 98 */
HTuple HTuple::TupleDifference(const HTuple& Set2) const
{
  Hproc_handle proc = HalconAPI::PreCall(98);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Set2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_symmdiff: opid 99 */
HTuple HTuple::TupleSymmdiff(const HTuple& Set2) const
{
  Hproc_handle proc = HalconAPI::PreCall(99);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Set2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_is_string_elem: opid 100 */
HTuple HTuple::TupleIsStringElem() const
{
  Hproc_handle proc = HalconAPI::PreCall(100);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_is_real_elem: opid 101 */
HTuple HTuple::TupleIsRealElem() const
{
  Hproc_handle proc = HalconAPI::PreCall(101);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_is_int_elem: opid 102 */
HTuple HTuple::TupleIsIntElem() const
{
  Hproc_handle proc = HalconAPI::PreCall(102);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_type_elem: opid 103 */
HTuple HTuple::TupleTypeElem() const
{
  Hproc_handle proc = HalconAPI::PreCall(103);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_is_mixed: opid 104 */
HTuple HTuple::TupleIsMixed() const
{
  Hproc_handle proc = HalconAPI::PreCall(104);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_is_string: opid 105 */
HTuple HTuple::TupleIsString() const
{
  Hproc_handle proc = HalconAPI::PreCall(105);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_is_real: opid 106 */
HTuple HTuple::TupleIsReal() const
{
  Hproc_handle proc = HalconAPI::PreCall(106);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_is_int: opid 107 */
HTuple HTuple::TupleIsInt() const
{
  Hproc_handle proc = HalconAPI::PreCall(107);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_type: opid 108 */
HTuple HTuple::TupleType() const
{
  Hproc_handle proc = HalconAPI::PreCall(108);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_regexp_select: opid 110 */
HTuple HTuple::TupleRegexpSelect(const HTuple& Expression) const
{
  Hproc_handle proc = HalconAPI::PreCall(110);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Expression);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_regexp_test: opid 111 */
HTuple HTuple::TupleRegexpTest(const HTuple& Expression) const
{
  Hproc_handle proc = HalconAPI::PreCall(111);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Expression);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_regexp_replace: opid 112 */
HTuple HTuple::TupleRegexpReplace(const HTuple& Expression, const HTuple& Replace) const
{
  Hproc_handle proc = HalconAPI::PreCall(112);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Expression);
  HalconAPI::Store(proc, 2, Replace);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_regexp_match: opid 113 */
HTuple HTuple::TupleRegexpMatch(const HTuple& Expression) const
{
  Hproc_handle proc = HalconAPI::PreCall(113);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Expression);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_length: opid 115 */
HTuple HTuple::TupleLength() const
{
  Hproc_handle proc = HalconAPI::PreCall(115);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_sgn: opid 116 */
HTuple HTuple::TupleSgn() const
{
  Hproc_handle proc = HalconAPI::PreCall(116);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_max2: opid 117 */
HTuple HTuple::TupleMax2(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(117);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_min2: opid 118 */
HTuple HTuple::TupleMin2(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(118);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_max: opid 119 */
HTuple HTuple::TupleMax() const
{
  Hproc_handle proc = HalconAPI::PreCall(119);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_min: opid 120 */
HTuple HTuple::TupleMin() const
{
  Hproc_handle proc = HalconAPI::PreCall(120);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_cumul: opid 121 */
HTuple HTuple::TupleCumul() const
{
  Hproc_handle proc = HalconAPI::PreCall(121);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_select_rank: opid 122 */
HTuple HTuple::TupleSelectRank(const HTuple& RankIndex) const
{
  Hproc_handle proc = HalconAPI::PreCall(122);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, RankIndex);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_median: opid 123 */
HTuple HTuple::TupleMedian() const
{
  Hproc_handle proc = HalconAPI::PreCall(123);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_sum: opid 124 */
HTuple HTuple::TupleSum() const
{
  Hproc_handle proc = HalconAPI::PreCall(124);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_mean: opid 125 */
HTuple HTuple::TupleMean() const
{
  Hproc_handle proc = HalconAPI::PreCall(125);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_deviation: opid 126 */
HTuple HTuple::TupleDeviation() const
{
  Hproc_handle proc = HalconAPI::PreCall(126);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_uniq: opid 127 */
HTuple HTuple::TupleUniq() const
{
  Hproc_handle proc = HalconAPI::PreCall(127);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_find_last: opid 128 */
HTuple HTuple::TupleFindLast(const HTuple& ToFind) const
{
  Hproc_handle proc = HalconAPI::PreCall(128);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, ToFind);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_find_first: opid 129 */
HTuple HTuple::TupleFindFirst(const HTuple& ToFind) const
{
  Hproc_handle proc = HalconAPI::PreCall(129);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, ToFind);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_find: opid 130 */
HTuple HTuple::TupleFind(const HTuple& ToFind) const
{
  Hproc_handle proc = HalconAPI::PreCall(130);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, ToFind);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_sort_index: opid 131 */
HTuple HTuple::TupleSortIndex() const
{
  Hproc_handle proc = HalconAPI::PreCall(131);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_sort: opid 132 */
HTuple HTuple::TupleSort() const
{
  Hproc_handle proc = HalconAPI::PreCall(132);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_inverse: opid 133 */
HTuple HTuple::TupleInverse() const
{
  Hproc_handle proc = HalconAPI::PreCall(133);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_concat: opid 134 */
HTuple HTuple::TupleConcat(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(134);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_select_range: opid 135 */
HTuple HTuple::TupleSelectRange(const HTuple& Leftindex, const HTuple& Rightindex) const
{
  Hproc_handle proc = HalconAPI::PreCall(135);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Leftindex);
  HalconAPI::Store(proc, 2, Rightindex);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_last_n: opid 136 */
HTuple HTuple::TupleLastN(const HTuple& Index) const
{
  Hproc_handle proc = HalconAPI::PreCall(136);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Index);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_first_n: opid 137 */
HTuple HTuple::TupleFirstN(const HTuple& Index) const
{
  Hproc_handle proc = HalconAPI::PreCall(137);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Index);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_remove: opid 140 */
HTuple HTuple::TupleRemove(const HTuple& Index) const
{
  Hproc_handle proc = HalconAPI::PreCall(140);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Index);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_select_mask: opid 141 */
HTuple HTuple::TupleSelectMask(const HTuple& Mask) const
{
  Hproc_handle proc = HalconAPI::PreCall(141);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Mask);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_select: opid 142 */
HTuple HTuple::TupleSelect(const HTuple& Index) const
{
  Hproc_handle proc = HalconAPI::PreCall(142);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Index);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_str_bit_select: opid 143 */
HTuple HTuple::TupleStrBitSelect(const HTuple& Index) const
{
  Hproc_handle proc = HalconAPI::PreCall(143);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Index);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_environment: opid 146 */
HTuple HTuple::TupleEnvironment() const
{
  Hproc_handle proc = HalconAPI::PreCall(146);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_split: opid 147 */
HTuple HTuple::TupleSplit(const HTuple& Separator) const
{
  Hproc_handle proc = HalconAPI::PreCall(147);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Separator);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_substr: opid 148 */
HTuple HTuple::TupleSubstr(const HTuple& Position1, const HTuple& Position2) const
{
  Hproc_handle proc = HalconAPI::PreCall(148);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Position1);
  HalconAPI::Store(proc, 2, Position2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_str_last_n: opid 149 */
HTuple HTuple::TupleStrLastN(const HTuple& Position) const
{
  Hproc_handle proc = HalconAPI::PreCall(149);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Position);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_str_first_n: opid 150 */
HTuple HTuple::TupleStrFirstN(const HTuple& Position) const
{
  Hproc_handle proc = HalconAPI::PreCall(150);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Position);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_strrchr: opid 151 */
HTuple HTuple::TupleStrrchr(const HTuple& ToFind) const
{
  Hproc_handle proc = HalconAPI::PreCall(151);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, ToFind);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_strchr: opid 152 */
HTuple HTuple::TupleStrchr(const HTuple& ToFind) const
{
  Hproc_handle proc = HalconAPI::PreCall(152);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, ToFind);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_strrstr: opid 153 */
HTuple HTuple::TupleStrrstr(const HTuple& ToFind) const
{
  Hproc_handle proc = HalconAPI::PreCall(153);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, ToFind);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_strstr: opid 154 */
HTuple HTuple::TupleStrstr(const HTuple& ToFind) const
{
  Hproc_handle proc = HalconAPI::PreCall(154);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, ToFind);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_strlen: opid 155 */
HTuple HTuple::TupleStrlen() const
{
  Hproc_handle proc = HalconAPI::PreCall(155);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_less_equal_elem: opid 156 */
HTuple HTuple::TupleLessEqualElem(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(156);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_less_elem: opid 157 */
HTuple HTuple::TupleLessElem(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(157);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_greater_equal_elem: opid 158 */
HTuple HTuple::TupleGreaterEqualElem(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(158);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_greater_elem: opid 159 */
HTuple HTuple::TupleGreaterElem(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(159);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_not_equal_elem: opid 160 */
HTuple HTuple::TupleNotEqualElem(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(160);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_equal_elem: opid 161 */
HTuple HTuple::TupleEqualElem(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(161);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_less_equal: opid 162 */
HTuple HTuple::TupleLessEqual(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(162);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_less: opid 163 */
HTuple HTuple::TupleLess(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(163);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_greater_equal: opid 164 */
HTuple HTuple::TupleGreaterEqual(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(164);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_greater: opid 165 */
HTuple HTuple::TupleGreater(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(165);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_not_equal: opid 166 */
HTuple HTuple::TupleNotEqual(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(166);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_equal: opid 167 */
HTuple HTuple::TupleEqual(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(167);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_not: opid 168 */
HTuple HTuple::TupleNot() const
{
  Hproc_handle proc = HalconAPI::PreCall(168);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_xor: opid 169 */
HTuple HTuple::TupleXor(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(169);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_or: opid 170 */
HTuple HTuple::TupleOr(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(170);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_and: opid 171 */
HTuple HTuple::TupleAnd(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(171);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_bnot: opid 172 */
HTuple HTuple::TupleBnot() const
{
  Hproc_handle proc = HalconAPI::PreCall(172);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_bxor: opid 173 */
HTuple HTuple::TupleBxor(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(173);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_bor: opid 174 */
HTuple HTuple::TupleBor(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(174);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_band: opid 175 */
HTuple HTuple::TupleBand(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(175);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_rsh: opid 176 */
HTuple HTuple::TupleRsh(const HTuple& Shift) const
{
  Hproc_handle proc = HalconAPI::PreCall(176);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Shift);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_lsh: opid 177 */
HTuple HTuple::TupleLsh(const HTuple& Shift) const
{
  Hproc_handle proc = HalconAPI::PreCall(177);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Shift);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_chrt: opid 178 */
HTuple HTuple::TupleChrt() const
{
  Hproc_handle proc = HalconAPI::PreCall(178);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_ords: opid 179 */
HTuple HTuple::TupleOrds() const
{
  Hproc_handle proc = HalconAPI::PreCall(179);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_chr: opid 180 */
HTuple HTuple::TupleChr() const
{
  Hproc_handle proc = HalconAPI::PreCall(180);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_ord: opid 181 */
HTuple HTuple::TupleOrd() const
{
  Hproc_handle proc = HalconAPI::PreCall(181);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_is_number: opid 183 */
HTuple HTuple::TupleIsNumber() const
{
  Hproc_handle proc = HalconAPI::PreCall(183);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_number: opid 184 */
HTuple HTuple::TupleNumber() const
{
  Hproc_handle proc = HalconAPI::PreCall(184);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_round: opid 185 */
HTuple HTuple::TupleRound() const
{
  Hproc_handle proc = HalconAPI::PreCall(185);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_int: opid 186 */
HTuple HTuple::TupleInt() const
{
  Hproc_handle proc = HalconAPI::PreCall(186);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_real: opid 187 */
HTuple HTuple::TupleReal() const
{
  Hproc_handle proc = HalconAPI::PreCall(187);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_ldexp: opid 188 */
HTuple HTuple::TupleLdexp(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(188);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_fmod: opid 189 */
HTuple HTuple::TupleFmod(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(189);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_mod: opid 190 */
HTuple HTuple::TupleMod(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(190);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_ceil: opid 191 */
HTuple HTuple::TupleCeil() const
{
  Hproc_handle proc = HalconAPI::PreCall(191);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_floor: opid 192 */
HTuple HTuple::TupleFloor() const
{
  Hproc_handle proc = HalconAPI::PreCall(192);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_pow: opid 193 */
HTuple HTuple::TuplePow(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(193);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_log10: opid 194 */
HTuple HTuple::TupleLog10() const
{
  Hproc_handle proc = HalconAPI::PreCall(194);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_log: opid 195 */
HTuple HTuple::TupleLog() const
{
  Hproc_handle proc = HalconAPI::PreCall(195);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_exp: opid 196 */
HTuple HTuple::TupleExp() const
{
  Hproc_handle proc = HalconAPI::PreCall(196);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_tanh: opid 197 */
HTuple HTuple::TupleTanh() const
{
  Hproc_handle proc = HalconAPI::PreCall(197);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_cosh: opid 198 */
HTuple HTuple::TupleCosh() const
{
  Hproc_handle proc = HalconAPI::PreCall(198);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_sinh: opid 199 */
HTuple HTuple::TupleSinh() const
{
  Hproc_handle proc = HalconAPI::PreCall(199);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_rad: opid 200 */
HTuple HTuple::TupleRad() const
{
  Hproc_handle proc = HalconAPI::PreCall(200);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_deg: opid 201 */
HTuple HTuple::TupleDeg() const
{
  Hproc_handle proc = HalconAPI::PreCall(201);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_atan2: opid 202 */
HTuple HTuple::TupleAtan2(const HTuple& X) const
{
  Hproc_handle proc = HalconAPI::PreCall(202);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, X);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_atan: opid 203 */
HTuple HTuple::TupleAtan() const
{
  Hproc_handle proc = HalconAPI::PreCall(203);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_acos: opid 204 */
HTuple HTuple::TupleAcos() const
{
  Hproc_handle proc = HalconAPI::PreCall(204);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_asin: opid 205 */
HTuple HTuple::TupleAsin() const
{
  Hproc_handle proc = HalconAPI::PreCall(205);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_tan: opid 206 */
HTuple HTuple::TupleTan() const
{
  Hproc_handle proc = HalconAPI::PreCall(206);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_cos: opid 207 */
HTuple HTuple::TupleCos() const
{
  Hproc_handle proc = HalconAPI::PreCall(207);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_sin: opid 208 */
HTuple HTuple::TupleSin() const
{
  Hproc_handle proc = HalconAPI::PreCall(208);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_fabs: opid 209 */
HTuple HTuple::TupleFabs() const
{
  Hproc_handle proc = HalconAPI::PreCall(209);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_sqrt: opid 210 */
HTuple HTuple::TupleSqrt() const
{
  Hproc_handle proc = HalconAPI::PreCall(210);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_abs: opid 211 */
HTuple HTuple::TupleAbs() const
{
  Hproc_handle proc = HalconAPI::PreCall(211);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_neg: opid 212 */
HTuple HTuple::TupleNeg() const
{
  Hproc_handle proc = HalconAPI::PreCall(212);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_div: opid 213 */
HTuple HTuple::TupleDiv(const HTuple& Q2) const
{
  Hproc_handle proc = HalconAPI::PreCall(213);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Q2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_mult: opid 214 */
HTuple HTuple::TupleMult(const HTuple& P2) const
{
  Hproc_handle proc = HalconAPI::PreCall(214);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, P2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_sub: opid 215 */
HTuple HTuple::TupleSub(const HTuple& D2) const
{
  Hproc_handle proc = HalconAPI::PreCall(215);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, D2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_add: opid 216 */
HTuple HTuple::TupleAdd(const HTuple& S2) const
{
  Hproc_handle proc = HalconAPI::PreCall(216);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, S2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_is_handle: opid 2133 */
HTuple HTuple::TupleIsHandle() const
{
  Hproc_handle proc = HalconAPI::PreCall(2133);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_is_handle_elem: opid 2134 */
HTuple HTuple::TupleIsHandleElem() const
{
  Hproc_handle proc = HalconAPI::PreCall(2134);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_is_serializable: opid 2135 */
HTuple HTuple::TupleIsSerializable() const
{
  Hproc_handle proc = HalconAPI::PreCall(2135);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_is_serializable_elem: opid 2136 */
HTuple HTuple::TupleIsSerializableElem() const
{
  Hproc_handle proc = HalconAPI::PreCall(2136);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_is_valid_handle: opid 2137 */
HTuple HTuple::TupleIsValidHandle() const
{
  Hproc_handle proc = HalconAPI::PreCall(2137);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_sem_type: opid 2138 */
HTuple HTuple::TupleSemType() const
{
  Hproc_handle proc = HalconAPI::PreCall(2138);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_sem_type_elem: opid 2139 */
HTuple HTuple::TupleSemTypeElem() const
{
  Hproc_handle proc = HalconAPI::PreCall(2139);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_acosh: opid 2186 */
HTuple HTuple::TupleAcosh() const
{
  Hproc_handle proc = HalconAPI::PreCall(2186);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_asinh: opid 2187 */
HTuple HTuple::TupleAsinh() const
{
  Hproc_handle proc = HalconAPI::PreCall(2187);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_atanh: opid 2188 */
HTuple HTuple::TupleAtanh() const
{
  Hproc_handle proc = HalconAPI::PreCall(2188);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_cbrt: opid 2189 */
HTuple HTuple::TupleCbrt() const
{
  Hproc_handle proc = HalconAPI::PreCall(2189);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_erf: opid 2190 */
HTuple HTuple::TupleErf() const
{
  Hproc_handle proc = HalconAPI::PreCall(2190);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_erfc: opid 2191 */
HTuple HTuple::TupleErfc() const
{
  Hproc_handle proc = HalconAPI::PreCall(2191);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_exp10: opid 2192 */
HTuple HTuple::TupleExp10() const
{
  Hproc_handle proc = HalconAPI::PreCall(2192);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_exp2: opid 2193 */
HTuple HTuple::TupleExp2() const
{
  Hproc_handle proc = HalconAPI::PreCall(2193);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_hypot: opid 2194 */
HTuple HTuple::TupleHypot(const HTuple& T2) const
{
  Hproc_handle proc = HalconAPI::PreCall(2194);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, T2);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_lgamma: opid 2195 */
HTuple HTuple::TupleLgamma() const
{
  Hproc_handle proc = HalconAPI::PreCall(2195);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_log2: opid 2196 */
HTuple HTuple::TupleLog2() const
{
  Hproc_handle proc = HalconAPI::PreCall(2196);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_tgamma: opid 2197 */
HTuple HTuple::TupleTgamma() const
{
  Hproc_handle proc = HalconAPI::PreCall(2197);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_join: opid 2272 */
HTuple HTuple::TupleJoin(const HTuple& Separators) const
{
  Hproc_handle proc = HalconAPI::PreCall(2272);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Separators);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_is_nan_elem: opid 2286 */
HTuple HTuple::TupleIsNanElem() const
{
  Hproc_handle proc = HalconAPI::PreCall(2286);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_repeat: opid 2301 */
HTuple HTuple::TupleRepeat(const HTuple& Num) const
{
  Hproc_handle proc = HalconAPI::PreCall(2301);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Num);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuple_repeat_elem: opid 2302 */
HTuple HTuple::TupleRepeatElem(const HTuple& Num) const
{
  Hproc_handle proc = HalconAPI::PreCall(2302);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Num);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}


/* tuple_concat: opid 134 */
HTuple& HTuple::Append(const HTuple& tuple)
{
  Hproc_handle proc = HalconAPI::PreCall(134);

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, tuple);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, this);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return *this;
}

HTuple HTuple::Clone() const
{
  return HTuple(*this);
}


/* tupleinsert: opid 138 */
HTuple HTuple::TupleInsert(const HTuple& Index, const HTuple& InsertTuple) const
{
  Hproc_handle proc = HalconAPI::PreCall(138);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Index);
  HalconAPI::Store(proc, 2, InsertTuple);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuplereplace: opid 139 */
HTuple HTuple::TupleReplace(const HTuple& Index, const HTuple& ReplaceTuple) const
{
  Hproc_handle proc = HalconAPI::PreCall(139);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Index);
  HalconAPI::Store(proc, 2, ReplaceTuple);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuplestrreplace: opid 2303 */
HTuple HTuple::TupleStrReplace(const HTuple& Before, const HTuple& After) const
{
  Hproc_handle proc = HalconAPI::PreCall(2303);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Before);
  HalconAPI::Store(proc, 2, After);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}

/* tuplehistorange: opid 109 */
HTuple HTuple::TupleHistoRange(const HTuple& Min, const HTuple& Max, const HTuple& NumBins, HTuple* BinSize) const
{
  Hproc_handle proc = HalconAPI::PreCall(109);
  HTuple       res;

  HalconAPI::Store(proc, 0, *this);
  HalconAPI::Store(proc, 1, Min);
  HalconAPI::Store(proc, 2, Max);
  HalconAPI::Store(proc, 3, NumBins);
  HalconAPI::InitOutp(proc, 0);
  HalconAPI::CallProcedure(proc);
  HalconAPI::Load(proc, 0, &res);
  HalconAPI::Load(proc, 0, BinSize);
  HalconAPI::PostCall(proc, H_MSG_OK);
  return res;
}
} /* namespace HalconCpp */
