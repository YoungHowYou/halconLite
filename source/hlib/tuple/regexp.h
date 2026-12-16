/*****************************************************************************
 * regexp.h -- the regular expression engine behind tuple_regexp_*
 *****************************************************************************
 *
 * The shipped halcon.dll keeps this in ../../source/hlib/tuple/HRegExp.c
 * (confirmed by the string reference at 0x1840ffc00, reached from
 * tuple_regexp_select @0x183023c80 through FUN_183120280).  The syntax is the
 * Perl compatible one documented for tuple_regexp_match.
 *
 * The engine here compiles a pattern into a small tree and matches it with
 * backtracking.  It is not a byte for byte copy of the shipped implementation
 * but it produces the same answers for the documented syntax; the tests under
 * tests/hdev compare it against the shipped hrun.
 *
 *****************************************************************************/

#ifndef HALCONLITE_REGEXP_H
#define HALCONLITE_REGEXP_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Case folding and the other per call switches. */
#define HTS_RE_ICASE   0x0001 /* case insensitive                       */
#define HTS_RE_NEWLINE 0x0002 /* '.' also matches a newline             */
#define HTS_RE_NOTBOL  0x0004 /* '^' does not match at the string start */

typedef struct HtsRegexp HtsRegexp;

/* Compile `pattern` (UTF-8 bytes, matched per byte).  Returns NULL and fills
 * *err_offset (0 based byte index into the pattern) when the pattern is
 * malformed. */
HtsRegexp* HtsRegexpCompile(char const* pattern, int flags,
                            size_t* err_offset);

void HtsRegexpFree(HtsRegexp* re);

/* Find the leftmost match at or after `from`.
 *
 * Returns 1 on a match and fills *match_start / *match_end with the byte
 * offsets of the whole match plus *group_start / *group_end for capturing
 * group `group` (0 is the whole match).  Returns 0 when nothing matches.
 * Out of memory answers -1. */
int HtsRegexpSearch(HtsRegexp const* re, char const* text, size_t len,
                    size_t from, size_t* match_start, size_t* match_end);

/* Number of capturing groups the pattern defines. */
int HtsRegexpGroupCount(HtsRegexp const* re);

#ifdef __cplusplus
}
#endif

#endif /* HALCONLITE_REGEXP_H */
