/*****************************************************************************
 * hengine_internal.h -- AST shared by the parser and the interpreter
 *****************************************************************************/

#ifndef HENGINE_INTERNAL_H
#define HENGINE_INTERNAL_H

#include "Halcon.h"
#include "hxml.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
  EX_LIT = 1,  /* lit_kind 0 long, 1 double, 2 string */
  EX_VAR,
  EX_LIST,
  EX_UNARY,    /* op '-' or 'n' (not)                 */
  EX_BINARY,   /* op is an ENG_OP_* value             */
  EX_CALL_FN,  /* built in function, see name         */
  EX_INDEX,    /* a[b]                                */
  EX_FORMAT,   /* a $ 'spec' -- see the spec rules below */
  EX_SLICE,    /* a[b:c] -- b and c are both inclusive        */
  EX_RANGE,    /* [a:b] / [a:b:c] -- gen_sequence a .. b step c */
  EX_BRACE     /* a{i} / a{a:b} -- str_bit_select / substr     */
} EngExprKind;

/* `expr $ 'spec'` formatting.  Reverse engineered from the shipped
   bin/hrun.exe by running scripts through it (-d dumps the variables):
 *
 *   spec       := [flags]* [width] ['.' precision] [conversion]
 *   flags      := '+' | '-' | ' ' | '0' | '#'
 *   conversion := d i x X o u | f F e E g G | s
 *
 *   A spec with no conversion takes one from the *type of the operand*:
 *   long -> 'd', double -> 'g', string -> 's'.  That is why 5$'02' gives
 *   "05" (%.02d) while 5.0$'.2' gives "5" (%.2g) and 'abcdef'$'.2' gives
 *   "ab" (%.2s).
 *
 *   The conversion has to fit the operand type.  A long may also be printed
 *   with a floating conversion (5$'.2f' -> "5.00"), but a double may not use
 *   an integer one (5.5$'d' makes hrun fail) and a string accepts only 's'.
 *
 *   A tuple operand is formatted element by element, so
 *   [1,22,333]$'04d' is ["0001","0022","0333"].
 *
 *   Everything below the spec is the C library: the shipped results match
 *   MSVC printf exactly, including its round-half-away-from-zero
 *   (-2.5$'.0f' -> "-3", where round-half-even would give "-2"). */

typedef struct EngExpr
{
  EngExprKind kind;

  int     lit_kind;
  INT4_8  lit_l;
  double  lit_d;
  char*   lit_s;

  char* name;                 /* EX_VAR */

  struct EngExpr** items;     /* EX_LIST */
  int              item_count;

  int              op;        /* EX_UNARY / EX_BINARY */
  struct EngExpr*  a;         /* operand / indexed value / receiver */
  struct EngExpr*  b;         /* right operand / index / slice from */
  struct EngExpr*  c;         /* slice to                          */
  struct EngExpr** args;      /* EX_CALL_FN arguments               */
  int              argc;
} EngExpr;

/* The token kinds the parser stores in EngExpr::op. They are repeated here so
   the interpreter does not need the lexer. */
enum
{
  ENG_OP_PLUS = 100,
  ENG_OP_MINUS,
  ENG_OP_STAR,
  ENG_OP_SLASH,
  ENG_OP_PERCENT,
  ENG_OP_LT,
  ENG_OP_LE,
  ENG_OP_GT,
  ENG_OP_GE,
  ENG_OP_EQ,
  ENG_OP_NE,
  ENG_OP_AND,
  ENG_OP_OR,
  /* the element wise comparisons [==] [!=] [<] [<=] [>] [>=]: they answer a
     per element 0/1 tuple where == and friends answer one value */
  ENG_OP_BAND,
  ENG_OP_BOR,
  ENG_OP_BXOR,
  ENG_OP_EQ_ELEM,
  ENG_OP_NE_ELEM,
  ENG_OP_LT_ELEM,
  ENG_OP_LE_ELEM,
  ENG_OP_GT_ELEM,
  ENG_OP_GE_ELEM
};

