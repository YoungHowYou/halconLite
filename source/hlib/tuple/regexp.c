/*****************************************************************************
 * regexp.c -- regular expression engine for tuple_regexp_*
 *****************************************************************************
 *
 * Located from the shipped string ../../source/hlib/tuple/HRegExp.c
 * (0x1840ffc00) which tuple_regexp_select @0x183023c80 reaches through
 * FUN_183120280.  Syntax: the Perl compatible set documented for
 * tuple_regexp_match, matched byte wise.
 *
 *****************************************************************************/

#include "regexp.h"

#include <stdlib.h>
#include <string.h>

/* ---- node kinds ---------------------------------------------------------- */

enum
{
  RE_EMPTY = 0,
  RE_CHAR,    /* one byte, or one class                 */
  RE_ANY,     /* '.'                                    */
  RE_CLASS,   /* [...] with optional [:name:] classes   */
  RE_BOL,     /* '^'                                    */
  RE_EOL,     /* '$'                                    */
  RE_CONCAT,  /* a then b                               */
  RE_ALT,     /* a or b                                 */
  RE_STAR,    /* a repeated min..max times (greedy)     */
  RE_GROUP,   /* capturing or plain group               */
  RE_LOOK     /* (?= (?! (?<= (?<!                      */
};

typedef struct ReNode ReNode;

struct ReNode
{
  int     kind;
  ReNode* a;
  ReNode* b;
  int     ch;         /* RE_CHAR                     */
  int     min, max;   /* RE_STAR; max < 0 means unbounded */
  int     group;      /* RE_GROUP index, 0 for (?: )  */
  int     look_dir;   /* RE_LOOK: +1 ahead, -1 behind */
  int     look_neg;   /* RE_LOOK: 1 for the negative forms */
  unsigned char cls[256 / 8]; /* RE_CLASS bitmap      */
  int     cls_neg;
};

struct HtsRegexp
{
  ReNode* root;
  ReNode* nodes;  /* the block the tree points into */
  int     groups;
  int     flags;
};

/* ---- arena --------------------------------------------------------------- */

typedef struct
{
  ReNode* nodes;
  size_t  count;
  size_t  cap;
} ReArena;

static ReNode* ReNew(ReArena* ar, int kind)
{
  /* The arena is allocated up front with room for every node a pattern can
     produce (see HtsRegexpCompile), so it never grows while the parser holds
     ReNode* locals and parent links.  Growing with realloc here used to move
     the block and left those pointers dangling into freed memory, which
     corrupted the tree and crashed hosts (measured: the
     tuple_regexp_select image-suffix pattern intermittently matched wrong
     or took the process down, depending on heap layout). */
  if (ar->count == ar->cap)
    return NULL;
  memset(&ar->nodes[ar->count], 0, sizeof(ReNode));
  ar->nodes[ar->count].kind = kind;
  return &ar->nodes[ar->count++];
}

static int ReBit(unsigned char const* bm, int c)
{
  return (bm[c >> 3] >> (c & 7)) & 1;
}

static void ReSetBit(unsigned char* bm, int c)
{
  bm[c >> 3] |= (unsigned char)(1u << (c & 7));
}

/* ---- parser -------------------------------------------------------------- */

typedef struct
{
  char const* p;
  char const* begin;
  char const* end;
  ReArena*    ar;
  int         groups;
  int         flags;
  int         failed;
} ReParser;

static ReNode* ReParseAlt(ReParser* ps);

static int ReHexVal(int c)
{
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;
  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;
  return -1;
}

