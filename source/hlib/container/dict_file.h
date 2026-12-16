/*****************************************************************************
 * dict_file.h -- HDICT / HMSG binary container
 *****************************************************************************
 *
 * The on disk layout is byte compatible with the shipped runtime; see
 * dict_file.c for the field table and the evidence it came from.
 *
 *****************************************************************************/

#ifndef HALCONLITE_DICT_FILE_H
#define HALCONLITE_DICT_FILE_H

#include "Halcon.h"

#include "dict.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Write `dict` (a message when is_message) to `path`. */
Herror HtsDictWriteFile(HtsDict const* dict, char const* path, bool is_message);

/* Read a container; returns NULL on a malformed file. */
HtsDict* HtsDictReadFile(char const* path, bool* is_message);

/* Cheap magic test, used by the 'auto' file type. */
bool HtsFileIsContainer(char const* path, bool* is_message);

/* Resolve the file a read_* operator opens.  bin/hrun.exe tries `name` first
 * and, only when that fails, appends "."+extension unless the trailing
 * extension is already the wanted one (case insensitive, but the comparison is
 * against two literals so mixed case such as "Hmsg" does not match).  A name
 * without a dot always gets the extension appended.  Verified with:
 *   only1.hmsg present, read_message("only1")      -> ok
 *   only4 and only4.hmsg present, read "only4"     -> opens only4 (literal wins)
 *   ext.hms.hmsg present, read "ext.hms"           -> ok  (appends .hmsg)
 *   zhmsg.hmsg present, read "zhmsg"               -> ok  (appends .hmsg)
 *   dx.hms.hdict present, read_dict("dx.hms")      -> ok  (appends .hdict)
 * write_message / write_dict never append an extension. */
void HtsContainerReadPath(char const* name, char const* extension,
                          char* out, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* HALCONLITE_DICT_FILE_H */