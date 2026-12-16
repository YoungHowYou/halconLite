/* alloc_track.h -- CRT allocation tracker for static-CRT lite modules.
 *
 * Force-included (/FI) into litecapi and litecpp. Every malloc/calloc/
 * realloc/free in those modules routes through counters exported from
 * litecore, so per-module live allocation shapes are visible under
 * HTS_ALLOC_TRACK. Only compiled when HTS_ALLOC_TRACK_BUILD is defined
 * (added to those two targets); zero cost otherwise.
 */
#ifndef HTS_ALLOC_TRACK_H
#define HTS_ALLOC_TRACK_H

#include <stdlib.h>
#include <malloc.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

void hts_track_alloc(size_t sz);
void hts_track_free_size(size_t sz);

void* hts_malloc_tracked(size_t sz);
void* hts_calloc_tracked(size_t n, size_t sz);
void* hts_realloc_tracked(void* p, size_t sz);
void  hts_free_tracked(void* p);

#ifdef __cplusplus
}
#endif

#ifndef HTS_ALLOC_TRACK_NO_REDEFINE
#define malloc  hts_malloc_tracked
#define calloc  hts_calloc_tracked
#define realloc hts_realloc_tracked
#define free    hts_free_tracked
#endif

#endif