/* Add one [:name:] POSIX class to the bitmap. */
static void ReAddPosixClass(unsigned char* bm, char const* name, size_t len)
{
  int c;

  for (c = 0; c < 256; c++)
  {
    int hit = 0;

    if (len == 5 && memcmp(name, "alnum", 5) == 0)
      hit = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
            (c >= 'A' && c <= 'Z');
    else if (len == 5 && memcmp(name, "alpha", 5) == 0)
      hit = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    else if (len == 5 && memcmp(name, "blank", 5) == 0)
      hit = c == ' ' || c == '\t';
    else if (len == 5 && memcmp(name, "cntrl", 5) == 0)
      hit = c < 0x20 || c == 0x7f;
    else if (len == 5 && memcmp(name, "digit", 5) == 0)
      hit = c >= '0' && c <= '9';
    else if (len == 5 && memcmp(name, "graph", 5) == 0)
      hit = c > 0x20 && c < 0x7f;
    else if (len == 5 && memcmp(name, "lower", 5) == 0)
      hit = c >= 'a' && c <= 'z';
    else if (len == 5 && memcmp(name, "print", 5) == 0)
      hit = c >= 0x20 && c < 0x7f;
    else if (len == 5 && memcmp(name, "punct", 5) == 0)
      hit = c > 0x20 && c < 0x7f && !((c >= '0' && c <= '9') ||
                                      (c >= 'a' && c <= 'z') ||
                                      (c >= 'A' && c <= 'Z'));
    else if (len == 5 && memcmp(name, "space", 5) == 0)
      hit = c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' ||
            c == '\v';
    else if (len == 5 && memcmp(name, "upper", 5) == 0)
      hit = c >= 'A' && c <= 'Z';
    else if (len == 6 && memcmp(name, "xdigit", 6) == 0)
      hit = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
            (c >= 'A' && c <= 'F');
    if (hit)
      ReSetBit(bm, c);
  }
}

/* Parse one [...] class into node->cls.  ps->p points at the '['. */
static int ReParseClass(ReParser* ps, ReNode* node)
{
  char const* p     = ps->p + 1;
  int         neg   = 0;
  int         first = 1;

  if (p < ps->end && *p == '^')
  {
    neg = 1;
    p++;
  }
  while (p < ps->end)
  {
    if (*p == ']' && !first)
      break;
    first = 0;
    if (*p == '[' && p + 1 < ps->end && p[1] == ':')
    {
      char const* q = p + 2;

      while (q + 1 < ps->end && !(q[0] == ':' && q[1] == ']'))
        q++;
      if (q + 1 < ps->end)
      {
        ReAddPosixClass(node->cls, p + 2, (size_t)(q - (p + 2)));
        p = q + 2;
        continue;
      }
    }
    if (*p == '\\' && p + 1 < ps->end)
      p++;
    {
      int lo = (unsigned char)*p++;

      if (p + 1 < ps->end && *p == '-' && p[1] != ']')
      {
        int hi;

        p++;
        if (*p == '\\' && p + 1 < ps->end)
          p++;
        hi = (unsigned char)*p++;
        {
          int c;

          for (c = lo; c <= hi; c++)
            ReSetBit(node->cls, c);
        }
      }
      else
        ReSetBit(node->cls, lo);
    }
  }
  if (p >= ps->end)
  {
    ps->failed = 1;
    return 0;
  }
  node->cls_neg = neg;
  ps->p         = p + 1;
  return 1;
}

/* Parse a \{n,m\} bound after a repetition operator. Returns 0 if absent. */
static int ReParseBound(ReParser* ps, int* min, int* max)
{
  char const* p = ps->p;
  int         lo = 0;
  int         hi = -1;
  int         any = 0;

  if (p >= ps->end || *p != '{')
    return 0;
  p++;
  while (p < ps->end && *p >= '0' && *p <= '9')
  {
    lo = lo * 10 + (*p - '0');
    p++;
    any = 1;
  }
  if (!any)
    return 0;
  hi = lo;
  if (p < ps->end && *p == ',')
  {
    p++;
    hi = 0;
    any = 0;
    while (p < ps->end && *p >= '0' && *p <= '9')
    {
      hi = hi * 10 + (*p - '0');
      p++;
      any = 1;
    }
    if (!any)
      hi = -1;
  }
  if (p >= ps->end || *p != '}')
    return 0;
  *min = lo;
  *max = hi;
  ps->p = p + 1;
  return 1;
}

