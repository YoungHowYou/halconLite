/*****************************************************************************
 * hengine_parse.c -- lexer, expression parser and statement scanner
 *****************************************************************************
 *
 * The statement grammar is taken from real .hdev files: control flow lives in
 * the same <l> element as the operator calls, so a scan of the flattened body
 * is enough and no block tokens are needed.
 *
 * Expressions are parsed with a small precedence climbing parser over this
 * operator set, all of which map onto a tuple operator of the shipped runtime
 * (tools/probe_gaps.py records where an expression is not accepted at all):
 *
 *   unary   -  not
 *   * / %   and
 *   + -     or
 *   < <= > >= = #
 *
 *****************************************************************************/

#include <stdio.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "hengine.h"
#include "hengine_internal.h"

/* --------------------------------------------------------------- utilities */

static char* EngDup(char const* s)
{
  size_t n;
  char*  p;

  if (s == NULL)
    return NULL;
  n = strlen(s) + 1;
  p = (char*)malloc(n);
  if (p != NULL)
    memcpy(p, s, n);
  return p;
}

static char* EngDupN(char const* s, int len)
{
  char* p = (char*)malloc((size_t)len + 1);

  if (p == NULL)
    return NULL;
  memcpy(p, s, (size_t)len);
  p[len] = '\0';
  return p;
}

void EngSetErr(char* err, int err_size, char const* text)
{
  if (err != NULL && err_size > 0)
  {
    strncpy(err, text, (size_t)err_size - 1);
    err[err_size - 1] = '\0';
  }
}

/* ---------------------------------------------------------------- lexer */

typedef enum
{
  TK_END = 0,
  TK_LONG,
  TK_DOUBLE,
  TK_STRING,
  TK_NAME,
  TK_PLUS,
  TK_MINUS,
  TK_STAR,
  TK_SLASH,
  TK_PERCENT,
  TK_LPAREN,
  TK_RPAREN,
  TK_LBRACKET,
  TK_RBRACKET,
  TK_LBRACE,
  TK_RBRACE,
  TK_DOT,
  TK_COMMA,
  TK_LT,
  TK_LE,
  TK_GT,
  TK_GE,
  TK_EQ,
  TK_NE,
  TK_NOT,
  TK_AND,
  TK_OR,
  TK_BAND, /* 7 band 3 -- binds tighter than and/or, looser than a comparison */
  TK_BOR,
  TK_BXOR,
  TK_PIPE,   /* |t|, the tuple length; the only use of '|' in HDevelop */
  TK_DOLLAR, /* the formatting operator of `expr $ 'spec'`            */
  TK_COLON,  /* the range separator of `t[a:b]`                       */
  TK_ELEM_CMP, /* [==] [!=] [<] [<=] [>] [>=]; op code kept in EngTok::l */
  TK_BAD
} EngTokKind;

typedef struct
{
  EngTokKind kind;
  INT4_8     l;
  double     d;
  char*      s;      /* owned for TK_STRING / TK_NAME */
  int        pos;
} EngTok;

typedef struct
{
  char const* src;
  int         len;
  int         pos;
  char        err[160];
} EngLex;

static void EngLexInit(EngLex* lx, char const* src)
{
  lx->src = src;
  lx->len = (int)strlen(src);
  lx->pos = 0;
  lx->err[0] = '\0';
}

