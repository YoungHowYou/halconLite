/*****************************************************************************
 * hengine.h -- HDevelop script engine (parser + interpreter)
 *****************************************************************************
 *
 * HDevelop engine; progress is tracked in docs/PROGRESS.md. The shipped
 * hdevenginecpp links libxml2, boost and LLVM 10; none of them is available to
 * this build, so the
 * engine here is dependency free and interprets instead of JIT compiling.
 *
 * Everything the engine needs about the language comes from the shipped
 * binaries:
 *
 *   .hdev is XML                    hrun rejects a plain text script
 *   argument order = HProto T_ order confirmed with hrun -d
 *   +,-,*,/,%,>,<,>=,<=,=,#,and,or,not  map onto the tuple operators, which is
 *                                   where the operator semantics already live
 *   for leaves the loop variable at the first value that fails the test
 *                                   (for i := 1 to 3 ends with i = 4)
 *
 *****************************************************************************/

#ifndef HENGINE_H
#define HENGINE_H

#include "HalconCDefs.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct EngProgram EngProgram;
typedef struct EngEngine  EngEngine;

/* Parse a .hdev file. Returns NULL on failure and fills `err`. */
EngProgram* EngParseFile(char const* path, char* err, int err_size);

/* Like EngParseFile, but a procedure that fails to parse is dropped instead
   of failing the whole file. A .hdpl library collects dozens of procedures
   and only one of them is usually wanted, so an unsupported statement in an
   unrelated member must not make the wanted one unresolvable. */
EngProgram* EngParseFilePartial(char const* path, char* err, int err_size);

void EngFreeProgram(EngProgram* prog);

/* Number of procedures, and the name of one of them.  EngProcName was defined
 * but never declared, which is why nothing could compile hdevenginecpp from C++:
 * C++ has no implicit declaration to fall back on. */
int         EngProcCount(EngProgram const* prog);
char const* EngProcName(EngProgram const* prog, int index);

/* Does the loaded program define a procedure with this name?  hrun -t needs
 * this before it runs anything: the shipped runtime answers
 *   Error #4 in init@-1: No local procedure 'init' found in program '<name>'
 * when a threaded script has no local init or cleanup, and that check happens
 * up front rather than as a failed EngRun. */
bool EngHasProcedure(EngProgram const* prog, char const* proc_name);

/* Global control variables, for hrun -t.  The shipped engine registers ten of
 * its own (gAlphaDeselected, gDispObjOffset, ...) whether or not the script
 * mentions them, and `-t ... -d` dumps exactly those; the set, the empty
 * initial values and their order were measured (see hengine_global.c).
 *
 * EngPeekGlobalTuple borrows the value instead of copying it.  EngSetGlobalTuple
 * answers false when the name is not registered, which is how the shipped
 * runtime behaves: -D on a normal script fails with
 *   Error #21091: Access to an unknown global variable:
 * while in threaded mode -D gInfoPos=hello takes effect. */
int           EngGlobalCtrlVarCount(void);
char const*   EngGlobalCtrlVarName(int index);
Htuple const* EngPeekGlobalTuple(char const* name);

/* Process wide vectors: the declared length of `global object/tuple vector(n)`
   NAME, or 0 when no such declaration was seen. is_object, when not NULL,
   receives the declared flavour. */
void EngDeclareGlobalVector(char const* name, int is_object, int len);
int  EngGlobalVectorDim(char const* name, int* is_object);
int  EngGlobalVectorLen(char const* name, int* is_object);
void EngSetGlobalObjectVectorKeys(char const* name, Hkey const* keys, int n);
void EngSetGlobalTupleVectorTuples(char const* name, Htuple const* tups, int n);
Hkey EngGlobalVectorKey(char const* name, int index);
Htuple const* EngGlobalVectorTuple(char const* name, int index);
/* The C++ layer republished a global vector: drop the interpreter's trees. */
void EngGlobalVectorsInvalidate(void);

/* Vectors supplied for one procedure call, by formal parameter name. */
void EngSetNamedObjectVector(char const* name, Hkey const* keys, int n,
                            int dim);
void EngSetNamedTupleVector(char const* name, Htuple const* tups, int n,
                           int dim);

/* Read a vector variable back for the C++ layer (element count). */
/* Declared depth of a vector variable (0 when it is not a vector). */
int EngVectorDim(EngEngine* eng, char const* name);

int EngReadObjectVectorKeys(EngEngine* eng, char const* name, Hkey* out,
                            int cap);
int EngReadTupleVectorTuples(EngEngine* eng, char const* name, Htuple* out,
                             int cap);
bool          EngSetGlobalTuple(char const* name, Htuple const* value);

/* Lines the engine cannot compile, for hrun -P.  The shipped runtime finds
 * these while loading, so the list is available before EngRun.  kind 0 is an
 * unresolved call to an unknown name (index and name say which), kind 1 an
 * invalid line. */
int  EngBadLineCount(EngEngine* eng);
void EngBadLineAt(EngEngine* eng, int i, int* kind, int* index,
                  char const** name);

/* Create and destroy the engine that runs a parsed program.  These were used
 * without a declaration for a long time -- the C4013 implicit int return
 * truncated the pointer on x64 -- so they are declared here now that hrun spawns
 * one engine per worker thread. */