/* Parse one atom, then any repetition operators. */
static ReNode* ReParseAtom(ReParser* ps)
{
  ReNode* node;

  if (ps->p >= ps->end)
    return ReNew(ps->ar, RE_EMPTY);

  switch (*ps->p)
  {
    case '(':
    {
      int plain = 0;
      int look  = 0;
      int ldir  = 1;
      int lneg  = 0;

      ps->p++;
      if (ps->p + 2 < ps->end && ps->p[0] == '?' && ps->p[1] == ':' &&
          ps->p[2] == ')')
      {
        /* empty (?:) */
        ps->p += 3;
        return ReNew(ps->ar, RE_EMPTY);
      }
      if (ps->p + 1 < ps->end && ps->p[0] == '?' && ps->p[1] == ':')
      {
        plain = 1;
        ps->p += 2;
      }
      else if (ps->p + 1 < ps->end && ps->p[0] == '?')
      {
        char c = ps->p[1];

        if (c == '=' || c == '!')
        {
          look = 1;
          ldir = 1;
          lneg = c == '!';
          ps->p += 2;
        }
        else if (c == '<' && ps->p + 2 < ps->end &&
                 (ps->p[2] == '=' || ps->p[2] == '!'))
        {
          look = 1;
          ldir = -1;
          lneg = ps->p[2] == '!';
          ps->p += 3;
        }
      }
      node = ReNew(ps->ar, look ? RE_LOOK : RE_GROUP);
      if (node == NULL)
      {
        ps->failed = 1;
        return NULL;
      }
      if (look)
      {
        node->look_dir = ldir;
        node->look_neg = lneg;
      }
      else if (!plain)
        node->group = ++ps->groups;
      node->a = ReParseAlt(ps);
      if (ps->failed)
        return NULL;
      if (ps->p >= ps->end || *ps->p != ')')
      {
        ps->failed = 1;
        return NULL;
      }
      ps->p++;
      break;
    }
    case '[':
      node = ReNew(ps->ar, RE_CLASS);
      if (node == NULL || !ReParseClass(ps, node))
      {
        ps->failed = 1;
        return NULL;
      }
      break;
    case '.':
      ps->p++;
      node = ReNew(ps->ar, RE_ANY);
      break;
    case '^':
      ps->p++;
      node = ReNew(ps->ar, RE_BOL);
      break;
    case '$':
      ps->p++;
      node = ReNew(ps->ar, RE_EOL);
      break;
    case '\\':
      ps->p++;
      if (ps->p >= ps->end)
      {
        ps->failed = 1;
        return NULL;
      }
      {
        char c = *ps->p++;

        node = ReNew(ps->ar, RE_CHAR);
        if (node == NULL)
        {
          ps->failed = 1;
          return NULL;
        }
        switch (c)
        {
          case 'd': node->kind = RE_CLASS;
                    { int i; for (i = '0'; i <= '9'; i++) ReSetBit(node->cls, i); }
                    break;
          case 'D': node->kind = RE_CLASS; node->cls_neg = 1;
                    { int i; for (i = '0'; i <= '9'; i++) ReSetBit(node->cls, i); }
                    break;
          case 'w': node->kind = RE_CLASS;
                    { int i; for (i = '0'; i <= '9'; i++) ReSetBit(node->cls, i);
                      for (i = 'a'; i <= 'z'; i++) ReSetBit(node->cls, i);
                      for (i = 'A'; i <= 'Z'; i++) ReSetBit(node->cls, i);
                      ReSetBit(node->cls, '_'); }
                    break;
          case 'W': node->kind = RE_CLASS; node->cls_neg = 1;
                    { int i; for (i = '0'; i <= '9'; i++) ReSetBit(node->cls, i);
                      for (i = 'a'; i <= 'z'; i++) ReSetBit(node->cls, i);
                      for (i = 'A'; i <= 'Z'; i++) ReSetBit(node->cls, i);
                      ReSetBit(node->cls, '_'); }
                    break;
          case 's': node->kind = RE_CLASS;
                    ReSetBit(node->cls, ' '); ReSetBit(node->cls, '\t');
                    ReSetBit(node->cls, '\n'); ReSetBit(node->cls, '\r');
                    ReSetBit(node->cls, '\f'); ReSetBit(node->cls, '\v');
                    break;
          case 'S': node->kind = RE_CLASS; node->cls_neg = 1;
                    ReSetBit(node->cls, ' '); ReSetBit(node->cls, '\t');
                    ReSetBit(node->cls, '\n'); ReSetBit(node->cls, '\r');
                    ReSetBit(node->cls, '\f'); ReSetBit(node->cls, '\v');
                    break;
          case 'n': node->ch = '\n'; break;
          case 'r': node->ch = '\r'; break;
          case 't': node->ch = '\t'; break;
          case 'f': node->ch = '\f'; break;
          case 'v': node->ch = '\v'; break;
          case 'e': node->ch = 27; break;
          case 'a': node->ch = 7; break;
          case 'x':
            if (ps->p + 1 < ps->end && ReHexVal(ps->p[0]) >= 0 &&
                ReHexVal(ps->p[1]) >= 0)
            {
              node->ch = ReHexVal(ps->p[0]) * 16 + ReHexVal(ps->p[1]);
              ps->p += 2;
            }
            else
              node->ch = 'x';
            break;
          default:
            node->ch = (unsigned char)c;
            break;
        }
      }
      break;
    case '*':
    case '+':
    case '?':
    {
      /* A repetition without an atom is a literal in the HALCON dialect. */
      char c = *ps->p++;

      node = ReNew(ps->ar, RE_CHAR);
      if (node != NULL)
        node->ch = (unsigned char)c;
      return node;
    }
    default:
      node = ReNew(ps->ar, RE_CHAR);
      if (node == NULL)
      {
        ps->failed = 1;
        return NULL;
      }
      node->ch = (unsigned char)*ps->p++;
      break;
  }

  /* repetition operators */
  for (;;)
  {
    int min, max;

    if (ps->p >= ps->end)
      break;
    if (*ps->p == '*')
    {
      min = 0;
      max = -1;
      ps->p++;
    }
    else if (*ps->p == '+')
    {
      min = 1;
      max = -1;
      ps->p++;
    }
    else if (*ps->p == '?')
    {
      min = 0;
      max = 1;
      ps->p++;
    }
    else if (!ReParseBound(ps, &min, &max))
      break;
    {
      ReNode* rep = ReNew(ps->ar, RE_STAR);

      if (rep == NULL)
      {
        ps->failed = 1;
        return NULL;
      }
      rep->a   = node;
      rep->min = min;
      rep->max = max;
      node     = rep;
    }
  }
  return node;
}