static bool EngLexIsIdentStart(char c)
{
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool EngLexIsIdentChar(char c)
{
  return EngLexIsIdentStart(c) || (c >= '0' && c <= '9');
}

static bool EngLexIsDigit(char c) { return c >= '0' && c <= '9'; }

static void EngLexSkip(EngLex* lx)
{
  while (lx->pos < lx->len)
  {
    char c = lx->src[lx->pos];
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
    {
      lx->pos++;
      continue;
    }
    break;
  }
}

static bool EngLexString(EngLex* lx, EngTok* tok)
{
  /* HDevelop uses single quotes; a doubled quote inside is an escaped quote */
  int  start = lx->pos + 1;
  int  i     = start;
  int    n     = 0;
  char*  buf   = (char*)malloc((size_t)(lx->len - start) + 1);

  if (buf == NULL)
    return false;
  while (i < lx->len)
  {
    if (lx->src[i] == '\'')
      break;
    /* The escapes are the C ones. Measured through strlen/ord on
       bin/hrun.exe: \\ \' \" are literal, \n \t \r \a \b \f \v are the
       control codes, \xHH is hexadecimal and \ooo is octal ('\101' is 'A').
       An unknown escape rejects the whole line ('\q' does), and a doubled
       quote is *not* an escape -- 'don''t' is the two literals 'don' and 't'
       and concatenates to "dont". */
    if (lx->src[i] == '\\' && i + 1 < lx->len)
    {
      char e = lx->src[i + 1];

      switch (e)
      {
        case '\\': buf[n++] = '\\'; i += 2; continue;
        case '\'': buf[n++] = '\''; i += 2; continue;
        case '"':  buf[n++] = '"';  i += 2; continue;
        case 'n':  buf[n++] = '\n'; i += 2; continue;
        case 't':  buf[n++] = '\t'; i += 2; continue;
        case 'r':  buf[n++] = '\r'; i += 2; continue;
        case 'a':  buf[n++] = '\a'; i += 2; continue;
        case 'b':  buf[n++] = '\b'; i += 2; continue;
        case 'f':  buf[n++] = '\f'; i += 2; continue;
        case 'v':  buf[n++] = '\v'; i += 2; continue;
        case 'x':
        {
          int v = 0;
          int k = 0;

          i += 2;
          while (k < 2 && i < lx->len &&
                 isxdigit((unsigned char)lx->src[i]))
          {
            char d = lx->src[i];

            v = v * 16 + (d <= '9' ? d - '0'
                                   : (d | 0x20) - 'a' + 10);
            i++;
            k++;
          }
          if (k == 0)
          {
            free(buf);
            strcpy(lx->err, "invalid \\x escape in string literal");
            lx->pos = lx->len;
            tok->kind = TK_BAD;
            return false;
          }
          buf[n++] = (char)v;
          continue;
        }
        default:
          if (e >= '0' && e <= '7')
          {
            int v = 0;
            int k = 0;

            i += 1;
            while (k < 3 && i < lx->len && lx->src[i] >= '0' &&
                   lx->src[i] <= '7')
            {
              v = v * 8 + (lx->src[i] - '0');
              i++;
              k++;
            }
            buf[n++] = (char)v;
            continue;
          }
          free(buf);
          snprintf(lx->err, sizeof(lx->err),
                   "invalid escape sequence \\%c in string literal", e);
          lx->pos = lx->len;
          tok->kind = TK_BAD;
          return false;
      }
    }
    buf[n++] = lx->src[i++];
  }
  if (i >= lx->len)
  {
    free(buf);
    strcpy(lx->err, "unterminated string literal");
    lx->pos = lx->len;
    tok->kind = TK_BAD;
    return false;
  }
  buf[n] = '\0';
  lx->pos = i + 1;
  tok->kind = TK_STRING;
  tok->s    = buf;
  return true;
}

static bool EngLexNumber(EngLex* lx, EngTok* tok)
{
  int  start = lx->pos;
  int  i     = start;
  bool is_real = false;
  char tmp[64];
  int  n;

  /* 0x8336 is the hexadecimal spelling of an integer (measured: tuple_chr
     (0x8336) gives the character, 0x10 is 16). */
  if (i + 1 < lx->len && lx->src[i] == '0' &&
      (lx->src[i + 1] == 'x' || lx->src[i + 1] == 'X'))
  {
    int j = i + 2;

    while (j < lx->len && ((lx->src[j] >= '0' && lx->src[j] <= '9') ||
                           (lx->src[j] >= 'a' && lx->src[j] <= 'f') ||
                           (lx->src[j] >= 'A' && lx->src[j] <= 'F')))
      j++;
    if (j > i + 2)
    {
      lx->pos   = j;
      tok->kind = TK_LONG;
      tok->l    = (INT4_8)strtoll(lx->src + start, NULL, 16);
      return true;
    }
  }
  /* HDevelop also writes a real without its integer part: .5, -.25, .001.
     The caller only enters here for a '.' that is followed by a digit, so a
     bare '.' stays the member operator of D.a. */
  if (i < lx->len && lx->src[i] == '.')
  {
    is_real = true;
    i++;
    while (i < lx->len && EngLexIsDigit(lx->src[i]))
      i++;
  }
  else
  {
    while (i < lx->len && EngLexIsDigit(lx->src[i]))
      i++;
    if (i < lx->len && lx->src[i] == '.')
    {
      /* 5. and 5.25 are both real */
      is_real = true;
      i++;
      while (i < lx->len && EngLexIsDigit(lx->src[i]))
        i++;
    }
  }
  if (i < lx->len && (lx->src[i] == 'e' || lx->src[i] == 'E'))
  {
    int j = i + 1;
    if (j < lx->len && (lx->src[j] == '+' || lx->src[j] == '-'))
      j++;
    if (j < lx->len && EngLexIsDigit(lx->src[j]))
    {
      while (j < lx->len && EngLexIsDigit(lx->src[j]))
        j++;
      is_real = true;
      i = j;
    }
  }
  n = i - start;
  if (n <= 0 || n >= (int)sizeof(tmp))
  {
    strcpy(lx->err, "number literal too long");
    tok->kind = TK_BAD;
    return false;
  }
  memcpy(tmp, lx->src + start, (size_t)n);
  tmp[n] = '\0';
  lx->pos = i;
  if (is_real)
  {
    tok->kind = TK_DOUBLE;
    tok->d    = strtod(tmp, NULL);
  }
  else
  {
    tok->kind = TK_LONG;
    tok->l    = (INT4_8)strtoll(tmp, NULL, 10);
  }
  return true;
}

static bool EngLexNext(EngLex* lx, EngTok* tok)
{
  char c;

  memset(tok, 0, sizeof(*tok));
  EngLexSkip(lx);
  tok->pos = lx->pos;
  if (lx->pos >= lx->len)
  {
    tok->kind = TK_END;
    return true;
  }
  c = lx->src[lx->pos];

  if (EngLexIsDigit(c) ||
      (c == '.' && lx->pos + 1 < lx->len && EngLexIsDigit(lx->src[lx->pos + 1])))
    return EngLexNumber(lx, tok);
  if (c == '\'')
    return EngLexString(lx, tok);
  if (EngLexIsIdentStart(c))
  {
    int start = lx->pos;
    while (lx->pos < lx->len && EngLexIsIdentChar(lx->src[lx->pos]))
      lx->pos++;
    tok->s = EngDupN(lx->src + start, lx->pos - start);
    if (tok->s == NULL)
      return false;
    if (strcmp(tok->s, "and") == 0)
      tok->kind = TK_AND;
    else if (strcmp(tok->s, "or") == 0)
      tok->kind = TK_OR;
    else if (strcmp(tok->s, "not") == 0)
      tok->kind = TK_NOT;
    else if (strcmp(tok->s, "band") == 0)
      tok->kind = TK_BAND;
    else if (strcmp(tok->s, "bor") == 0)
      tok->kind = TK_BOR;
    else if (strcmp(tok->s, "bxor") == 0)
      tok->kind = TK_BXOR;
    /* true and false are the integers 1 and 0, not variable names: measured
       with bin/hrun.exe, type_elem(true) is 1 and false + 1 is 1. */
    else if (strcmp(tok->s, "true") == 0)
    {
      tok->kind = TK_LONG;
      tok->l    = 1;
      free(tok->s);
      tok->s = NULL;
    }
    else if (strcmp(tok->s, "false") == 0)
    {
      tok->kind = TK_LONG;
      tok->l    = 0;
      free(tok->s);
      tok->s = NULL;
    }
    else
      tok->kind = TK_NAME;
    return true;
  }

  lx->pos++;
  switch (c)
  {
    case '+': tok->kind = TK_PLUS;     return true;
    case '-': tok->kind = TK_MINUS;    return true;
    case '*': tok->kind = TK_STAR;     return true;
    case '/': tok->kind = TK_SLASH;    return true;
    case '%': tok->kind = TK_PERCENT;  return true;
    case '(': tok->kind = TK_LPAREN;   return true;
    case ')': tok->kind = TK_RPAREN;   return true;
    case '[':
    {
      /* The element wise comparisons.  HDevelop writes them in brackets so the
         reader sees that the result is a tuple: [1,2,3] [==] 2 is [0,1,0]
         while [1,2,3] == 2 is the single 0 (measured on bin/hrun.exe). */
      int save = lx->pos; /* already past the '[' */
      int op   = 0;

      if (save + 1 < lx->len)
      {
        char a = lx->src[save];
        char b = lx->src[save + 1];

        if (a == '=' && b == '=')
        {
          op = ENG_OP_EQ_ELEM;
          save += 2;
        }
        else if (a == '!' && b == '=')
        {
          op = ENG_OP_NE_ELEM;
          save += 2;
        }
        else if (a == '<' && b == '=')
        {
          op = ENG_OP_LE_ELEM;
          save += 2;
        }
        else if (a == '>' && b == '=')
        {
          op = ENG_OP_GE_ELEM;
          save += 2;
        }
        else if (a == '<')
        {
          op = ENG_OP_LT_ELEM;
          save += 1;
        }
        else if (a == '>')
        {
          op = ENG_OP_GT_ELEM;
          save += 1;
        }
      }
      if (op != 0 && save < lx->len && lx->src[save] == ']')
      {
        tok->kind = TK_ELEM_CMP;
        tok->l    = op;
        lx->pos   = save + 1;
        return true;
      }
      tok->kind = TK_LBRACKET;
      return true;
    }
    case ']': tok->kind = TK_RBRACKET; return true;
    case '|': tok->kind = TK_PIPE;     return true;
    case '$': tok->kind = TK_DOLLAR;   return true;
    case ':': tok->kind = TK_COLON;    return true;
    case '{': tok->kind = TK_LBRACE;   return true;
    case '}': tok->kind = TK_RBRACE;   return true;
    case '.': tok->kind = TK_DOT;      return true;
    case ',': tok->kind = TK_COMMA;    return true;
    case '<':
      if (lx->pos < lx->len && lx->src[lx->pos] == '=')
      {
        lx->pos++;
        tok->kind = TK_LE;
      }
      else
        tok->kind = TK_LT;
      return true;
    case '>':
      if (lx->pos < lx->len && lx->src[lx->pos] == '=')
      {
        lx->pos++;
        tok->kind = TK_GE;
      }
      else
        tok->kind = TK_GT;
      return true;
    case '=':
      if (lx->pos < lx->len && lx->src[lx->pos] == '=')
        lx->pos++;
      tok->kind = TK_EQ;
      return true;
    case '#':
      tok->kind = TK_NE;
      return true;
    case '!':
      /* HDevelop writes inequality as both '#' and '!='; the shipped
         procedures use the latter (`if (I != -1)` in get_cam_par_data). */
      if (lx->pos < lx->len && lx->src[lx->pos] == '=')
      {
        lx->pos++;
        tok->kind = TK_NE;
      }
      else
        tok->kind = TK_BAD;
      return true;
    default:
      tok->kind = TK_BAD;
      return true;
  }
}

/* ----------------------------------------------------------- expressions */

static void EngExprFree(EngExpr* e);
static EngExpr* EngParseExprPrec(EngLex* lx, EngTok* tok, int min_prec);

static EngExpr* EngExprNew(EngExprKind kind)
{
  EngExpr* e = (EngExpr*)calloc(1, sizeof(EngExpr));

  if (e != NULL)
    e->kind = kind;
  return e;
}

void EngExprFreePublic(EngExpr* e) { EngExprFree(e); }

static void EngExprFree(EngExpr* e)
{
  int i;

  if (e == NULL)
    return;
  free(e->name);
  free(e->lit_s);
  for (i = 0; i < e->item_count; i++)
    EngExprFree(e->items[i]);
  free(e->items);
  for (i = 0; i < e->argc; i++)
    EngExprFree(e->args[i]);
  free(e->args);
  EngExprFree(e->a);
  EngExprFree(e->b);
  EngExprFree(e->c);
  free(e);
}

/* Map a lexer token onto the stable EngExpr::op code the interpreter uses. */
static int EngStoreOp(EngTokKind k)
{
  switch (k)
  {
    case TK_PLUS:    return ENG_OP_PLUS;
    case TK_MINUS:   return ENG_OP_MINUS;
    case TK_STAR:    return ENG_OP_STAR;
    case TK_SLASH:   return ENG_OP_SLASH;
    case TK_PERCENT: return ENG_OP_PERCENT;
    case TK_LT:      return ENG_OP_LT;
    case TK_LE:      return ENG_OP_LE;
    case TK_GT:      return ENG_OP_GT;
    case TK_GE:      return ENG_OP_GE;
    case TK_EQ:      return ENG_OP_EQ;
    case TK_NE:      return ENG_OP_NE;
    case TK_AND:     return ENG_OP_AND;
    case TK_OR:      return ENG_OP_OR;
    case TK_BAND:    return ENG_OP_BAND;
    case TK_BOR:     return ENG_OP_BOR;
    case TK_BXOR:    return ENG_OP_BXOR;
    default:         return 0;
  }
}

/* binary operator precedence, 0 when the token is not a binary operator */

/* Precedence, measured against the shipped hrun: `1 band 2 + 3` is
   1 band 5, `1 band 3 == 1` is 1 band (3 == 1), and `1 and 2 band 3` is
   1 and (2 band 3) -- so the bit operators sit between and/or and a
   comparison. */
static int EngBinPrec(EngTokKind k)
{
  switch (k)
  {
    case TK_OR:      return 1;
    case TK_AND:     return 2;
    case TK_BAND:
    case TK_BOR:
    case TK_BXOR:    return 3;
    case TK_LT:
    case TK_LE:
    case TK_GT:
    case TK_GE:
    case TK_EQ:
    case TK_NE:
    case TK_ELEM_CMP: return 4;
    case TK_PLUS:
    case TK_MINUS:   return 5;
    case TK_STAR:
    case TK_SLASH:
    case TK_PERCENT: return 6;
    default:         return 0;
  }
}

static bool EngExpect(EngLex* lx, EngTok* tok, EngTokKind kind,
                      char const* what)
{
  EngTok next;

  if (!EngLexNext(lx, &next))
    return false;
  if (next.kind != kind)
  {
    snprintf(lx->err, sizeof(lx->err), "expected %s", what);
    free(next.s);
    return false;
  }
  *tok = next;
  return true;
}

/* The parser keeps one invariant: *tok is always the next unread token. A
   function consumes the tokens it needs and leaves the following one in *tok,
   which is why the caller never has to re-scan. */

/* Parse a comma separated expression list terminated by `close`. */
static bool EngParseList(EngLex* lx, EngTok* tok, EngTokKind close,
                         EngExpr*** out_items, int* out_count)
{
  int       cap   = 0;
  int       count = 0;
  EngExpr** items = NULL;

  *out_items = NULL;
  *out_count = 0;

  if (tok->kind == close)
  {
    free(tok->s);
    tok->s = NULL;
    if (!EngLexNext(lx, tok))
      return false;
    *out_items = (EngExpr**)calloc(1, sizeof(EngExpr*));
    return *out_items != NULL;
  }

  for (;;)
  {
    EngExpr* item = EngParseExprPrec(lx, tok, 0);
    if (item == NULL)
      goto fail;
    if (count >= cap)
    {
      int       cap2 = cap == 0 ? 4 : cap * 2;
      EngExpr** grown =
          (EngExpr**)realloc(items, (size_t)cap2 * sizeof(EngExpr*));
      if (grown == NULL)
      {
        EngExprFree(item);
        goto fail;
      }
      items = grown;
      cap   = cap2;
    }
    items[count++] = item;

    if (tok->kind == TK_COMMA)
    {
      free(tok->s);
      tok->s = NULL;
      if (!EngLexNext(lx, tok))
        goto fail;
      continue;
    }
    if (tok->kind == close)
    {
      free(tok->s);
      tok->s = NULL;
      if (!EngLexNext(lx, tok))
        goto fail;
      break;
    }
    snprintf(lx->err, sizeof(lx->err), "expected ',' or '%c'",
             close == TK_RPAREN ? ')' : ']');
    goto fail;
  }

  *out_items = items;
  *out_count = count;
  return true;

fail:
  {
    int k;
    for (k = 0; k < count; k++)
      EngExprFree(items[k]);
  }
  free(items);
  return false;
}

static EngExpr* EngParseExprPrec(EngLex* lx, EngTok* tok, int min_prec);

static EngExpr* EngParsePrimary(EngLex* lx, EngTok* tok)
{
  EngExpr*   e     = NULL;
  EngTokKind kind  = tok->kind;

  switch (kind)
  {
    case TK_LONG:
      e = EngExprNew(EX_LIT);
      if (e != NULL)
      {
        e->lit_kind = 0;
        e->lit_l    = tok->l;
      }
      if (!EngLexNext(lx, tok))
      {
        EngExprFree(e);
        return NULL;
      }
      break;
    case TK_DOUBLE:
      e = EngExprNew(EX_LIT);
      if (e != NULL)
      {
        e->lit_kind = 1;
        e->lit_d    = tok->d;
      }
      if (!EngLexNext(lx, tok))
      {
        EngExprFree(e);
        return NULL;
      }
      break;
    case TK_STRING:
      e = EngExprNew(EX_LIT);
      if (e != NULL)
      {
        char*  buf = EngDup(tok->s != NULL ? tok->s : "");
        size_t len = buf != NULL ? strlen(buf) : 0;

        e->lit_kind = 2;
        if (!EngLexNext(lx, tok))
        {
          free(buf);
          EngExprFree(e);
          return NULL;
        }
        /* Adjacent string literals concatenate. The shipped engine reads
           'ab' 'cd' as "abcd", and because a doubled quote is not an escape
           'don''t' is 'don' followed by 't', which is "dont". */
        while (buf != NULL && tok->kind == TK_STRING)
        {
          char const* add  = tok->s != NULL ? tok->s : "";
          size_t      alen = strlen(add);
          char*       nb   = (char*)realloc(buf, len + alen + 1);

          if (nb == NULL)
            break;
          buf = nb;
          memcpy(buf + len, add, alen + 1);
          len += alen;
          if (!EngLexNext(lx, tok))
            break;
        }
        e->lit_s = buf;
      }
      break;
    case TK_NAME:
      e = EngExprNew(EX_VAR);
      if (e != NULL)
        e->name = EngDup(tok->s != NULL ? tok->s : "");
      if (!EngLexNext(lx, tok))
      {
        EngExprFree(e);
        return NULL;
      }
      /* `dict{}` is the only literal form the shipped engine accepts; a form
         with entries makes it drop the whole line (handled in EngClassify) */
      if (e != NULL && e->name != NULL && strcmp(e->name, "dict") == 0 &&
          tok->kind == TK_LBRACE)
      {
        EngExpr* call;

        free(tok->s);
        tok->s = NULL;
        if (!EngLexNext(lx, tok))
        {
          EngExprFree(e);
          return NULL;
        }
        if (tok->kind != TK_RBRACE)
        {
          snprintf(lx->err, sizeof(lx->err), "only dict{} is a literal");
          EngExprFree(e);
          return NULL;
        }
        free(tok->s);
        tok->s = NULL;
        if (!EngLexNext(lx, tok))
        {
          EngExprFree(e);
          return NULL;
        }
        EngExprFree(e);
        call = EngExprNew(EX_CALL_FN);
        if (call == NULL)
          return NULL;
        call->name = EngDup("create_dict");
        if (call->name == NULL)
        {
          free(call);
          return NULL;
        }
        e = call;
      }
      break;
    case TK_PIPE:
    {
      /* |expr| is the number of elements of a tuple, i.e. tuple_length. The
         shipped procedures use it heavily (tuple_shuffle: `sort_index
         (rand (|Tuple|))`), and it parses to the same built in the rest of the
         interpreter already calls. */
      EngExpr* operand;
      EngExpr* call;

      if (!EngLexNext(lx, tok))
        return NULL;
      operand = EngParseExprPrec(lx, tok, 0);
      if (operand == NULL)
        return NULL;
      if (tok->kind != TK_PIPE)
      {
        snprintf(lx->err, sizeof(lx->err), "expected '|' to close |tuple|");
        EngExprFree(operand);
        return NULL;
      }
      free(tok->s);
      tok->s = NULL;
      if (!EngLexNext(lx, tok))
      {
        EngExprFree(operand);
        return NULL;
      }
      call = EngExprNew(EX_CALL_FN);
      if (call == NULL)
      {
        EngExprFree(operand);
        return NULL;
      }
      call->args = (EngExpr**)calloc(1, sizeof(EngExpr*));
      if (call->args == NULL)
      {
        free(call);
        EngExprFree(operand);
        return NULL;
      }
      call->name    = EngDup("tuple_length");
      call->args[0] = operand;
      call->argc    = 1;
      e             = call;
      break;
    }
    case TK_MINUS:
    case TK_NOT:
    {
      EngExpr* operand;
      if (!EngLexNext(lx, tok))
        return NULL;
      operand = EngParsePrimary(lx, tok);
      if (operand == NULL)
        return NULL;
      e = EngExprNew(EX_UNARY);
      if (e == NULL)
      {
        EngExprFree(operand);
        return NULL;
      }
      e->a  = operand;
      e->op = (kind == TK_NOT) ? 'n' : '-';
      break;
    }
    case TK_LPAREN:
    {
      EngExpr** items = NULL;
      int       count = 0;
      if (!EngLexNext(lx, tok))
        return NULL;
      if (!EngParseList(lx, tok, TK_RPAREN, &items, &count))
        return NULL;
      if (count != 1)
      {
        snprintf(lx->err, sizeof(lx->err), "expected one expression");
        {
          int k;
          for (k = 0; k < count; k++)
            EngExprFree(items[k]);
        }
        free(items);
        return NULL;
      }
      e = items[0];
      free(items);
      break;
    }
    case TK_LBRACKET:
    {
      EngExpr** items = NULL;
      int       count = 0;
      int       range_saved = lx->pos;

      if (!EngLexNext(lx, tok))
        return NULL;
      {
        /* `[a:b]` builds the integer sequence a .. b; anything else is the
           ordinary list literal.  A reversed range is the empty tuple and a
           one element range is that scalar, both measured on the shipped
           hrun; a range may not be mixed with commas into one literal. */
        EngExpr* lo = EngParseExprPrec(lx, tok, 0);

        if (lo != NULL && tok->kind == TK_COLON)
        {
          EngExpr* mid  = NULL; /* [a:b] gives the `to`, [a:b:c] the `step` */
          EngExpr* hi_e = NULL;
          EngExpr* rng;

          if (!EngLexNext(lx, tok))
          {
            EngExprFree(lo);
            return NULL;
          }
          if (tok->kind != TK_RBRACKET)
          {
            mid = EngParseExprPrec(lx, tok, 0);
            if (mid == NULL)
            {
              EngExprFree(lo);
              return NULL;
            }
          }
          if (tok->kind == TK_COLON)
          {
            /* [from:step:to]; the shipped engine lowers it to
               gen_sequence (from, to, step) -- measured on bin/hrun.exe, a
               step of 0 reports "Wrong value of control parameter 3" of
               gen_sequence.  The step may be real and may be negative. */
            if (!EngLexNext(lx, tok))
            {
              EngExprFree(mid);
              EngExprFree(lo);
              return NULL;
            }
            if (tok->kind != TK_RBRACKET)
            {
              hi_e = EngParseExprPrec(lx, tok, 0);
              if (hi_e == NULL)
              {
                EngExprFree(mid);
                EngExprFree(lo);
                return NULL;
              }
            }
          }
          else
          {
            hi_e = mid;
            mid  = NULL;
          }
          if (tok->kind != TK_RBRACKET)
          {
            snprintf(lx->err, sizeof(lx->err), "expected ']' to close %s",
                     mid != NULL ? "[a:b:c]" : "[a:b]");
            EngExprFree(hi_e);
            EngExprFree(mid);
            EngExprFree(lo);
            return NULL;
          }
          free(tok->s);
          tok->s = NULL;
          if (!EngLexNext(lx, tok))
          {
            EngExprFree(hi_e);
            EngExprFree(mid);
            EngExprFree(lo);
            return NULL;
          }
          rng = EngExprNew(EX_RANGE);
          if (rng == NULL)
          {
            EngExprFree(hi_e);
            EngExprFree(mid);
            EngExprFree(lo);
            return NULL;
          }
          rng->a = lo;
          rng->b = hi_e;
          rng->c = mid;
          e      = rng;
          break;
        }
        EngExprFree(lo);
        free(tok->s);
        tok->s = NULL;
        lx->pos = range_saved;
        if (!EngLexNext(lx, tok))
          return NULL;
      }
      if (!EngParseList(lx, tok, TK_RBRACKET, &items, &count))
        return NULL;
      e = EngExprNew(EX_LIST);
      if (e == NULL)
      {
        int k;
        for (k = 0; k < count; k++)
          EngExprFree(items[k]);
        free(items);
        return NULL;
      }
      e->items      = items;
      e->item_count = count;
      break;
    }
    default:
      snprintf(lx->err, sizeof(lx->err), "unexpected token in expression");
      return NULL;
  }

  if (e == NULL)
    return NULL;

  /* Postfix: function call `f(a, b)` and element access `t[i]`. */
  for (;;)
  {
    if (tok->kind == TK_LPAREN)
    {
      EngExpr** args = NULL;
      int       argc = 0;
      EngExpr*  call;

      free(tok->s);
      tok->s = NULL;
      if (!EngLexNext(lx, tok))
      {
        EngExprFree(e);
        return NULL;
      }
      if (!EngParseList(lx, tok, TK_RPAREN, &args, &argc))
      {
        EngExprFree(e);
        return NULL;
      }
      call = EngExprNew(EX_CALL_FN);
      if (call == NULL)
      {
        int k;
        for (k = 0; k < argc; k++)
          EngExprFree(args[k]);
        free(args);
        EngExprFree(e);
        return NULL;
      }
      if (e->kind == EX_VAR)
      {
        call->name = e->name;
        e->name    = NULL;
        EngExprFree(e);
      }
      else
      {
        free(call);
        EngExprFree(e);
        snprintf(lx->err, sizeof(lx->err), "not a function name");
        return NULL;
      }
      call->args = args;
      call->argc = argc;
      e          = call;
      continue;
    }
    if (tok->kind == TK_DOT)
    {
      EngExpr* call;
      EngExpr* key;

      free(tok->s);
      tok->s = NULL;
      if (!EngLexNext(lx, tok))
      {
        EngExprFree(e);
        return NULL;
      }
      if (tok->kind == TK_LBRACKET)
      {
        /* D.[Expr]: the key is an arbitrary expression, so `D.[K]`,
           `D.['a'+'b']` and `D.[[k1,k2]]` all work.  The engine evaluates it
           and hands the result to get_dict_tuple untouched, which is why an
           out of range key type still fails inside that operator. */
        free(tok->s);
        tok->s = NULL;
        if (!EngLexNext(lx, tok))
        {
          EngExprFree(e);
          return NULL;
        }
        key = EngParseExprPrec(lx, tok, 0);
        if (key == NULL)
        {
          EngExprFree(e);
          return NULL;
        }
        if (tok->kind != TK_RBRACKET)
        {
          snprintf(lx->err, sizeof(lx->err), "expected ']' to close D.[key]");
          EngExprFree(key);
          EngExprFree(e);
          return NULL;
        }
        free(tok->s);
        tok->s = NULL;
        if (!EngLexNext(lx, tok))
        {
          EngExprFree(key);
          EngExprFree(e);
          return NULL;
        }
      }
      else if (tok->kind == TK_NAME)
      {
        char* member = EngDup(tok->s != NULL ? tok->s : "");

        free(tok->s);
        tok->s = NULL;
        if (!EngLexNext(lx, tok))
        {
          free(member);
          EngExprFree(e);
          return NULL;
        }
        /* Vector member functions. use_vector_variables.hdvp calls
           InputObjectVector.length() and .at(I) on the vector parameters, and
           the parser previously read the '.' as a dictionary access, which made
           the whole procedure file fail to load. */
        if (tok->kind == TK_LPAREN)
        {
          EngExpr** margs = NULL;
          int       margc = 0;
          EngExpr*  mcall;
          bool      is_len = member != NULL && _stricmp(member, "length") == 0;
          bool      is_at  = member != NULL && _stricmp(member, "at") == 0;

          if (!is_len && !is_at)
          {
            snprintf(lx->err, sizeof(lx->err),
                     "unsupported member function '%s'",
                     member != NULL ? member : "?");
            free(member);
            EngExprFree(e);
            return NULL;
          }
          free(tok->s);
          tok->s = NULL;
          if (!EngLexNext(lx, tok))
          {
            free(member);
            EngExprFree(e);
            return NULL;
          }
          if (!EngParseList(lx, tok, TK_RPAREN, &margs, &margc))
          {
            free(member);
            EngExprFree(e);
            return NULL;
          }
          mcall = EngExprNew(EX_CALL_FN);
          if (mcall == NULL)
          {
            int k;

            for (k = 0; k < margc; k++)
              EngExprFree(margs[k]);
            free(margs);
            free(member);
            EngExprFree(e);
            return NULL;
          }
          mcall->name    = EngDup(is_len ? "_vec_length" : "_vec_at");
          mcall->args    = (EngExpr**)calloc((size_t)margc + 1,
                                             sizeof(EngExpr*));
          if (mcall->args == NULL)
          {
            int k;

            for (k = 0; k < margc; k++)
              EngExprFree(margs[k]);
            free(margs);
            free(mcall);
            free(member);
            EngExprFree(e);
            return NULL;
          }
          mcall->args[0] = e;
          {
            int k;

            for (k = 0; k < margc; k++)
              mcall->args[k + 1] = margs[k];
          }
          mcall->argc = margc + 1;
          free(margs);
          free(member);
          e = mcall;
          continue;
        }
        key = EngExprNew(EX_LIT);
        if (key == NULL)
        {
          free(member);
          EngExprFree(e);
          return NULL;
        }
        key->lit_kind = 2;
        key->lit_s    = member;
      }
      else
      {
        snprintf(lx->err, sizeof(lx->err), "a field name is expected after '.'");
        EngExprFree(e);
        return NULL;
      }
      call = EngExprNew(EX_CALL_FN);
      if (call == NULL)
      {
        EngExprFree(e);
        EngExprFree(key);
        return NULL;
      }
      call->args = (EngExpr**)calloc(2, sizeof(EngExpr*));
      if (call->args == NULL)
      {
        free(call);
        EngExprFree(e);
        EngExprFree(key);
        return NULL;
      }
      call->name    = EngDup("_dict_get");
      call->args[0] = e;
      call->args[1] = key;
      call->argc    = 2;
      e             = call;
      continue;
    }
    if (tok->kind == TK_LBRACKET)
    {
      EngExpr** idx  = NULL;
      int       nidx = 0;
      EngExpr*  index;
      int       k;
      int       saved = 0;

      free(tok->s);
      tok->s = NULL;
      /* remembered before the next token is read, so rewinding really lands
         on the first token inside the brackets */
      saved = lx->pos;
      if (!EngLexNext(lx, tok))
      {
        EngExprFree(e);
        return NULL;
      }
      {
        /* `t[a:b]` is a range, `t[a]` and `t[[i,j]]` are selects.  The range
           is tried first and the lexer is rewound when the ':' is absent,
           because one expression parse cannot tell the two apart up front. */
        EngExpr* from = EngParseExprPrec(lx, tok, 0);

        if (from != NULL && tok->kind == TK_COLON)
        {
          EngExpr* to    = NULL;
          EngExpr* slice;

          if (!EngLexNext(lx, tok))
          {
            EngExprFree(from);
            EngExprFree(e);
            return NULL;
          }
          if (tok->kind != TK_RBRACKET)
          {
            to = EngParseExprPrec(lx, tok, 0);
            if (to == NULL)
            {
              EngExprFree(from);
              EngExprFree(e);
              return NULL;
            }
          }
          if (tok->kind != TK_RBRACKET)
          {
            snprintf(lx->err, sizeof(lx->err), "expected ']' to close t[a:b]");
            EngExprFree(to);
            EngExprFree(from);
            EngExprFree(e);
            return NULL;
          }
          free(tok->s);
          tok->s = NULL;
          if (!EngLexNext(lx, tok))
          {
            EngExprFree(to);
            EngExprFree(from);
            EngExprFree(e);
            return NULL;
          }
          slice = EngExprNew(EX_SLICE);
          if (slice == NULL)
          {
            EngExprFree(to);
            EngExprFree(from);
            EngExprFree(e);
            return NULL;
          }
          slice->a = e;
          slice->b = from;
          slice->c = to;
          e = slice;
          continue;
        }
        EngExprFree(from);
        free(tok->s);
        tok->s = NULL;
        lx->pos = saved;
        if (!EngLexNext(lx, tok))
        {
          EngExprFree(e);
          return NULL;
        }
      }
      if (!EngParseList(lx, tok, TK_RBRACKET, &idx, &nidx))
      {
        EngExprFree(e);
        return NULL;
      }
      if (nidx != 1)
      {
        snprintf(lx->err, sizeof(lx->err), "one index expected");
        for (k = 0; k < nidx; k++)
          EngExprFree(idx[k]);
        free(idx);
        EngExprFree(e);
        return NULL;
      }
      index = EngExprNew(EX_INDEX);
      if (index == NULL)
      {
        EngExprFree(idx[0]);
        free(idx);
        EngExprFree(e);
        return NULL;
      }
      index->a = e;
      index->b = idx[0];
      free(idx);
      e = index;
      continue;
    }
    break;
  }

  return e;
}

/* `expr $ 'spec'` binds tighter than every binary operator and than unary
 * minus, which is what the shipped engine does: `1 + 2$'02d'` is
 * "1" + "02" = "102", and `-5$'4d'` formats -5 rather than negating "05".
 * So the suffix loop sits between EngParsePrimary and the precedence climb. */
static EngExpr* EngParsePostfix(EngLex* lx, EngTok* tok)
{
  EngExpr* e = EngParsePrimary(lx, tok);

  if (e == NULL)
    return NULL;
  for (;;)
  {
    EngExpr* f;

    if (tok->kind == TK_LBRACE)
    {
      /* X{i} and X{a:b}: string selection.  The shipped engine lowers them to
         str_bit_select and substr, and those names only ever appear in the
         error text -- writing the call directly drops the line. */
      EngExpr* idx;
      EngExpr* to = NULL;
      EngExpr* sel;

      if (!EngLexNext(lx, tok))
      {
        EngExprFree(e);
        return NULL;
      }
      if (tok->kind == TK_RBRACE)
      {
        snprintf(lx->err, sizeof(lx->err), "a selection needs an index");
        EngExprFree(e);
        return NULL;
      }
      idx = EngParseExprPrec(lx, tok, 0);
      if (idx == NULL)
      {
        EngExprFree(e);
        return NULL;
      }
      if (tok->kind == TK_COLON)
      {
        if (!EngLexNext(lx, tok))
        {
          EngExprFree(idx);
          EngExprFree(e);
          return NULL;
        }
        to = EngParseExprPrec(lx, tok, 0);
        if (to == NULL)
        {
          EngExprFree(idx);
          EngExprFree(e);
          return NULL;
        }
      }
      if (tok->kind != TK_RBRACE)
      {
        snprintf(lx->err, sizeof(lx->err), "expected '}' to close {a:b}");
        EngExprFree(to);
        EngExprFree(idx);
        EngExprFree(e);
        return NULL;
      }
      free(tok->s);
      tok->s = NULL;
      if (!EngLexNext(lx, tok))
      {
        EngExprFree(to);
        EngExprFree(idx);
        EngExprFree(e);
        return NULL;
      }
      sel = EngExprNew(EX_BRACE);
      if (sel == NULL)
      {
        EngExprFree(to);
        EngExprFree(idx);
        EngExprFree(e);
        return NULL;
      }
      sel->a = e;
      sel->b = idx;
      sel->c = to;
      e      = sel;
      continue;
    }
    if (tok->kind != TK_DOLLAR)
      break;

    if (!EngLexNext(lx, tok))
    {
      EngExprFree(e);
      return NULL;
    }
    f = EngExprNew(EX_FORMAT);
    if (f == NULL)
    {
      EngExprFree(e);
      return NULL;
    }
    if (tok->kind == TK_STRING)
    {
      f->lit_s = EngDup(tok->s);
      if (f->lit_s == NULL)
      {
        free(f);
        EngExprFree(e);
        return NULL;
      }
      free(tok->s);
      tok->s = NULL;
      f->a = e;
      if (!EngLexNext(lx, tok))
      {
        EngExprFree(f);
        return NULL;
      }
    }
    else
    {
      /* The spec may come from an expression: ParLabels$FormatStringLabels,
         Name$Format[Index].  It has to evaluate to one string at run time. */
      EngExpr* spec = EngParsePostfix(lx, tok);

      if (spec == NULL)
      {
        free(f);
        EngExprFree(e);
        return NULL;
      }
      f->a = e;
      f->b = spec;
    }
    e = f;
  }
  return e;
}

static EngExpr* EngParseExprPrec(EngLex* lx, EngTok* tok, int min_prec)
{
  EngExpr* lhs = EngParsePostfix(lx, tok);

  if (lhs == NULL)
    return NULL;

  for (;;)
  {
    int      prec = EngBinPrec(tok->kind);
    int      op;
    EngExpr* rhs;
    EngExpr* bin;

    if (prec == 0 || prec < min_prec)
      return lhs;

    op = (tok->kind == TK_ELEM_CMP) ? (int)tok->l : EngStoreOp(tok->kind);
    free(tok->s);
    tok->s = NULL;
    if (!EngLexNext(lx, tok))
    {
      EngExprFree(lhs);
      return NULL;
    }
    rhs = EngParseExprPrec(lx, tok, prec + 1);
    if (rhs == NULL)
    {
      EngExprFree(lhs);
      return NULL;
    }
    bin = EngExprNew(EX_BINARY);
    if (bin == NULL)
    {
      EngExprFree(lhs);
      EngExprFree(rhs);
      return NULL;
    }
    bin->op = op;
    bin->a  = lhs;
    bin->b  = rhs;
    lhs     = bin;
  }
}

EngExpr* EngParseExpression(char const* text, char* err, int err_size)
{
  EngLex   lx;
  EngTok   tok;
  EngExpr* e;

  EngLexInit(&lx, text);
  if (!EngLexNext(&lx, &tok))
  {
    EngSetErr(err, err_size, "lexer failure");
    return NULL;
  }
  e = EngParseExprPrec(&lx, &tok, 0);
  if (e == NULL)
  {
    EngSetErr(err, err_size, lx.err[0] != '\0' ? lx.err : "bad expression");
    free(tok.s);
    return NULL;
  }
  if (tok.kind != TK_END)
  {
    EngSetErr(err, err_size, "trailing text after the expression");
    free(tok.s);
    EngExprFree(e);
    return NULL;
  }
  free(tok.s);
  return e;
}

/* ------------------------------------------------------------- statements */

static bool EngStartsWithNoCase(char const* text, char const* prefix)
{
  size_t n = strlen(prefix);
  size_t i;

  for (i = 0; i < n; i++)
  {
    char a = text[i];
    char b = prefix[i];
    if (a >= 'A' && a <= 'Z')
      a = (char)(a - 'A' + 'a');
    if (b >= 'A' && b <= 'Z')
      b = (char)(b - 'A' + 'a');
    if (a != b)
      return false;
  }
  return true;
}

static char* EngTrim(char* s)
{
  char* end;

  while (*s == ' ' || *s == '\t')
    s++;
  end = s + strlen(s);
  while (end > s && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r'))
    *--end = '\0';
  return s;
}

/* Index of the first occurrence of `ch` at bracket depth 0. */
static int EngFindTop(char const* s, char ch)
{
  int depth = 0;
  int in_str = 0;
  int i;

  for (i = 0; s[i] != '\0'; i++)
  {
    if (s[i] == '\'')
    {
      in_str = !in_str;
      continue;
    }
    if (in_str)
      continue;
    if (s[i] == ch && depth == 0)
      return i;
    if (s[i] == '(' || s[i] == '[')
      depth++;
    else if (s[i] == ')' || s[i] == ']')
      depth--;
  }
  return -1;
}

/* True when text starts with the keyword kw and the next character cannot
   continue an identifier ("if" but not "iffy"). */
static bool EngIsKeyword(char const* text, char const* kw)
{
  size_t n = strlen(kw);

  if (!EngStartsWithNoCase(text, kw))
    return false;
  return !EngLexIsIdentChar(text[n]);
}

/* `dict{a: 1}` is not a literal the shipped engine understands: the whole
   line is dropped without a message and without registering the target name
   (measured: `D := dict{'a': 1}` leaves no D at all). A quoted `dict{` can
   only appear inside a string literal, where it is harmless. */
static bool EngHasUnsupportedDictLiteral(char const* line)
{
  char const* p = line;

  while ((p = strstr(p, "dict")) != NULL)
  {
    char const* q = p + 4;

    while (*q == ' ' || *q == '\t')
      q++;
    if (*q == '{')
    {
      q++;
      while (*q == ' ' || *q == '\t')
        q++;
      if (*q != '}')
        return true;
    }
    p += 4;
  }
  return false;
}

/* Index of the top level ":=" of an assignment, or -1. */
static int EngFindAssign(char const* s)
{
  int paren = 0;
  int i;

  for (i = 0; s[i] != '\0'; i++)
  {
    if (s[i] == '(' || s[i] == '[')
      paren++;
    else if (s[i] == ')' || s[i] == ']')
      paren--;
    else if (paren == 0 && s[i] == ':' && s[i + 1] == '=')
      return i;
  }
  return -1;
}

/* X.at(i) := v and X.at(i).at(j) := v assign into a vector variable. The left
   side is split into the base name and one expression per .at(...) step.
   use_vector_variables.hdvp writes ObjectVector.at(I) := ... this way. */
static bool EngParseVectorPath(char* lhs, EngStmt* st, char* err, int err_size)
{
  char*      p = lhs;
  EngExpr**  idx = NULL;
  int        n   = 0;
  int        cap = 0;

  while (*p != '\0' && *p != '.')
    p++;
  if (*p != '.')
  {
    EngSetErr(err, err_size, "a vector access needs a variable before '.'");
    return false;
  }
  *p       = '\0';
  st->name = EngDup(EngTrim(lhs));
  if (st->name == NULL || st->name[0] == '\0')
  {
    EngSetErr(err, err_size, "a vector access needs a variable before '.'");
    return false;
  }
  p++;
  for (;;)
  {
    char* open;
    char* close;
    int   depth = 0;
    char* q;

    if (strncmp(p, "at", 2) != 0)
    {
      EngSetErr(err, err_size, "only .at(...) is supported on a vector");
      goto fail;
    }
    open = strchr(p, '(');
    if (open == NULL)
    {
      EngSetErr(err, err_size, "expected '(' after .at");
      goto fail;
    }
    for (q = open; *q != '\0'; q++)
    {
      if (*q == '(')
        depth++;
      else if (*q == ')')
      {
        depth--;
        if (depth == 0)
          break;
      }
    }
    if (*q != ')')
    {
      EngSetErr(err, err_size, "unbalanced '(' in .at(...)");
      goto fail;
    }
    close = q;
    *close = '\0';
    {
      EngExpr* e = EngParseExpression(EngTrim(open + 1), err, err_size);

      if (e == NULL)
        goto fail;
      if (n >= cap)
      {
        int       cap2 = cap == 0 ? 2 : cap * 2;
        EngExpr** grown =
            (EngExpr**)realloc(idx, (size_t)cap2 * sizeof(EngExpr*));

        if (grown == NULL)
        {
          EngExprFree(e);
          EngSetErr(err, err_size, "out of memory");
          goto fail;
        }
        idx = grown;
        cap = cap2;
      }
      idx[n++] = e;
    }
    p = close + 1;
    while (*p == ' ' || *p == '\t')
      p++;
    if (*p == '\0')
      break;
    if (*p != '.')
    {
      EngSetErr(err, err_size, "unexpected text after .at(...)");
      goto fail;
    }
    p++;
  }
  st->vec_idx     = idx;
  st->vec_idx_len = n;
  return true;

fail:
  {
    int k;

    for (k = 0; k < n; k++)
      EngExprFree(idx[k]);
    free(idx);
  }
  return false;
}

/* Split the left side of `D.a := v` / `D.[Expr] := v` into the base variable
   and its dictionary steps.  The spelled out middle form, `D['a'] := v`, is
   refused by the shipped engine with #21063, so it is refused here too. */
static bool EngParseDictPath(char* lhs, EngStmt* st, char* err, int err_size)
{
  char*       p    = lhs;
  EngDictKey* keys = NULL;
  int         n    = 0;
  int         cap  = 0;

  {
    /* The caller trims the whole left side, but 'D.[k] ' can still leave a
       blank after the closing bracket, which the last step would read as an
       unexpected character.  Cutting it here keeps the scan simple. */
    char* end = lhs + strlen(lhs);

    while (end > lhs && (end[-1] == ' ' || end[-1] == '\t'))
      end--;
    *end = '\0';
  }
  while (*p != '\0' && *p != '.' && *p != '[')
    p++;
  if (*p == '[')
  {
    EngSetErr(err, err_size,
              "wrong syntax: a dictionary key must follow a '.', write "
              "D.['a'] := v and not D['a'] := v");
    return false;
  }
  if (*p == '\0')
  {
    st->name = EngDup(EngTrim(lhs));
    return st->name != NULL;
  }
  *p       = '\0';
  st->name = EngDup(EngTrim(lhs));
  if (st->name == NULL || st->name[0] == '\0')
  {
    EngSetErr(err, err_size, "a dictionary access needs a variable before '.'");
    return false;
  }
  p++; /* first step */
  for (;;)
  {
    EngDictKey key;
    bool       is_expr = (*p == '[');

    key.is_expr = is_expr ? 1 : 0;
    key.name    = NULL;
    key.expr    = NULL;
    if (is_expr)
    {
      char* q     = p;
      int   depth = 0;

      for (; *q != '\0'; q++)
      {
        if (*q == '[' || *q == '(')
          depth++;
        else if (*q == ']' || *q == ')')
        {
          depth--;
          if (depth == 0)
            break;
        }
      }
      if (*q != ']')
      {
        EngSetErr(err, err_size, "unbalanced '[' in a dictionary key");
        goto fail;
      }
      *q  = '\0';
      key.expr = EngParseExpression(EngTrim(p + 1), err, err_size);
      if (key.expr == NULL)
        goto fail;
      p = q + 1;
    }
    else
    {
      char* q = p;

      while (*q != '\0' && *q != '.' && *q != '[')
        q++;
      if (*q != '\0')
        *q = '\0';
      key.name = EngDup(EngTrim(p));
      if (key.name == NULL || key.name[0] == '\0')
      {
        EngSetErr(err, err_size, "a field name is expected after '.'");
        goto fail;
      }
      p = q;
    }
    if (n >= cap)
    {
      int         cap2 = cap == 0 ? 4 : cap * 2;
      EngDictKey* grown =
          (EngDictKey*)realloc(keys, (size_t)cap2 * sizeof(EngDictKey));
      if (grown == NULL)
      {
        EngSetErr(err, err_size, "out of memory");
        EngExprFree(key.expr);
        free(key.name);
        goto fail;
      }
      keys = grown;
      cap  = cap2;
    }
    keys[n++] = key;
    if (*p == '\0')
      break;
    if (*p != '.')
    {
      EngSetErr(err, err_size, "unexpected character in a dictionary path");
      goto fail;
    }
    p++;
    if (*p == '\0')
    {
      EngSetErr(err, err_size, "a field name is expected after '.'");
      goto fail;
    }
  }
  st->dict_path     = keys;
  st->dict_path_len = n;
  return true;

fail:
  while (n > 0)
  {
    n--;
    EngExprFree(keys[n].expr);
    free(keys[n].name);
  }
  free(keys);
  return false;
}

static bool EngPushStmt(EngProgram* prog, EngStmt* st)
{
  if (prog->stmt_count >= prog->stmt_cap)
  {
    int     cap2 = prog->stmt_cap == 0 ? 32 : prog->stmt_cap * 2;
    EngStmt* grown =
        (EngStmt*)realloc(prog->stmts, (size_t)cap2 * sizeof(EngStmt));
    if (grown == NULL)
      return false;
    prog->stmts    = grown;
    prog->stmt_cap = cap2;
  }
  st->line                        = prog->cur_line;
  prog->stmts[prog->stmt_count++] = *st;
  return true;
}

/* A HDevelop statement may carry a // line comment after it
 * (Device := 'CPU'  // CPU / GPU / NPU). The comment ends the statement, so it
 * is cut away before anything parses the text -- but not inside a string
 * literal, where // is ordinary text ('C://data'). Without this the expression
 * parser reported "unexpected token in expression" and the whole line was
 * dropped, which silently skipped model loading in the DefectDetection script. */
static void EngStripLineComment(char* line)
{
  int in_str = 0;
  int i;

  if (line == NULL)
    return;
  for (i = 0; line[i] != '\0'; i++)
  {
    if (line[i] == '\'')
      in_str = !in_str;
    else if (!in_str && line[i] == '/' && line[i + 1] == '/')
    {
      line[i] = '\0';
      /* drop the blanks that sat in front of the comment */
      while (i > 0 && (line[i - 1] == ' ' || line[i - 1] == '\t'))
        line[--i] = '\0';
      return;
    }
  }
}

static bool EngClassify(EngProgram* prog, char* line, char* err, int err_size)
{
  EngStmt st;
  char*   body;

  EngStripLineComment(line);
  memset(&st, 0, sizeof(st));
  st.text = EngDup(line);
  if (st.text == NULL)
    return false;

  body = st.text;

  if (EngHasUnsupportedDictLiteral(body))
  {
    st.kind = ST_NOP;
    return EngPushStmt(prog, &st);
  }

  if (strcmp(body, "else") == 0)
  {
    st.kind = ST_ELSE;
    return EngPushStmt(prog, &st);
  }
  if (strcmp(body, "endif") == 0)
  {
    st.kind = ST_ENDIF;
    return EngPushStmt(prog, &st);
  }
  if (strcmp(body, "endfor") == 0)
  {
    st.kind = ST_ENDFOR;
    return EngPushStmt(prog, &st);
  }
  if (strcmp(body, "endwhile") == 0)
  {
    st.kind = ST_ENDWHILE;
    return EngPushStmt(prog, &st);
  }
  if (strcmp(body, "repeat") == 0)
  {
    st.kind = ST_REPEAT;
    return EngPushStmt(prog, &st);
  }
  if (strncmp(body, "until ", 6) == 0 || strncmp(body, "until(", 6) == 0)
  {
    st.kind   = ST_UNTIL;
    st.expr   = EngParseExpression(EngTrim(body + 5), err, err_size);
    if (st.expr == NULL)
      return false;
    return EngPushStmt(prog, &st);
  }
  if (strcmp(body, "break") == 0)
  {
    st.kind = ST_BREAK;
    return EngPushStmt(prog, &st);
  }
  if (strcmp(body, "continue") == 0)
  {
    st.kind = ST_CONTINUE;
    return EngPushStmt(prog, &st);
  }
  if (strncmp(body, "return", 6) == 0 &&
      (body[6] == '\0' || body[6] == ' ' || body[6] == '('))
  {
    char* rest = EngTrim(body + 6);

    /* A bare `return` is not a HDevelop statement. The shipped engine drops
       the line and keeps going, so it must not end the procedure. */
    if (*rest == '\0')
    {
      st.kind = ST_NOP;
      return EngPushStmt(prog, &st);
    }
    st.kind = ST_RETURN;
    /* return (a, b) -- the parentheses only group the value list */
    if (*rest == '(')
    {
      char* close = strrchr(rest, ')');
      if (close != NULL)
      {
        *close = '\0';
        rest++;
      }
    }
    if (*rest != '\0') /* return () carries no value list */
    {
      st.expr = EngParseExpression(rest, err, err_size);
      if (st.expr == NULL)
        return false;
    }
    return EngPushStmt(prog, &st);
  }
  if (EngIsKeyword(body, "global"))
  {
    /* global object NAME / global tuple NAME / global object vector(N) NAME
       and the tuple flavour. HDevelop uses these to declare the process wide
       variables that vector procedures exchange, e.g. use_vector_variables.hdev
       begins with `global object vector(1) GObjectVector`. Without this branch
       the line reached the operator lookup and the program failed with
       "there are unresolved procedure calls". */
    char* rest = EngTrim(body + 6);
    int   is_object;

    if (EngIsKeyword(rest, "object"))
    {
      is_object = 1;
      rest      = EngTrim(rest + 6);
    }
    else if (EngIsKeyword(rest, "tuple"))
    {
      is_object = 0;
      rest      = EngTrim(rest + 5);
    }
    else
    {
      EngSetErr(err, err_size, "global must be followed by object or tuple");
      return false;
    }
    st.global_is_object = is_object;
    st.global_dim       = 0;
    if (EngIsKeyword(rest, "vector"))
    {
      rest = EngTrim(rest + 6);
      if (*rest == '(')
      {
        char* close = strchr(rest, ')');

        if (close == NULL)
        {
          EngSetErr(err, err_size, "unbalanced '(' in a global vector");
          return false;
        }
        *close        = '\0';
        st.global_dim = atoi(rest + 1);
        rest          = EngTrim(close + 1);
      }
      else
        st.global_dim = 1;
    }
    if (*rest == '\0')
    {
      EngSetErr(err, err_size, "a name is expected after global");
      return false;
    }
    st.kind = ST_GLOBAL;
    st.name = EngDup(rest);
    return EngPushStmt(prog, &st);
  }
  if (EngIsKeyword(body, "if"))
  {
    st.kind = ST_IF;
    st.expr = EngParseExpression(EngTrim(body + 2), err, err_size);
    if (st.expr == NULL)
      return false;
    return EngPushStmt(prog, &st);
  }
  if (EngIsKeyword(body, "elseif"))
  {
    st.kind = ST_ELSEIF;
    st.expr = EngParseExpression(EngTrim(body + 6), err, err_size);
    if (st.expr == NULL)
      return false;
    return EngPushStmt(prog, &st);
  }
  if (EngIsKeyword(body, "for"))
  {
    /* for <var> := <from> to <to> [by <step>] */
    char* spec = EngTrim(body + 4);
    int   pos  = EngFindAssign(spec);
    if (pos <= 0)
    {
      EngSetErr(err, err_size, "malformed for statement");
      return false;
    }
    {
      char* var = spec;
      char* rest;
      char* to_at;
      char* by_at;

      spec[pos] = '\0';
      st.loop_var = EngDup(EngTrim(var));
      rest        = EngTrim(spec + pos + 2);

      by_at = NULL;
      {
        /* find a top level " by " */
        int i;
        for (i = 0; rest[i] != '\0'; i++)
        {
          if ((rest[i] == 'b' || rest[i] == 'B') &&
              (i == 0 || rest[i - 1] == ' ') &&
              (rest[i + 1] == 'y' || rest[i + 1] == 'Y') &&
              (rest[i + 2] == ' ' || rest[i + 2] == '\t'))
          {
            by_at = rest + i;
            break;
          }
        }
      }
      if (by_at != NULL)
      {
        *by_at  = '\0';
        by_at  += 2;
      }
      to_at = NULL;
      {
        int i;
        for (i = 0; rest[i] != '\0'; i++)
        {
          if ((rest[i] == 't' || rest[i] == 'T') &&
              (i == 0 || rest[i - 1] == ' ') &&
              (rest[i + 1] == 'o' || rest[i + 1] == 'O') &&
              (rest[i + 2] == ' ' || rest[i + 2] == '\t'))
          {
            to_at = rest + i;
            break;
          }
        }
      }
      if (to_at == NULL)
      {
        EngSetErr(err, err_size, "for without 'to'");
        return false;
      }
      *to_at  = '\0';
      to_at  += 2;

      st.kind = ST_FOR;
      st.a    = EngParseExpression(EngTrim(rest), err, err_size);
      if (st.a == NULL)
        return false;
      st.b = EngParseExpression(EngTrim(to_at), err, err_size);
      if (st.b == NULL)
        return false;
      if (by_at != NULL)
      {
        st.c = EngParseExpression(EngTrim(by_at), err, err_size);
        if (st.c == NULL)
          return false;
      }
    }
    return EngPushStmt(prog, &st);
  }
  if (EngIsKeyword(body, "while"))
  {
    st.kind = ST_WHILE;
    st.expr = EngParseExpression(EngTrim(body + 5), err, err_size);
    if (st.expr == NULL)
      return false;
    return EngPushStmt(prog, &st);
  }
  if (EngIsKeyword(body, "try"))
  {
    st.kind = ST_TRY;
    return EngPushStmt(prog, &st);
  }
  if (EngIsKeyword(body, "endtry"))
  {
    st.kind = ST_ENDTRY;
    return EngPushStmt(prog, &st);
  }
  if (EngIsKeyword(body, "catch"))
  {
    /* only `catch (Name)` is accepted; a bare `catch` is not understood by the
       shipped engine (measured: the whole script fails to load). */
    char* rest = EngTrim(body + 5);

    if (*rest != '(' || EngTrim(rest + 1)[0] == '\0')
    {
      EngSetErr(err, err_size, "catch without (Exception) is not supported");
      free(st.text);
      return false;
    }
    {
      char* close = strrchr(rest, ')');
      char* name;
      if (close == NULL || EngTrim(close + 1)[0] != '\0')
      {
        EngSetErr(err, err_size, "malformed catch clause");
        free(st.text);
        return false;
      }
      *close     = '\0';
      name       = EngTrim(rest + 1);
      st.kind    = ST_CATCH;
      st.exc_var = EngDup(name);
      if (st.exc_var == NULL)
      {
        free(st.text);
        return false;
      }
      return EngPushStmt(prog, &st);
    }
  }
  if (EngIsKeyword(body, "throw"))
  {
    /* throw (x) / throw ('msg'): the value becomes the exception verbatim */
    char* rest = EngTrim(body + 5);

    st.kind = ST_THROW;
    if (*rest == '(')
    {
      char* close = strrchr(rest, ')');
      if (close != NULL)
      {
        *close = '\0';
        rest++;
      }
    }
    if (*rest != '\0')
    {
      st.expr = EngParseExpression(EngTrim(rest), err, err_size);
      if (st.expr == NULL)
        return false;
    }
    return EngPushStmt(prog, &st);
  }
  if (EngIsKeyword(body, "switch"))
  {
    st.kind = ST_SWITCH;
    st.expr = EngParseExpression(EngTrim(body + 6), err, err_size);
    if (st.expr == NULL)
      return false;
    return EngPushStmt(prog, &st);
  }
  if (EngIsKeyword(body, "case"))
  {
    /* `case <value>:` -- the value is an expression, like the shipped engine */
    char*  v   = EngTrim(body + 4);
    size_t len = strlen(v);

    if (len > 0 && v[len - 1] == ':')
    {
      v[len - 1] = '\0';
      v          = EngTrim(v);
    }
    st.kind = ST_CASE;
    st.expr = EngParseExpression(v, err, err_size);
    if (st.expr == NULL)
      return false;
    return EngPushStmt(prog, &st);
  }
  if (strcmp(body, "default:") == 0 || strcmp(body, "default") == 0)
  {
    st.kind = ST_DEFAULT;
    return EngPushStmt(prog, &st);
  }
  if (strcmp(body, "endswitch") == 0)
  {
    st.kind = ST_ENDSWITCH;
    return EngPushStmt(prog, &st);
  }
  if (EngIsKeyword(body, "stop"))
  {
    st.kind = ST_NOP;
    return EngPushStmt(prog, &st);
  }
  {
    int assign_at = EngFindAssign(body);
    if (assign_at > 0)
    {
      int   lparen = EngFindTop(body, '(');
      char* lhs    = body;
      char* rhs;

      /* The '(' of a vector member call, `X.at(i) := v`, belongs to the left
         side and is not a call whose result is being assigned. */
      if (lparen > 0 && lparen < assign_at && strstr(body, ".at(") == NULL)
      {
        EngSetErr(err, err_size, "assignment to a call result is not supported");
        free(st.text);
        return false;
      }
      st.kind         = ST_ASSIGN;
      body[assign_at] = '\0';
      {
        char* lb    = strchr(lhs, '[');
        char* close = lb != NULL ? strrchr(lb, ']') : NULL;
        char* dot   = strchr(lhs, '.');
        /* `D.[k] := v` also starts a bracket, but its '.' comes first, so the
           dotted form wins and the bracket belongs to the key expression */
        int   is_dict = (dot != NULL && (lb == NULL || dot < lb));

        if (!is_dict && lb != NULL && close != NULL &&
            EngTrim(close + 1)[0] == '\0')
        {
          /* t[i] := v, t[[i,j]] := v or t[i:j] := v. The shipped engine
             treats all three as one assignment with an index vector: the
             indices are expanded, out of range positions are padded with 0
             (with "" when the tuple holds strings), and a slice a:b covers
             both ends. */
          char* inner;
          char* colon = NULL;
          char* p;
          int   depth = 0;

          *close  = '\0';
          inner   = lb + 1;
          *lb     = '\0';
          st.name = EngDup(EngTrim(lhs));
          if (st.name == NULL || st.name[0] == '\0')
          {
            EngSetErr(err, err_size, "indexed assignment without a variable");
            free(st.text);
            return false;
          }
          for (p = inner; *p != '\0'; p++)
          {
            if (*p == '[' || *p == '(')
              depth++;
            else if (*p == ']' || *p == ')')
              depth--;
            else if (*p == ':' && depth == 0)
            {
              colon = p;
              break;
            }
          }
          if (colon != NULL)
          {
            *colon      = '\0';
            st.lhs_from = EngParseExpression(EngTrim(inner), err, err_size);
            if (st.lhs_from == NULL)
              return false;
            st.lhs_to = EngParseExpression(EngTrim(colon + 1), err, err_size);
            if (st.lhs_to == NULL)
              return false;
          }
          else if (EngFindTop(inner, ',') >= 0)
          {
            /* T[a, b] := v assigns at several indices at once; the shipped
               engine lowers it to assign_at (measured: padding, broadcast and
               pairing all behave like the operator). */
            int       icount = 0;
            EngExpr** items  = EngSplitArgs(EngTrim(inner), &icount, err,
                                            err_size);
            EngExpr*  list;

            if (items == NULL)
              return false;
            list = EngExprNew(EX_LIST);
            if (list == NULL)
            {
              int k;
              for (k = 0; k < icount; k++)
                EngExprFree(items[k]);
              free(items);
              EngSetErr(err, err_size, "out of memory");
              return false;
            }
            list->items      = items;
            list->item_count = icount;
            st.lhs_index     = list;
          }
          else
          {
            st.lhs_index = EngParseExpression(EngTrim(inner), err, err_size);
            if (st.lhs_index == NULL)
              return false;
          }
        }
        else if (strstr(lhs, ".at(") != NULL)
        {
          /* X.at(i) := v / X.at(i).at(j) := v address vector elements. */
          if (!EngParseVectorPath(lhs, &st, err, err_size))
            return false;
        }
        else
        {
          /* D.a := v, D.a.b := v and D.[Expr] := v address dict entries. */
          if (!EngParseDictPath(lhs, &st, err, err_size))
            return false;
        }
      }
      rhs     = EngTrim(body + assign_at + 2);
      st.expr = EngParseExpression(rhs, err, err_size);
      if (st.expr == NULL)
        return false;
      return EngPushStmt(prog, &st);
    }
  }

  {
    int lparen = EngFindTop(body, '(');
    /* par_start<target> : proc (args) -- the target's .at() member calls hold
       the first top level '(' on the line, so the launched procedure's
       argument list opens at the LAST one (measured: without this the line
       was truncated at .at( and dropped as an unresolvable call). */
    if (lparen > 0 && EngIsKeyword(body, "par_start"))
    {
      int i;
      int last  = -1;
      int depth = 0;
      int in_str = 0;

      for (i = 0; body[i] != '\0'; i++)
      {
        if (body[i] == '\'')
        {
          in_str = !in_str;
          continue;
        }
        if (in_str)
          continue;
        if (body[i] == '(' && depth == 0)
          last = i;
        if (body[i] == '(' || body[i] == '[')
          depth++;
        else if (body[i] == ')' || body[i] == ']')
          depth--;
      }
      if (last >= 0)
        lparen = last;
    }
    if (lparen > 0)
    {
      char* close = strrchr(body, ')');
      if (close != NULL && close > body + lparen)
      {
        char* args_text = body + lparen + 1;
        *close          = '\0';
        body[lparen]    = '\0';
        st.kind         = ST_CALL;
        st.name         = EngDup(EngTrim(body));
        if (st.name == NULL)
        {
          free(st.text);
          return false;
        }
        /* par_start[<target>] : <proc> (args) -- a parallel execution
           construct, not an operator call: split off the output target and
           the procedure name so the engine can run the builtin.  Without
           the split the whole "par_start<...> : proc" string would be the
           call name and the line could never resolve. */
        if (strncmp(st.name, "par_start", 9) == 0 &&
            (st.name[9] == '\0' || st.name[9] == '<' ||
             st.name[9] == ' ' || st.name[9] == '\t'))
        {
          char* p = st.name + 9;
          char* proc;

          while (*p == ' ' || *p == '\t')
            p++;
          if (*p == '<')
          {
            char* gt = strchr(p, '>');
            if (gt != NULL)
            {
              EngStmt target;

              memset(&target, 0, sizeof(target));
              *gt = '\0';
              if (strchr(p + 1, '.') != NULL)
              {
                if (!EngParseVectorPath(p + 1, &target, err, err_size))
                {
                  free(st.name);
                  free(st.text);
                  return false;
                }
                st.par_target  = target.name;
                st.par_idx     = target.vec_idx;
                st.par_idx_len = target.vec_idx_len;
              }
              else
              {
                st.par_target = EngDup(EngTrim(p + 1));
                if (st.par_target == NULL)
                {
                  free(st.name);
                  free(st.text);
                  return false;
                }
              }
              p = gt + 1;
            }
          }
          while (*p == ' ' || *p == '\t')
            p++;
          if (*p == ':')
            p++;
          while (*p == ' ' || *p == '\t')
            p++;
          proc = EngDup(p);
          if (proc == NULL)
          {
            free(st.par_target);
            free(st.name);
            free(st.text);
            return false;
          }
          /* par_start with no name after ':' is a syntax error; keep the
             statement a plain (unresolvable) call so the line is dropped
             the way the shipped engine drops what it cannot compile. */
          if (proc[0] == '\0')
          {
            free(proc);
            free(st.par_target);
            st.par_target = NULL;
          }
          else
          {
            char* own = st.name;

            st.name      = EngDup("par_start");
            st.par_proc  = proc;
            free(own);
            if (st.name == NULL)
            {
              free(st.par_target);
              free(st.par_proc);
              free(st.text);
              return false;
            }
          }
        }
        st.args = EngSplitArgs(args_text, &st.argc, err, err_size);
        if (st.args == NULL)
        {
          free(st.par_target);
          free(st.par_proc);
          free(st.name);
          free(st.text);
          return false;
        }
        return EngPushStmt(prog, &st);
      }
    }
  }

  EngSetErr(err, err_size, "statement not understood");
  free(st.text);
  return false;
}

/* Split a comma separated argument list at bracket depth 0. */
EngExpr** EngSplitArgs(char* text, int* count, char* err, int err_size)
{
  int       cap    = 0;
  int       n      = 0;
  EngExpr** args   = NULL;
  char*     cursor = text;

  *count = 0;
  while (*cursor != '\0')
  {
    int   depth  = 0;
    int   in_str = 0;
    int   i      = 0;
    char* start  = cursor;

    for (; cursor[i] != '\0'; i++)
    {
      char c = cursor[i];
      if (c == '\'')
      {
        in_str = !in_str;
        continue;
      }
      if (in_str)
        continue;
      if (c == '(' || c == '[')
        depth++;
      else if (c == ')' || c == ']')
        depth--;
      else if (c == ',' && depth == 0)
        break;
    }

    {
      char  saved = cursor[i];
      char* piece;
      EngExpr* e;

      cursor[i] = '\0';
      piece     = EngTrim(start);
      if (piece[0] == '\0')
      {
        if (n == 0)
        {
          /* an empty argument list */
          cursor[i] = saved;
          *count    = 0;
          return (EngExpr**)calloc(1, sizeof(EngExpr*));
        }
        EngSetErr(err, err_size, "empty argument");
        goto fail;
      }
      e = EngParseExpression(piece, err, err_size);
      if (e == NULL)
      {
        cursor[i] = saved;
        goto fail;
      }
      if (n >= cap)
      {
        int       cap2 = cap == 0 ? 4 : cap * 2;
        EngExpr** grown =
            (EngExpr**)realloc(args, (size_t)cap2 * sizeof(EngExpr*));
        if (grown == NULL)
        {
          cursor[i] = saved;
          EngExprFree(e);
          EngSetErr(err, err_size, "out of memory");
          goto fail;
        }
        args = grown;
        cap  = cap2;
      }
      args[n++] = e;
      cursor[i] = saved;
      if (saved == ',')
        cursor += i + 1;
      else
        cursor += i;
    }
  }
  if (n == 0)
  {
    /* `dev_clear_window ()`: an empty argument list is a zero argument call,
       not a failure, and the caller distinguishes the two by the NULL check */
    *count = 0;
    return (EngExpr**)calloc(1, sizeof(EngExpr*));
  }
  *count = n;
  return args;

fail:
  {
    int k;
    for (k = 0; k < n; k++)
      EngExprFree(args[k]);
  }
  free(args);
  return NULL;
}

/* Read one attribute value out of a raw tag body. */
static bool EngTagAttr(char const* s, int len, char const* attr, char* out,
                       int out_size)
{
  int alen = (int)strlen(attr);
  int i;

  out[0] = '\0';
  for (i = 0; i + alen < len; i++)
  {
    int  p;
    char quote;
    int  n = 0;

    if (strncmp(s + i, attr, (size_t)alen) != 0)
      continue;
    if (i > 0 && !(s[i - 1] == ' ' || s[i - 1] == '\t'))
      continue;
    p = i + alen;
    while (p < len && (s[p] == ' ' || s[p] == '\t'))
      p++;
    if (p >= len || s[p] != '=')
      continue;
    p++;
    while (p < len && (s[p] == ' ' || s[p] == '\t'))
      p++;
    if (p >= len)
      return false;
    quote = s[p];
    if (quote != '"' && quote != '\'')
      return false;
    p++;
    while (p < len && s[p] != quote && n < out_size - 1)
      out[n++] = s[p++];
    out[n] = '\0';
    return true;
  }
  return false;
}

/* Turn the raw <interface> markup into the ordered formal parameter list.
   The call order is fixed and does not follow the order the sections appear
   in: input objects, output objects, input control, output control. Measured
   against the shipped hrun with the sections written in reverse order. */
static bool EngParseInterface(HXmlProc const* xp, EngProc* ep, char* err,
                              int err_size)
{
  char const* s;
  int         len;
  int         i;
  char        kind = 0;
  int         cap  = 0;

  ep->params      = NULL;
  ep->param_count = 0;
  if (xp->interface_text == NULL)
    return true;

  s   = xp->interface_text;
  len = (int)strlen(s);

  for (i = 0; i < len;)
  {
    int  te;
    int  ns;
    int  nlen;
    bool closing;

    if (s[i] != '<')
    {
      i++;
      continue;
    }
    te = i + 1;
    while (te < len && s[te] != '>')
      te++;
    if (te >= len)
      break;
    ns      = i + 1;
    closing = false;
    if (ns < te && s[ns] == '/')
    {
      closing = true;
      ns++;
    }
    nlen = 0;
    while (ns + nlen < te &&
           ((s[ns + nlen] >= 'a' && s[ns + nlen] <= 'z') ||
            (s[ns + nlen] >= 'A' && s[ns + nlen] <= 'Z')))
      nlen++;

    if (!closing && nlen == 2)
    {
      if (strncmp(s + ns, "io", 2) == 0)
        kind = 'I';
      else if (strncmp(s + ns, "oo", 2) == 0)
        kind = 'O';
      else if (strncmp(s + ns, "ic", 2) == 0)
        kind = 'i';
      else if (strncmp(s + ns, "oc", 2) == 0)
        kind = 'o';
    }
    else if (!closing && nlen == 3 && strncmp(s + ns, "par", 3) == 0)
    {
      char name[192];
      char base[32];
      char resolved = kind;

      if (!EngTagAttr(s + ns, te - ns, "name", name, (int)sizeof(name)) ||
          name[0] == '\0')
      {
        snprintf(err, (size_t)err_size,
                 "procedure %s: <par> without a name", ep->name);
        return false;
      }
      if (EngTagAttr(s + ns, te - ns, "base_type", base, (int)sizeof(base)))
      {
        /* The shipped samples spell iconic object parameters as
           base_type="iconic" and control ones as base_type="ctrl". */
        if (strcmp(base, "iconic") == 0)
          resolved = (kind == 'O') ? 'O' : 'I';
        else if (strcmp(base, "ctrl") == 0)
          resolved = (kind == 'o') ? 'o' : 'i';
      }
      if (resolved == 0)
      {
        snprintf(err, (size_t)err_size,
                 "procedure %s: parameter '%s' is outside any interface "
                 "section", ep->name, name);
        return false;
      }
      if (ep->param_count >= cap)
      {
        int       cap2 = cap == 0 ? 8 : cap * 2;
        EngParam* grown = (EngParam*)realloc(
            ep->params, (size_t)cap2 * sizeof(EngParam));
        if (grown == NULL)
        {
          snprintf(err, (size_t)err_size, "out of memory");
          return false;
        }
        ep->params = grown;
        cap        = cap2;
      }
      ep->params[ep->param_count].name = EngDup(name);
      if (ep->params[ep->param_count].name == NULL)
      {
        snprintf(err, (size_t)err_size, "out of memory");
        return false;
      }
      ep->params[ep->param_count].kind = resolved;
      {
        ep->params[ep->param_count].dim = 0;
        /* Read dimension="n" straight out of the tag text. EngTagAttr is used
           for name and base_type above but answers false for this attribute,
           and a wrong dimension here makes every Get*ParamDimension answer 0,
           which lets the caller build a dimension 0 vector and index it. */
        {
          char  tag[512];
          size_t tlen = (size_t)(te - ns);
          char* at;

          if (tlen >= sizeof(tag))
            tlen = sizeof(tag) - 1;
          memcpy(tag, s + ns, tlen);
          tag[tlen] = 0;
          at = strstr(tag, "dimension=");
          if (at != NULL)
          {
            at = strchr(at, '"');
            if (at != NULL)
              ep->params[ep->param_count].dim = atoi(at + 1);
          }
        }
      }
      ep->param_count++;
    }
    i = te + 1;
  }

  /* Reorder into call order: I, O, i, o. The declaration order inside one
     section is preserved. */
  if (ep->param_count > 1)
  {
    static char const order[] = { 'I', 'O', 'i', 'o' };
    EngParam* sorted =
        (EngParam*)calloc((size_t)ep->param_count, sizeof(EngParam));
    int n = 0;
    int k;

    if (sorted == NULL)
    {
      snprintf(err, (size_t)err_size, "out of memory");
      return false;
    }
    for (k = 0; k < 4; k++)
    {
      int m;
      for (m = 0; m < ep->param_count; m++)
        if (ep->params[m].kind == order[k])
          sorted[n++] = ep->params[m];
    }
    free(ep->params);
    ep->params = sorted;
  }
  return true;
}

static void EngStmtFree(EngStmt* st);

/* The shipped engine says nothing when it cannot compile a statement -- the
   line is dropped and the program keeps running.  Losing that silently makes a
   syntax bug look like an empty result, so the dropped lines go to stderr when
   HALCONLITE_DIAG is set. */
static void EngDiagDropped(char const* proc, int line, char const* why,
                           char const* text)
{
  if (getenv("HALCONLITE_DIAG") == NULL)
    return;
  fprintf(stderr, "note: dropped %s line %d: %s [%s]\n",
          proc != NULL ? proc : "?", line,
          why != NULL && why[0] != '\0' ? why : "parse error",
          text != NULL ? text : "");
}

/* Remember a dropped line so hrun -P can report it.  The kind follows the two
 * messages the shipped runtime carries: "there is an unresolved procedure
 * call: <n>: <name>" for a call statement whose name nothing defines, and
 * "there is an invalid program line: <n>" for everything else the parser had to
 * drop.  Measured on five scripts, one case each. */
static char const* EngLeadingCallName(char const* line, char* buf, size_t size);

void EngRecordDropped(EngProgram* prog, int index, char const* line)
{
  char         name[128];
  char const*  hit;
  EngDropped*  d;

  if (prog == NULL || line == NULL)
    return;
  hit = EngLeadingCallName(line, name, sizeof(name));
  if (hit != NULL)
  {
    extern void const* HOpSigFind(char const* name);
    int                k;

    if (HOpSigFind(hit) != NULL)
      hit = NULL; /* a real operator, so the line is merely invalid */
    /* A procedure defined in this same program counts as known too.  Procedures
       that live in another file are not loaded yet at this point, so such a call
       is reported as unresolved -- with -P only, and only for a line the parser
       already had to drop. */
    for (k = 0; hit != NULL && k < prog->proc_count; k++)
      if (strcmp(prog->procs[k].name, hit) == 0)
        hit = NULL;
  }
  if (prog->dropped_count >= prog->dropped_cap)
  {
    int         cap2 = prog->dropped_cap == 0 ? 8 : prog->dropped_cap * 2;
    EngDropped* grown =
        (EngDropped*)realloc(prog->dropped, (size_t)cap2 * sizeof(EngDropped));

    if (grown == NULL)
      return; /* losing the record only costs the -P message */
    prog->dropped     = grown;
    prog->dropped_cap = cap2;
  }
  d        = &prog->dropped[prog->dropped_count++];
  d->kind  = (hit != NULL) ? 0 : 1;
  d->index = index;
  d->name  = (hit != NULL) ? EngDup(name) : NULL;
}

int EngDroppedCount(EngProgram const* prog)
{
  return prog != NULL ? prog->dropped_count : 0;
}

/* kind 0 unresolved, 1 invalid; *index and *name are filled when non-NULL. */
void EngDroppedAt(EngProgram const* prog, int i, int* kind, int* index,
                  char const** name)
{
  if (prog == NULL || i < 0 || i >= prog->dropped_count)
    return;
  if (kind != NULL)
    *kind = prog->dropped[i].kind;
  if (index != NULL)
    *index = prog->dropped[i].index;
  if (name != NULL)
    *name = prog->dropped[i].name;
}

/* Name of the call a line starts with, when it starts with `name (`.  Used to
 * tell the two kinds of dropped line apart the way the shipped runtime does:
 *
 *   no_such_operator_xyz (1, 2)      -> unresolved procedure call (unknown name)
 *   read_image (Img)                 -> invalid program line (known name, bad use)
 *   V := no_such_procedure_xyz (4)   -> invalid program line (not a call statement)
 *
 * Both were measured with hrun -P. */
static char const* EngLeadingCallName(char const* line, char* buf, size_t size)
{
  size_t      n = 0;
  char const* p = line;

  if (line == NULL || buf == NULL || size == 0)
    return NULL;
  while (*p == ' ' || *p == '\t')
    p++;
  while ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
         (*p >= '0' && *p <= '9') || *p == '_')
  {
    if (n + 1 >= size)
      return NULL;
    buf[n++] = *p++;
  }
  buf[n] = '\0';
  if (n == 0)
    return NULL;
  while (*p == ' ' || *p == '\t')
    p++;
  if (*p != '(')
    return NULL;
  return buf;
}

static EngProgram* EngParseFileEx(char const* path, char* err, int err_size,
                                  int tolerant)
{
  HXmlDoc*    doc;
  EngProgram* prog;
  int         p;

  doc = HXmlParseFile(path, err, err_size);
  if (doc == NULL)
    return NULL;

  prog = (EngProgram*)calloc(1, sizeof(EngProgram));
  if (prog == NULL)
  {
    HXmlFree(doc);
    EngSetErr(err, err_size, "out of memory");
    return NULL;
  }
  prog->doc = doc;

  for (p = 0; p < doc->count; p++)
  {
    HXmlProc* xp = &doc->procs[p];
    EngProc*  ep;
    int       i;
    int       skipped = 0;
    /* the 1-based number of the current statement inside this procedure,
       counting only real lines: the number hrun -P reports */
    int       stmt_seq = 0;

    if (prog->proc_count >= prog->proc_cap)
    {
      int      cap2 = prog->proc_cap == 0 ? 4 : prog->proc_cap * 2;
      EngProc* grown =
          (EngProc*)realloc(prog->procs, (size_t)cap2 * sizeof(EngProc));
      if (grown == NULL)
      {
        EngSetErr(err, err_size, "out of memory");
        EngFreeProgram(prog);
        return NULL;
      }
      prog->procs    = grown;
      prog->proc_cap = cap2;
    }
    ep = &prog->procs[prog->proc_count];
    memset(ep, 0, sizeof(*ep));
    ep->name       = EngDup(xp->name != NULL ? xp->name : "");
    ep->stmt_begin = prog->stmt_count;
    if (!EngParseInterface(xp, ep, err, err_size))
    {
      EngFreeProgram(prog);
      return NULL;
    }

    for (i = 0; i < xp->count; i++)
    {
      char*  raw = xp->lines[i];

      prog->cur_line = i + 1;
      char*  trimmed;
      char*  copy;

      if (raw == NULL)
        continue;
      if (xp->is_comment[i])
      {
        EngStmt st;
        memset(&st, 0, sizeof(st));
        st.kind = ST_COMMENT;
        st.line = i + 1;
        st.text = EngDup(raw);
        if (!EngPushStmt(prog, &st))
        {
          EngSetErr(err, err_size, "out of memory");
          EngFreeProgram(prog);
          return NULL;
        }
        continue;
      }
      copy    = EngDup(raw);
      if (copy == NULL)
      {
        EngSetErr(err, err_size, "out of memory");
        EngFreeProgram(prog);
        return NULL;
      }
      trimmed = EngTrim(copy);
      /* A statement may span several source lines: HDevelop keeps the whole
         thing in one <l> whose physical lines each end in a backslash (the
         XML carries the newline, HXmlAddPayload split it back into rows).
         Rejoin those rows into a single statement the way the shipped
         engine presents it to the parser. Comment rows never continue. */
      if (!xp->is_comment[i])
      {
        for (;;)
        {
          char* end = trimmed + strlen(trimmed);
          char* bs  = end;

          while (bs > trimmed && (bs[-1] == ' ' || bs[-1] == '\t' ||
                                  bs[-1] == '\r'))
            bs--;
          if (bs <= trimmed || bs[-1] != '\\' || i + 1 >= xp->count)
            break;
          {
            char const* next   = xp->lines[i + 1];
            size_t      keep   = (size_t)(bs - trimmed) - 1; /* drop the '\' */
            size_t      add    = next != NULL ? strlen(next) : 0;
            char*       joined = (char*)malloc(keep + 1 + add + 1);

            if (joined == NULL)
            {
              EngSetErr(err, err_size, "out of memory");
              free(copy);
              EngFreeProgram(prog);
              return NULL;
            }
            memcpy(joined, trimmed, keep);
            joined[keep] = ' ';
            if (add > 0)
              memcpy(joined + keep + 1, next, add);
            joined[keep + 1 + add] = '\0';
            free(copy);
            copy    = joined;
            trimmed = copy;
            i++; /* the continuation row is consumed */
          }
        }
      }
      if (*trimmed == '\0')
      {
        free(copy);
        continue;
      }
      stmt_seq++;
      {
        char local_err[200];
        int  stmt_before = prog->stmt_count;
        local_err[0] = '\0';
        if (!EngClassify(prog, trimmed, local_err, (int)sizeof(local_err)))
        {
          snprintf(err, (size_t)err_size,
                   "procedure %s line %d: %s [%s]", ep->name, i + 1,
                   local_err[0] != '\0' ? local_err : "parse error",
                   trimmed);
          free(copy);
          while (prog->stmt_count > stmt_before)
            EngStmtFree(&prog->stmts[--prog->stmt_count]);
          if (!tolerant)
          {
            /* Measured on the shipped hrun: a statement it cannot compile is
               dropped on its own and the rest of the program still runs.  A
               script whose whole body is such a statement exits successfully
               with no output (Control/comment.hdev, whose body is one `#`
               external-code block).  The message stays in err for -v. */
            EngDiagDropped(ep->name, i + 1, local_err, trimmed);

            continue;
          }
          /* A library holds procedures we cannot parse yet (switch, for
             example). Dropping the whole file would also drop the procedure
             the caller asked for, so the unusable one is rolled back and the
             name stays unresolvable -- the same outcome as a missing file. */
          while (prog->stmt_count > ep->stmt_begin)
            EngStmtFree(&prog->stmts[--prog->stmt_count]);
          {
            int k;
            for (k = 0; k < ep->param_count; k++)
              free(ep->params[k].name);
          }
          free(ep->params);
          free(ep->name);
          ep->params      = NULL;
          ep->param_count = 0;
          ep->name        = NULL;
          skipped         = 1;
          break;
        }
      }
      free(copy);
    }

    if (skipped)
      continue;
    ep->stmt_end = prog->stmt_count;
    prog->proc_count++;
  }

  return prog;
}

EngProgram* EngParseFile(char const* path, char* err, int err_size)
{
  return EngParseFileEx(path, err, err_size, 0);
}

EngProgram* EngParseFilePartial(char const* path, char* err, int err_size)
{
  return EngParseFileEx(path, err, err_size, 1);
}

static void EngStmtFree(EngStmt* st)
{
  int i;

  free(st->name);
  free(st->loop_var);
  free(st->text);
  free(st->exc_var);
  free(st->par_target);
  free(st->par_proc);
  for (i = 0; i < st->par_idx_len; i++)
    EngExprFree(st->par_idx[i]);
  free(st->par_idx);
  if (st->dict_path != NULL)
  {
    int i;
    for (i = 0; i < st->dict_path_len; i++)
    {
      EngExprFree(st->dict_path[i].expr);
      free(st->dict_path[i].name);
    }
    free(st->dict_path);
  }
  EngExprFree(st->lhs_index);
  EngExprFree(st->lhs_from);
  EngExprFree(st->lhs_to);
  EngExprFree(st->expr);
  EngExprFree(st->a);
  EngExprFree(st->b);
  EngExprFree(st->c);
  for (i = 0; i < st->argc; i++)
    EngExprFree(st->args[i]);
  free(st->args);
}

void EngFreeProgram(EngProgram* prog)
{
  int i;

  if (prog == NULL)
    return;
  for (i = 0; i < prog->stmt_count; i++)
    EngStmtFree(&prog->stmts[i]);
  free(prog->stmts);
  for (i = 0; i < prog->proc_count; i++)
  {
    int k;
    for (k = 0; k < prog->procs[i].param_count; k++)
      free(prog->procs[i].params[k].name);
    free(prog->procs[i].params);
    free(prog->procs[i].name);
  }
  free(prog->procs);
  HXmlFree(prog->doc);
  free(prog);
}

int EngProcCount(EngProgram const* prog)
{
  return prog != NULL ? prog->proc_count : 0;
}

char const* EngProcName(EngProgram const* prog, int index)
{
  if (prog == NULL || index < 0 || index >= prog->proc_count)
    return NULL;
  return prog->procs[index].name;
}