EngEngine* EngCreate(EngProgram* prog, char* err, int err_size);
void       EngDestroy(EngEngine* eng);

Herror EngRun(EngEngine* eng, char const* proc_name);
void EngRequestStop(EngEngine* eng);
void EngSetPaused(EngEngine* eng, bool paused);
bool EngStopRequested(EngEngine const* eng);

/* Value of a variable after a run. Returns false when it is undefined.
 *
 * The result is an Htuple the caller releases with F_destroy_tuple; objects are
 * reported through `object` instead and the tuple stays empty. */
bool EngGetTuple(EngEngine* eng, char const* name, Htuple* value);
bool EngGetObject(EngEngine* eng, char const* name, Hobject* object);

/* 0 = no such variable, 1 = declared but never set, 2 = set. The C++ layer has to
   tell "no such name" from "not initialised", because the shipped engine raises
   different exceptions for the two (error_handling cases 6 and 7 rely on it). */
int EngVarState(EngEngine* eng, char const* name);

/* Declare every variable of the main procedure into the frame without running a
   statement. The shipped HDevProgramCall has its variable table as soon as it is
   constructed -- error_handling reads a variable before Execute and expects the
   "declared but unset" answer, not "no such name". */
void EngPredeclareProgram(EngEngine* eng);


/* Line executed last, for diagnostics. */
int EngCurrentLine(EngEngine const* eng);
char const* EngLastProcedure(EngEngine const* eng);
bool EngInNestedProcedure(EngEngine const* eng);
int EngLastLine(EngEngine const* eng);
char const* EngLastOperator(EngEngine const* eng);

/* Diagnostic sink; defaults to stderr. */
void EngSetTrace(EngEngine* eng, bool enable);
/* hrun -P: an unresolvable statement stops the run instead of being skipped.
 * The shipped runtime catches this while loading, before any statement runs;
 * here the check sits on the execution path, so the statements before the bad
 * one still execute. */
void EngSetPedantic(EngEngine* eng, bool enable);

/* Detail of the last failure, for diagnostics. */
char const* EngLastError(EngEngine const* eng);
/* Exception[3]: the constant "LITE operator error" for an operator call, or
   the text the failing step chose.  The uncaught report prints this in front
   of "  in procedure: ...", so it has to be reachable from the host side. */
char const* EngLastDetail(EngEngine const* eng);
/* The two codes of the exception tuple: [0] is the outer code the engine
   reports, [1] the sub code of the failing step (21000 when the step had no
   sub code of its own). */
Herror EngLastCode(EngEngine const* eng);
Herror EngLastSubCode(EngEngine const* eng);

/* The text the shipped engine prints right after the line number for a failed
   operator call ("LITE operator error"), as opposed to the detail line. */
char const* EngLastShortError(EngEngine const* eng);

/* Error code to message. The engine keeps no table of its own so it stays
   dependency free; the host installs the runtime's table here. A NULL code
   makes the engine fall back to the messages it produced itself. */
typedef char const* (*EngErrorTextFn)(int code);
void EngSetErrorTextLookup(EngErrorTextFn fn);

/* Where external HDevelop procedures are searched, as a ';' separated
   directory list -- the same string the shipped hrun builds from HALCONROOT
   and its -p options before calling HDevEngine::SetProcedurePath.
 *
 * A call to a name that is neither an operator nor a procedure of the loaded
 * program is then resolved by loading <dir>/<name>.hdvp, or the *.hdpl library
 * that declares it, from the first directory of the walk that has it. A name
 * that still cannot be resolved keeps the shipped behaviour: the whole call is
 * skipped without an error. NULL or "" disables the search. */
void EngSetProcedurePath(char const* paths);

/* Seed an input variable before EngRun.
 *
 * HDevEngineCpp exposes SetInputCtrlParamObject / SetInputCtrlParamTuple, so the
 * engine has to accept values from outside as well as report them. `frame` is
 * not consulted on lookup, so a value set here is visible to the procedure that
 * EngRun starts. Both functions return false only when out of memory. */
bool EngSetTuple(EngEngine* eng, char const* name, Htuple const* value);
bool EngSetObject(EngEngine* eng, char const* name, Hobject object);

/* Drop every variable, so a second EngRun starts from a clean scope. */
void EngClearVars(EngEngine* eng);

/* Enumerate the variables in definition order, for `hrun -d`. */
int         EngVarCount(EngEngine const* eng);
char const* EngVarName(EngEngine const* eng, int index);
bool        EngVarIsObject(EngEngine const* eng, int index);
bool        EngVarIsDefined(EngEngine const* eng, int index);

/* Borrow the tuple of a control variable, for a reader that will not modify or
 * free it (hrun -d).  Unlike EngGetTuple this does NOT copy: the dump used to
 * copy and then F_destroy_tuple the copy, which through a shallow copy freed the
 * original's element block and left the whole variable table unreadable
 * (EngVarName answered garbage afterwards).  NULL when the name is unknown,
 * still undefined, or iconic. */
Htuple const* EngPeekTuple(EngEngine* eng, char const* name);

#ifdef __cplusplus
}
#endif

#endif /* HENGINE_H */