static ReNode* ReParseConcat(ReParser* ps)
{
  ReNode* head = NULL;

  while (ps->p < ps->end && *ps->p != '|' && *ps->p != ')')
  {
    ReNode* atom = ReParseAtom(ps);

    if (ps->failed)
      return NULL;
    if (atom == NULL)
      break;
    if (head == NULL)
      head = atom;
    else
    {
      ReNode* cat = ReNew(ps->ar, RE_CONCAT);

      if (cat == NULL)
      {
        ps->failed = 1;
        return NULL;
      }
      cat->a = head;
      cat->b = atom;
      head   = cat;
    }
  }
  return head != NULL ? head : ReNew(ps->ar, RE_EMPTY);
}

static ReNode* ReParseAlt(ReParser* ps)
{
  ReNode* left = ReParseConcat(ps);

  if (ps->failed)
    return NULL;
  while (ps->p < ps->end && *ps->p == '|')
  {
    ReNode* right;
    ReNode* alt;

    ps->p++;
    right = ReParseConcat(ps);
    if (ps->failed)
      return NULL;
    alt = ReNew(ps->ar, RE_ALT);
    if (alt == NULL)
    {
      ps->failed = 1;
      return NULL;
    }
    alt->a = left;
    alt->b = right;
    left   = alt;
  }
  return left;
}

