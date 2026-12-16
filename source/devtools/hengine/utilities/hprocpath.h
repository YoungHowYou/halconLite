/*****************************************************************************
 * hprocpath.h -- where external HDevelop procedures live
 *****************************************************************************
 *
 * The shipped hrun sets the engine's procedure path from the HALCONROOT
 * environment variable and its -p option, in this order (reversed from
 * hrun.exe's main, 0x1400022c0):
 *
 *   if (-p was given)          path  = <first -p>
 *                                    ; <second -p> ...      (';' = 0x3b)
 *   if (HALCONROOT is set)     path += ';' (when -p was given)
 *                              path += HALCONROOT "\procedures"
 *   SetProcedurePath (path)
 *
 * The interpreter then resolves a name that is neither an operator nor a
 * procedure of the loaded program by searching that list. Measured behaviour
 * of the shipped hrun.exe (see the CALLS note in the .c file):
 *
 *   - the script's own directory is NOT searched; a sibling .hdvp is only
 *     found when its directory appears in the procedure path
 *   - sub directories of every entry ARE searched, depth first
 *   - a flat <dir>\<name>.hdvp wins over the same file in a sub directory
 *   - a .hdpl library is found by the procedure name it contains, not by its
 *     own file name (camera_parameters.hdpl defines
 *     gen_cam_par_area_scan_division)
 *   - a name that cannot be resolved makes the call a no-op; no error is
 *     raised, not even when the file exists but fails to parse
 *
 *****************************************************************************/

#ifndef HENGINE_PROCPATH_H
#define HENGINE_PROCPATH_H

#ifdef __cplusplus
extern "C" {
#endif

#define HTS_MAX_PROC_PATH 1024

/* Find the file that defines the external procedure `name`.
 *
 * `paths` is a ';' separated directory list. Returns 1 and writes the file name
 * into `path` when a file was found, 0 otherwise. The search order is: every
 * directory of the list in order (each one depth first, direct children
 * before sub directories) looking for <name>.hdvp, and only when that fails
 * every *.hdpl of the same walk whose text declares `<procedure name="name">`.
 * */
int HtsFindProcedureFile(char const* paths, char const* name, char* path,
                         int path_size);

/* Drop both caches. The library index is built from the file system, so a test
   that writes new .hdpl files has to call this between runs. */
void HtsProcedurePathReset(void);

#ifdef __cplusplus
}
#endif

#endif /* HENGINE_PROCPATH_H */