typedef enum
{
  ST_COMMENT = 0,
  ST_ASSIGN,
  ST_CALL,
  ST_IF,
  ST_ELSEIF,
  ST_ELSE,
  ST_ENDIF,
  ST_FOR,
  ST_ENDFOR,
  ST_WHILE,
  ST_ENDWHILE,
  ST_REPEAT,
  ST_UNTIL,
  ST_BREAK,
  ST_CONTINUE,
  ST_RETURN,
  ST_TRY,
  ST_CATCH,
  ST_ENDTRY,
  ST_THROW,
  ST_SWITCH,
  ST_CASE,
  ST_DEFAULT,
  ST_ENDSWITCH,
  ST_NOP,
  ST_GLOBAL,   /* global object/tuple [vector(N)] NAME */
  ST_UNKNOWN
} EngStmtKind;

/* One step of a dictionary path on the left of an assignment: `D.a` holds a
   literal entry name, `D.[e]` holds an expression whose value is the key.  The
   shipped engine accepts both spellings and refuses the middle one, `D['a']`,
   with #21063 (measured). */
typedef struct EngDictKey
{
  int       is_expr; /* 0: name, 1: expr */
  char*     name;
  EngExpr*  expr;
} EngDictKey;

typedef struct EngStmt
{
  EngStmtKind kind;
  int         line;      /* 1-based line inside its procedure       */
  char*       text;      /* source line, for diagnostics            */
  char*       name;      /* assignment target / operator name       */
  char*       loop_var;  /* for                                     */
  EngExpr*    expr;      /* condition / right hand side             */
  EngExpr*    a;         /* for: from                               */
  EngExpr*    b;         /* for: to                                 */
  EngExpr*    c;         /* for: step                               */
  EngExpr**   args;      /* call arguments                          */
  int         argc;
  EngExpr*    lhs_index; /* t[i] := v   , NULL for a plain assign   */
  EngExpr*    lhs_from;  /* t[i:j] := v start, NULL when no slice   */
  EngExpr*    lhs_to;    /* t[i:j] := v end                         */
  char*       exc_var;   /* catch (X): the variable that gets the exception */
  EngDictKey* dict_path;  /* D.a.b := v / D.[k] := v -- the steps below D */
  int         dict_path_len;
  int         global_is_object; /* ST_GLOBAL: 1 object, 0 tuple          */
  int         global_dim;       /* ST_GLOBAL: 0 plain, else vector depth */
  EngExpr**   vec_idx;          /* X.at(i).at(j) := v -- the index chain */
  int         vec_idx_len;
  /* par_start[<target>] : <proc> (args) -- the shipped engine's parallel
     constructs are not operator calls: the parser splits the name into the
     output target (plain variable or .at() chain) and the procedure. */
  char*       par_target;       /* "" / NULL when par_start has no <> part */
  EngExpr**   par_idx;          /* the .at() index chain of a vector target */
  int         par_idx_len;
  char*       par_proc;         /* the procedure par_start launches */
} EngStmt;

/* One formal parameter of a user procedure. The letters match HOpSig's kinds:
   'I' input object, 'O' output object, 'i' input control, 'o' output
   control. */
typedef struct EngParam
{
  char* name;
  char  kind;
  /* <par ... dimension="n"/>: 0 is a scalar parameter, n > 0 a vector of that
     depth. use_vector_variables.hdvp declares dimension="1"/"2" parameters. */
  int   dim;
} EngParam;

typedef struct EngProc
{
  char*     name;
  int       stmt_begin;
  int       stmt_end;
  EngParam* params;
  int       param_count;
} EngProc;

/* One line the parser had to drop, kept so hrun -P can report it the way the
   shipped runtime does.  kind 0 is an unresolved call, kind 1 an invalid line;
   index is the 1-based statement number inside the procedure (comments are not
   counted), name is the unresolved call's name (NULL for kind 1). */
typedef struct EngDropped
{
  int   kind;
  int   index;
  char* name;
} EngDropped;

typedef struct EngProgram
{
  HXmlDoc*  doc;
  EngDropped* dropped;
  int         dropped_count;
  int         dropped_cap;
  EngStmt*  stmts;
  int       stmt_count;
  int       stmt_cap;
  EngProc*  procs;
  int       proc_count;
  int       proc_cap;
  int       cur_line;    /* line of the statement being parsed      */
} EngProgram;

/* parser helpers used by the interpreter and vice versa */
EngExpr*  EngParseExpression(char const* text, char* err, int err_size);
EngExpr** EngSplitArgs(char* text, int* count, char* err, int err_size);
void      EngExprFreePublic(EngExpr* e);
void      EngSetErr(char* err, int err_size, char const* text);

#ifdef __cplusplus
}
#endif

#endif /* HENGINE_INTERNAL_H */