/* ---- matching ------------------------------------------------------------ *
 *
 * Matching produces the SET of end positions every subpattern can reach and
 * combines those sets at each node.  A plain recursive matcher cannot do this:
 * with ".*png" the greedy repetition hands one end position to the following
 * "png", and when that fails there is nothing left to retry.  Collecting the
 * positions lets the concat try every one of them, which is what backtracking
 * would do if it were written with continuations. */

typedef struct
{
  size_t* v;
  int     n;
  int     cap;
} RePos;

static int RePosAdd(RePos* p, size_t pos)
{
  int i;

  for (i = 0; i < p->n; i++)
    if (p->v[i] == pos)
      return 1;
  if (p->n == p->cap)
  {
    int     cap = p->cap ? p->cap * 2 : 16;
    size_t* v   = (size_t*)realloc(p->v, (size_t)cap * sizeof(size_t));

    if (v == NULL)
      return 0;
    p->v   = v;
    p->cap = cap;
  }
  p->v[p->n++] = pos;
  return 1;
}

static void RePosFree(RePos* p)
{
  free(p->v);
  p->v   = NULL;
  p->n   = 0;
  p->cap = 0;
}

typedef struct
{
  char const* text;
  size_t      len;
  int         flags;
  size_t      cap_start[16];
  size_t      cap_end[16];
} ReMatch;

static int ReMatchAll(ReMatch* m, ReNode const* n, size_t pos, RePos* out);

static int ReCharEq(ReMatch const* m, int a, int b)
{
  if (a == b)
    return 1;
  if (m->flags & HTS_RE_ICASE)
  {
    int la = (a >= 'A' && a <= 'Z') ? a + 32 : a;
    int lb = (b >= 'A' && b <= 'Z') ? b + 32 : b;

    return la == lb;
  }
  return 0;
}

static int ReClassHas(ReMatch const* m, ReNode const* n, int c)
{
  int hit = ReBit(n->cls, c);

  if (!hit && (m->flags & HTS_RE_ICASE))
  {
    if (c >= 'a' && c <= 'z')
      hit = ReBit(n->cls, c - 32);
    else if (c >= 'A' && c <= 'Z')
      hit = ReBit(n->cls, c + 32);
  }
  return n->cls_neg ? !hit : hit;
}

static int ReMatchAll(ReMatch* m, ReNode const* n, size_t pos, RePos* out)
{
  switch (n->kind)
  {
    case RE_EMPTY:
      return RePosAdd(out, pos);
    case RE_CHAR:
      if (pos < m->len && ReCharEq(m, (unsigned char)m->text[pos], n->ch))
        return RePosAdd(out, pos + 1);
      return 0;
    case RE_ANY:
      if (pos < m->len &&
          ((m->flags & HTS_RE_NEWLINE) || m->text[pos] != '\n'))
        return RePosAdd(out, pos + 1);
      return 0;
    case RE_CLASS:
      if (pos < m->len && ReClassHas(m, n, (unsigned char)m->text[pos]))
        return RePosAdd(out, pos + 1);
      return 0;
    case RE_BOL:
      if (pos == 0 && !(m->flags & HTS_RE_NOTBOL))
        return RePosAdd(out, pos);
      return 0;
    case RE_EOL:
      if (pos == m->len || (pos + 1 == m->len && m->text[pos] == '\n'))
        return RePosAdd(out, pos);
      return 0;
    case RE_CONCAT:
    {
      RePos mid;
      int   i;

      memset(&mid, 0, sizeof mid);
      if (!ReMatchAll(m, n->a, pos, &mid))
        return 0;
      /* every end position of `a` has to be tried: stopping at the first one
         whose `b` fails loses the alternative alignments, which is what broke
         "de?f" (the 'e' branch reached 'f' but the skipped-'e' branch did). */
      for (i = 0; i < mid.n; i++)
        (void)ReMatchAll(m, n->b, mid.v[i], out);
      RePosFree(&mid);
      return out->n > 0;
    }
    case RE_ALT:
      (void)ReMatchAll(m, n->a, pos, out);
      (void)ReMatchAll(m, n->b, pos, out);
      return out->n > 0;
    case RE_GROUP:
    {
      size_t start = pos;
      RePos  inner;
      int    gi = n->group;
      int    i;

      memset(&inner, 0, sizeof inner);
      if (!ReMatchAll(m, n->a, pos, &inner))
        return 0;
      for (i = 0; i < inner.n; i++)
      {
        if (gi > 0 && gi < 16)
        {
          m->cap_start[gi] = start;
          m->cap_end[gi]   = inner.v[i];
        }
        (void)RePosAdd(out, inner.v[i]);
      }
      RePosFree(&inner);
      return out->n > 0;
    }
    case RE_STAR:
    {
      /* Bounded closure: start from pos, keep applying the operand to every
         position found so far until nothing new appears.  `count` per position
         is not tracked separately; the operand either consumes a byte or the
         closure stops, which keeps this terminating. */
      RePos cur;
      RePos next;
      int   round;
      int   i;
      int   maxround = n->max >= 0 ? n->max : (int)m->len + 1;

      memset(&cur, 0, sizeof cur);
      memset(&next, 0, sizeof next);
      if (!RePosAdd(&cur, pos))
        return 0;
      if (n->min <= 0 && !RePosAdd(out, pos))
      {
        RePosFree(&cur);
        return 0;
      }
      for (round = 0; round < maxround; round++)
      {
        int added = 0;

        RePosFree(&next);
        memset(&next, 0, sizeof next);
        for (i = 0; i < cur.n; i++)
        {
          RePos step;
          int   k;

          memset(&step, 0, sizeof step);
          if (!ReMatchAll(m, n->a, cur.v[i], &step))
            continue;
          for (k = 0; k < step.n; k++)
          {
            /* A position is only new when no earlier round reached it:
               comparing against the single source position let a rediscovered
               shallow position count as another application, so a{2,3} matched
               a single 'a'.  cur is the visited set, so membership there
               means the depth is already known. */
            int j;
            int fresh = 1;

            for (j = 0; j < cur.n; j++)
              if (step.v[k] == cur.v[j])
              {
                fresh = 0;
                break;
              }
            if (fresh)
            {
              int before = next.n;

              (void)RePosAdd(&next, step.v[k]);
              if (next.n != before)
                added = 1;
            }
          }
          RePosFree(&step);
        }
        if (!added)
          break;
        for (i = 0; i < next.n; i++)
        {
          (void)RePosAdd(&cur, next.v[i]);
          if (round + 1 >= n->min)
            (void)RePosAdd(out, next.v[i]);
        }
      }
      RePosFree(&cur);
      RePosFree(&next);
      return out->n > 0;
    }
    case RE_LOOK:
    {
      RePos probe;
      int   ok;

      memset(&probe, 0, sizeof probe);
      if (n->look_dir > 0)
        ok = ReMatchAll(m, n->a, pos, &probe);
      else
      {
        size_t s;
        int    found = 0;

        for (s = 0; s <= pos && !found; s++)
        {
          RePos e;
          int   i;

          memset(&e, 0, sizeof e);
          if (ReMatchAll(m, n->a, s, &e))
            for (i = 0; i < e.n; i++)
              if (e.v[i] == pos)
                found = 1;
          RePosFree(&e);
        }
        ok = found;
      }
      RePosFree(&probe);
      if (n->look_neg)
        ok = !ok;
      return ok ? RePosAdd(out, pos) : 0;
    }
    default:
      return RePosAdd(out, pos);
  }
}

/* ---- public -------------------------------------------------------------- */

HtsRegexp* HtsRegexpCompile(char const* pattern, int flags, size_t* err_offset)
{
  ReParser   ps;
  HtsRegexp* re;
  ReNode*    nodes;
  ReNode*    root;
  ptrdiff_t  delta;
  size_t     i;

  if (err_offset != NULL)
    *err_offset = 0;
  if (pattern == NULL)
    pattern = "";
  memset(&ps, 0, sizeof ps);
  ps.p     = pattern;
  ps.begin = pattern;
  ps.end   = pattern + strlen(pattern);
  ps.flags = flags;
  /* One up-front arena: each input character yields at most a handful of
     nodes (atom, a quantifier wrapper, a group or an alternative), so
     8*len+64 is far beyond any real pattern and guarantees the block never
     moves while the parser links nodes. */
  ps.ar = (ReArena*)calloc(1, sizeof(ReArena));
  if (ps.ar == NULL)
    return NULL;
  ps.ar->cap   = 8 * strlen(pattern) + 64;
  ps.ar->nodes = (ReNode*)calloc(ps.ar->cap, sizeof(ReNode));
  if (ps.ar->nodes == NULL)
  {
    free(ps.ar);
    return NULL;
  }
  root = ReParseAlt(&ps);
  if (ps.failed || root == NULL || ps.p != ps.end)
  {
    if (err_offset != NULL)
      *err_offset = (size_t)(ps.p - ps.begin);
    free(ps.ar->nodes);
    free(ps.ar);
    return NULL;
  }
  /* The arena never moved during the parse, so every a/b points into it.
     Copy the finished block out once and translate every pointer by the same
     delta, then the regexp owns one stable allocation. */
  nodes = (ReNode*)malloc(ps.ar->count * sizeof(ReNode));
  re    = (HtsRegexp*)calloc(1, sizeof(HtsRegexp));
  if (nodes == NULL || re == NULL)
  {
    free(nodes);
    free(re);
    free(ps.ar->nodes);
    free(ps.ar);
    return NULL;
  }
  memcpy(nodes, ps.ar->nodes, ps.ar->count * sizeof(ReNode));
  delta = (char*)nodes - (char*)ps.ar->nodes;
  for (i = 0; i < ps.ar->count; i++)
  {
    if (nodes[i].a != NULL)
      nodes[i].a = (ReNode*)((char*)nodes[i].a + delta);
    if (nodes[i].b != NULL)
      nodes[i].b = (ReNode*)((char*)nodes[i].b + delta);
  }
  re->root   = (ReNode*)((char*)root + delta);
  re->nodes  = nodes;
  re->groups = ps.groups;
  re->flags  = flags;
  free(ps.ar->nodes);
  free(ps.ar);
  return re;
}

void HtsRegexpFree(HtsRegexp* re)
{
  if (re == NULL)
    return;
  free(re->nodes);
  free(re);
}

int HtsRegexpGroupCount(HtsRegexp const* re)
{
  return re != NULL ? re->groups : 0;
}

int HtsRegexpSearch(HtsRegexp const* re, char const* text, size_t len,
                    size_t from, size_t* match_start, size_t* match_end)
{
  ReMatch m;
  size_t  pos;

  if (re == NULL || text == NULL)
    return 0;
  memset(&m, 0, sizeof m);
  m.text  = text;
  m.len   = len;
  m.flags = re->flags;
  /* leftmost match: the first start position that reaches any end position,
     and the longest match from that start */
  for (pos = from; pos <= len; pos++)
  {
    RePos ends;
    int   i;

    memset(&ends, 0, sizeof ends);
    if (ReMatchAll(&m, re->root, pos, &ends) && ends.n > 0)
    {
      size_t best = ends.v[0];

      for (i = 1; i < ends.n; i++)
        if (ends.v[i] > best)
          best = ends.v[i];
      if (match_start != NULL)
        *match_start = pos;
      if (match_end != NULL)
        *match_end = best;
      RePosFree(&ends);
      return 1;
    }
    RePosFree(&ends);
  }
  return 0;
}
