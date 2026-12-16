/*****************************************************************************
 * hcomp -- HALCON extension package compiler (reimplementation)
 *****************************************************************************
 *
 * Only the `-H -u -p<package> <def-files>` path is reproduced, which is what a
 * user needs to build an extension package. Every rule below was measured
 * against the shipped bin/hcomp.exe (version 24.11) with 11 real .def files
 * from an existing package tree plus targeted probe inputs; see
 * docs/HANDOVER.md section 16.11 for the evidence table.
 *
 * The .def format is HALCON's own text format, not XML:
 *
 *   <logical><- <physical>[<inObj>:<outObj>:<inCtrl>:<outCtrl>]
 *   short.english
 *     one line of help;
 *   module
 *     foundation;
 *   parallelization
 *     process_exclusively: false;
 *     process_locally:     false;
 *     process_mutual:      false;
 *     method:              none;
 *   parameter
 *     <Name>:              input_control;
 *     sem_type:            string;
 *     default_type:        string;
 *     multivalue:          false;
 *
 * A key alone on a line takes its value from the next indented line
 * (`module` above); a key with a colon takes it inline.
 *****************************************************************************/

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HTS_HCOMP_VERSION "24.11"

/* Operators per generated HSystemN function, measured on the shipped output. */
#define HTS_OPS_PER_FUNCTION 20

/* ------------------------------------------------------------- utilities */

static void* HtsAlloc(size_t n)
{
  void* p = calloc(1, n ? n : 1);
  if (p == NULL)
  {
    fprintf(stderr, "hcomp: out of memory\n");
    exit(1);
  }
  return p;
}

static char* HtsDup(char const* s)
{
  size_t n;
  char*  p;

  if (s == NULL)
    return NULL;
  n = strlen(s);
  p = (char*)HtsAlloc(n + 1);
  memcpy(p, s, n);
  return p;
}

static char* HtsDupRange(char const* s, size_t n)
{
  char* p = (char*)HtsAlloc(n + 1);
  memcpy(p, s, n);
  return p;
}

/* Trim leading and trailing blanks (and a trailing semicolon), in place. */
static char* HtsTrim(char* s)
{
  char* e;

  while (*s == ' ' || *s == '\t')
    s++;
  e = s + strlen(s);
  while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' ||
                   e[-1] == '\n' || e[-1] == ';'))
    e--;
  *e = '\0';
  return s;
}

typedef struct
{
  char** item;
  int    num;
  int    cap;
} HtsList;

static void HtsListPush(HtsList* l, char const* s)
{
  if (l->num == l->cap)
  {
    int   cap = l->cap ? l->cap * 2 : 8;
    char** p = (char**)HtsAlloc((size_t)cap * sizeof(char*));
    if (l->num > 0)
      memcpy(p, l->item, (size_t)l->num * sizeof(char*));
    free(l->item);
    l->item = p;
    l->cap  = cap;
  }
  l->item[l->num++] = HtsDup(s);
}

/* Split "a,b,c" into the list; empty pieces are skipped. */
static void HtsSplitList(HtsList* l, char const* s, size_t len)
{
  size_t start = 0;
  size_t i;

  for (i = 0; i <= len; i++)
  {
    if (i == len || s[i] == ',')
    {
      size_t b = start, e = i;
      while (b < e && (s[b] == ' ' || s[b] == '\t'))
        b++;
      while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t'))
        e--;
      if (e > b)
        HtsListPush(l, HtsDupRange(s + b, e - b));
      start = i + 1;
    }
  }
}

/* ---------------------------------------------------------------- model */

typedef struct
{
  char* name;
  char* dir;   /* input_control / output_control / input_object / ... */
  char* sem_type;
  char* type_list;
  char* default_type;
  char* multivalue;
  int   line;     /* line of `Name: direction;`, for diagnostics */
  int   tl_line;  /* line of `type_list: ...` */
} HtsParam;

typedef struct
{
  char* logical;
  char* physical;
  HtsList inobj, outobj, inctrl, outctrl;
  HtsParam* param;
  int       nparam;
  int       capparam;
  char*     module;
  int       par_excl;   /* -1 not given, 0 false, 1 true */
  int       par_loc;
  int       par_mut;
  char*     par_method;
  int       has_par_block;
  char*     file;         /* source .def, for diagnostics */
  int       line;         /* line of the operator declaration */
  int       module_line;  /* line of the module keyword */
} HtsOp;

typedef struct
{
  HtsOp* op;
  int    num;
  int    cap;
} HtsDef;

static HtsOp* HtsDefAdd(HtsDef* d)
{
  if (d->num == d->cap)
  {
    int    cap = d->cap ? d->cap * 2 : 16;
    HtsOp* p   = (HtsOp*)HtsAlloc((size_t)cap * sizeof(HtsOp));
    if (d->num > 0)
      memcpy(p, d->op, (size_t)d->num * sizeof(HtsOp));
    free(d->op);
    d->op  = p;
    d->cap = cap;
  }
  memset(&d->op[d->num], 0, sizeof(HtsOp));
  d->op[d->num].par_excl  = -1;
  d->op[d->num].par_loc   = -1;
  d->op[d->num].par_mut   = -1;
  return &d->op[d->num++];
}

static HtsParam* HtsOpAddParam(HtsOp* op, int line)
{
  if (op->nparam == op->capparam)
  {
    int       cap = op->capparam ? op->capparam * 2 : 8;
    HtsParam* p   = (HtsParam*)HtsAlloc((size_t)cap * sizeof(HtsParam));
    if (op->nparam > 0)
      memcpy(p, op->param, (size_t)op->nparam * sizeof(HtsParam));
    free(op->param);
    op->param    = p;
    op->capparam = cap;
  }
  memset(&op->param[op->nparam], 0, sizeof(HtsParam));
  op->param[op->nparam].line = line;
  return &op->param[op->nparam++];
}

/* --------------------------------------------------------------- parsing */

/* Parse one .def file into `def`. Returns 0 on success. */
static int HtsParseDef(HtsDef* def, char const* path)
{
  FILE*  f;
  char*  buf;
  long   size;
  char*  p;
  HtsOp*   cur = NULL;
  HtsParam* curpar = NULL;
  int    pending = 0; /* 1 = module, 2 = parallelization */

  f = fopen(path, "rb");
  if (f == NULL)
  {
    fprintf(stderr, "hcomp: cannot open '%s'\n", path);
    return 1;
  }
  fseek(f, 0, SEEK_END);
  size = ftell(f);
  fseek(f, 0, SEEK_SET);
  buf = (char*)HtsAlloc((size_t)size + 1);
  if (size > 0 && fread(buf, 1, (size_t)size, f) != (size_t)size)
  {
    fclose(f);
    free(buf);
    fprintf(stderr, "hcomp: cannot read '%s'\n", path);
    return 1;
  }
  fclose(f);
  buf[size] = '\0';

  p = buf;
  {
    int lineno = 0;
  while (*p != '\0')
  {
    char* line = p;
    char* end;
    char* s;
    int   indented;

    /* split one line */
    end = strchr(p, '\n');
    if (end != NULL)
    {
      *end = '\0';
      p    = end + 1;
    }
    else
    {
      p += strlen(p);
    }
    {
      size_t n = strlen(line);
      while (n > 0 && (line[n - 1] == '\r'))
        line[--n] = '\0';
    }
    lineno++;
    if (line[0] == '\0')
      continue;
    s = line;
    while (*s == ' ' || *s == '\t')
      s++;
    if (*s == '\0' || *s == '#')
      continue;
    indented = (line[0] == ' ' || line[0] == '\t');

    /* operator declaration: name <- name[...] */
    if (!indented)
    {
      char* arrow = strstr(s, "<-");
      if (arrow != NULL)
      {
        char* br = strchr(arrow, '[');
        char* name_end = arrow;
        char* phys;
        if (br != NULL)
        {
          char* close = strchr(br, ']');
          char* box;
          char* f1;

          while (name_end > s && (name_end[-1] == ' ' || name_end[-1] == '\t'))
            name_end--;
          cur = HtsDefAdd(def);
          cur->file = HtsDup(path);
          cur->line = lineno;
          cur->logical = HtsDupRange(s, (size_t)(name_end - s));
          phys = arrow + 2;
          while (*phys == ' ' || *phys == '\t')
            phys++;
          {
            char* pe = br;
            while (pe > phys && (pe[-1] == ' ' || pe[-1] == '\t'))
              pe--;
            cur->physical = HtsDupRange(phys, (size_t)(pe - phys));
          }
          curpar  = NULL;
          pending = 0;
          if (close == NULL)
            continue;
          box = br + 1;
          *close = '\0';
          /* four colon separated groups */
          f1 = box;
          {
            char* g[4];
            int   k = 0;
            char* q = box;
            g[k++] = q;
            while (*q != '\0' && k < 4)
            {
              if (*q == ':')
              {
                *q = '\0';
                g[k++] = q + 1;
              }
              q++;
            }
            while (k < 4)
              g[k++] = q; /* empty */
            HtsSplitList(&cur->inobj, g[0], strlen(g[0]));
            HtsSplitList(&cur->outobj, g[1], strlen(g[1]));
            HtsSplitList(&cur->inctrl, g[2], strlen(g[2]));
            HtsSplitList(&cur->outctrl, g[3], strlen(g[3]));
          }
          (void)f1;
          continue;
        }
      }
    }

    if (cur == NULL)
      continue;

    if (!indented)
    {
      char* colon;
      pending = 0;
      if (strcmp(s, "parameter") == 0)
      {
        curpar = HtsOpAddParam(cur, lineno + 1);
        continue;
      }
      colon = strchr(s, ':');
      if (colon != NULL)
      {
        char* k;
        char* v;
        *colon = '\0';
        k = HtsTrim(s);
        v = HtsTrim(colon + 1);
        if (strcmp(k, "module") == 0)
        {
          cur->module = HtsDup(v);
          cur->module_line = lineno;
        }
        else if (strcmp(k, "parallelization") == 0)
        {
          cur->has_par_block = 1;
          cur->par_excl = cur->par_loc = cur->par_mut = -1;
          cur->par_method = NULL;
        }
        continue;
      }
      if (strcmp(s, "module") == 0)
      {
        pending = 1;
        curpar  = NULL;
        continue;
      }
      if (strcmp(s, "parallelization") == 0)
      {
        pending = 2;
        curpar  = NULL;
        cur->has_par_block = 1;
        cur->par_excl = cur->par_loc = cur->par_mut = -1;
        cur->par_method = NULL;
        continue;
      }
      continue;
    }

    /* indented line */
    {
      char* t = HtsTrim(s);
      if (pending == 1)
      {
        cur->module = HtsDup(t);
        cur->module_line = lineno;
        pending     = 0;
        continue;
      }
      if (pending == 2)
      {
        char* colon = strchr(t, ':');
        if (colon != NULL)
        {
          char* k;
          char* v;
          *colon = '\0';
          k = HtsTrim(t);
          v = HtsTrim(colon + 1);
          if (strcmp(k, "process_exclusively") == 0)
            cur->par_excl = (strcmp(v, "true") == 0);
          else if (strcmp(k, "process_locally") == 0)
            cur->par_loc = (strcmp(v, "true") == 0);
          else if (strcmp(k, "process_mutual") == 0)
            cur->par_mut = (strcmp(v, "true") == 0);
          else if (strcmp(k, "method") == 0)
            cur->par_method = HtsDup(v);
        }
        continue;
      }
      if (curpar != NULL)
      {
        char* colon = strchr(t, ':');
        char* k;
        char* v;
        if (colon == NULL)
          continue;
        *colon = '\0';
        k = HtsTrim(t);
        v = HtsTrim(colon + 1);
        if (curpar->name == NULL)
        {
          curpar->name = HtsDup(k);
          curpar->dir  = HtsDup(v);
        }
        else if (strcmp(k, "sem_type") == 0)
          curpar->sem_type = HtsDup(v);
        else if (strcmp(k, "type_list") == 0)
        {
          curpar->type_list = HtsDup(v);
          curpar->tl_line   = lineno;
        }
        else if (strcmp(k, "default_type") == 0)
          curpar->default_type = HtsDup(v);
        else if (strcmp(k, "multivalue") == 0)
          curpar->multivalue = HtsDup(v);
      }
    }
  }

  }
  free(buf);
  return 0;
}

/* ------------------------------------------------------------ generation */

/* Module keywords in the shipped order; the value written to the C file is
   1ul << index. Measured: foundation -> 1ul, calibration -> 2ul,
   matching -> 256ul (index 8). */
static char const* const g_modules[] = {
    "foundation",
    "calibration",
    "metrology_1d",
    "metrology_2d",
    "metrology_3d",
    "bar_code",
    "data_code",
    "ocr_ocv",
    "matching",
    "deep_learning_enhanced",
    "deep_learning_professional",
    NULL};

static int HtsModuleValue(char const* name)
{
  int i;

  if (name == NULL || name[0] == '\0')
    return 1; /* no module given -> foundation */
  for (i = 0; g_modules[i] != NULL; i++)
    if (strcmp(g_modules[i], name) == 0)
      return 1 << i;
  return 0;
}

/* Type character of one control parameter.
 *
 * Measured on the shipped hcomp: the character is the first letter of
 * `default_type`, upper cased when `multivalue` is true or optional.
 * sem_type and type_list do not influence it. Evidence: 174 parameters across
 * 11 real .def files gave a single consistent mapping with zero mismatches,
 * and probe inputs confirmed handle+true -> 'H' and string+optional -> 'S'. */
static char HtsTypeChar(HtsParam const* p)
{
  char c = 'i'; /* the shipped default when default_type is missing */

  /* `real` becomes 'f' (float), not 'r': measured on the shipped compiler,
     which answers f/F for every real parameter across all samples. The four
     default_type values that occur in practice are integer, real, string and
     handle. */
  if (p->default_type != NULL)
  {
    if (strcmp(p->default_type, "integer") == 0)
      c = 'i';
    else if (strcmp(p->default_type, "real") == 0)
      c = 'f';
    else if (strcmp(p->default_type, "string") == 0)
      c = 's';
    else if (strcmp(p->default_type, "handle") == 0)
      c = 'h';
  }
  if (p->multivalue != NULL &&
      (strcmp(p->multivalue, "true") == 0 ||
       strcmp(p->multivalue, "optional") == 0))
    c = (char)toupper((unsigned char)c);
  return c;
}

/* Collect the type characters of `names` in declaration order. Returns a
   newly allocated string, or NULL when the list is empty. */
static char* HtsTypeString(HtsOp const* op, HtsList const* names)
{
  char* s;
  int   i;

  if (names->num <= 0)
    return NULL;
  s = (char*)HtsAlloc((size_t)names->num + 1);
  for (i = 0; i < names->num; i++)
  {
    int       j;
    HtsParam* found = NULL;
    for (j = 0; j < op->nparam; j++)
      if (op->param[j].name != NULL && strcmp(op->param[j].name, names->item[i]) == 0)
      {
        found = &op->param[j];
        break;
      }
    s[i] = found != NULL ? HtsTypeChar(found) : 'i';
  }
  return s;
}

/* Parallelization keyword. Priority measured with probes:
   exclusively > mutual > locally > no restriction. */
static char const* HtsParKeyword(HtsOp const* op)
{
  if (!op->has_par_block)
    return "HAG_PAR_LOCAL";
  if (op->par_excl == 1)
    return "HAG_PAR_EXCLUSIVE";
  if (op->par_mut == 1)
    return "HAG_PAR_MUTUAL";
  if (op->par_loc == 1)
    return "HAG_PAR_LOCAL";
  return "HAG_PAR_NO_RESTRICT";
}

/* Validation the shipped compiler performs.
 *
 * The three messages below were captured verbatim from bin/hcomp.exe; the exit
 * status is 1. A valid .def therefore has to pass all of them, and HalconLite
 * refuses the same inputs instead of emitting code that would misregister the
 * operator at run time.
 *
 *   hcomp error: "f.def", line 5: in operator 'x': module 'nosuchmodule' not allowed.
 *   hcomp error: "f.def", line 25: wrong parameter name in operator o: 'c10' instead of 'c03'.
 *   hcomp error: "f.def", line 9: in operator 'o': slot 'type_list': parameter 'image' not allowed.
 *
 * Note that duplicate operator names are NOT rejected (measured), so they are
 * accepted here as well.
 */
static int HtsValidate(HtsDef const* def)
{
  int i;

  for (i = 0; i < def->num; i++)
  {
    HtsOp const* op = &def->op[i];
    int          k;
    int          pi;

    if (HtsModuleValue(op->module) == 0)
    {
      fprintf(stderr,
              "hcomp error: \"%s\", line %d: in operator '%s': module '%s' "
              "not allowed.\n",
              op->file ? op->file : "?", op->module_line,
              op->logical ? op->logical : "?", op->module);
      return 1;
    }

    /* the operator box lists the parameters in the same order as the
       parameter blocks, slot by slot */
    pi = 0;
    {
      HtsList const* slots[4];
      int            si;
      slots[0] = &op->inobj;
      slots[1] = &op->outobj;
      slots[2] = &op->inctrl;
      slots[3] = &op->outctrl;
      for (si = 0; si < 4; si++)
      {
        for (k = 0; k < slots[si]->num; k++)
        {
          if (pi >= op->nparam)
          {
            /* the box names a parameter that has no block, so there is no
               default_type for it -- captured from the shipped compiler */
            fprintf(stderr,
                    "hcomp error: \"%s\", line %d: no default_type for "
                    "parameter '%s'\n",
                    op->file ? op->file : "?", op->line, slots[si]->item[k]);
            return 1;
          }
          if (op->param[pi].name != NULL &&
              strcmp(op->param[pi].name, slots[si]->item[k]) != 0)
          {
            fprintf(stderr,
                    "hcomp error: \"%s\", line %d: wrong parameter name in "
                    "operator %s: '%s' instead of '%s'.\n",
                    op->file ? op->file : "?", op->param[pi].line,
                    op->logical ? op->logical : "?", op->param[pi].name,
                    slots[si]->item[k]);
            return 1;
          }
          pi++;
        }
      }
    }

    /* an iconic parameter carries sem_type only; a type_list on it is an error */
    for (k = 0; k < op->nparam; k++)
    {
      char const* dir = op->param[k].dir;
      if (dir != NULL && (strcmp(dir, "input_object") == 0 ||
                          strcmp(dir, "output_object") == 0))
      {
        if (op->param[k].type_list != NULL)
        {
          fprintf(stderr,
                  "hcomp error: \"%s\", line %d: in operator '%s': slot "
                  "'type_list': parameter '%s' not allowed.\n",
                  op->file ? op->file : "?", op->param[k].tl_line,
                  op->logical ? op->logical : "?", op->param[k].type_list);
          return 1;
        }
      }
    }
  }
  return 0;
}
static void HtsPutHeader(FILE* f)
{
  fputs("/***********************************************************\n"
        " * File generated by the HALCON-Compiler hcomp version "
        HTS_HCOMP_VERSION "\n"
        " * Usage: Initialization of operator table\n"
        " *\n"
        " * Software by: MVTec Software GmbH, www.mvtec.com\n"
        " ***********************************************************/\n"
        "\n"
        "\n"
        "#ifndef H_BUILD_WITH_HLIBXPI\n"
        "#  ifndef __APPLE__\n"
        "#    include \"Halcon.h\"\n"
        "#    include \"HCtype.h\"\n"
        "#  else\n"
        "#    ifndef HC_LARGE_IMAGES\n"
        "#      include <HALCON/Halcon.h>\n"
        "#      include <HALCON/HCtype.h>\n"
        "#    else\n"
        "#      include <HALCONxl/Halcon.h>\n"
        "#      include <HALCONxl/HCtype.h>\n"
        "#    endif\n"
        "#  endif\n"
        "#else\n"
        "#  include \"HlibXpi.h\"\n"
        "#endif\n",
        f);
}

/* Emit the HOIID block of one operator. `xid` is its index in the generated
   (reversed) order. */
static void HtsPutOpBlock(FILE* f, HtsOp const* op, int xid)
{
  char* t;

  t = HtsTypeString(op, &op->inctrl);
  if (t != NULL)
  {
    fprintf(f, "  HCkP(HXPkgSetOpInfo(xid,%d,HOIID_ParameterType,0,\"%s\"));\n",
            xid, t);
    free(t);
  }
  t = HtsTypeString(op, &op->outctrl);
  if (t != NULL)
  {
    fprintf(f, "  HCkP(HXPkgSetOpInfo(xid,%d,HOIID_ParameterType,1,\"%s\"));\n",
            xid, t);
    free(t);
  }
  fprintf(f,
          "  HCkP(HXPkgSetOpInfo(xid,%d,HOIID_NumInpObjPar,%d));\n"
          "  HCkP(HXPkgSetOpInfo(xid,%d,HOIID_NumOutpObjPar,%d));\n"
          "  HCkP(HXPkgSetOpInfo(xid,%d,HOIID_NumInpCtrlPar,%d));\n"
          "  HCkP(HXPkgSetOpInfo(xid,%d,HOIID_NumOutpCtrlPar,%d));\n"
          "  HCkP(HXPkgSetOpInfo(xid,%d,HOIID_LogicalName,\"%s\"));\n"
          "  HCkP(HXPkgSetOpInfo(xid,%d,HOIID_PhysicalName,\"%s\"));\n"
          "  HCkP(HXPkgSetOpInfo(xid,%d,HOIID_procedure,%s));\n"
          "  HCkP(HXPkgSetOpInfo(xid,%d,HOIID_module,%dul));\n"
          "  HCkP(HXPkgSetOpInfo(xid,%d,HOIID_process_excl_local,%s));\n",
          xid, op->inobj.num, xid, op->outobj.num, xid, op->inctrl.num, xid,
          op->outctrl.num, xid, op->logical ? op->logical : "", xid,
          op->physical ? op->physical : "", xid, op->physical ? op->physical : "",
          xid, HtsModuleValue(op->module), xid, HtsParKeyword(op));

  /* Only the unrestricted case carries the parallelization cost block; this
     was measured on all four keyword outcomes. */
  if (strcmp(HtsParKeyword(op), "HAG_PAR_NO_RESTRICT") == 0)
  {
    fprintf(f,
            "#ifndef HC_NO_COMPUTE_DEVICES\n"
            "  HCkP(HXPkgSetOpInfo(xid,%d,HOIID_compute_device,0));\n"
            "#endif\n"
            "  HCkP(HXPkgSetOpInfo(xid,%d,HOIID_parallelization,0));\n"
            "  HCkP(HXPkgSetOpInfo(xid,%d,HOIID_aopCost,NULL));\n"
            "  HCkP(HXPkgSetOpInfo(xid,%d,HOIID_numCost,0));\n"
            "  HCkP(HXPkgSetOpInfo(xid,%d,HOIID_parallelMinCosts,0));\n"
            "  HCkP(HXPkgSetOpInfo(xid,%d,HOIID_parallelRegionsplit,0));\n",
            xid, xid, xid, xid, xid, xid);
  }
}

/* Write H<Package>.c for `def`. Operators are emitted in reverse .def order,
   which is what the shipped compiler does (verified on all 11 samples). */
static int HtsWriteHFile(HtsDef const* def, char const* package)
{
  char  name[512];
  FILE* f;
  int   i;

  snprintf(name, sizeof(name), "H%s.c", package);
  f = fopen(name, "wb");
  if (f == NULL)
  {
    fprintf(stderr, "hcomp: cannot write '%s'\n", name);
    return 1;
  }

  HtsPutHeader(f);

  for (i = def->num - 1; i >= 0; i--)
    fprintf(f, "Herror %s(Hproc_handle proc_id);\n",
            def->op[i].physical ? def->op[i].physical : "");

  fputs("\n\n\n", f);

  /* The shipped compiler splits the table into functions of at most 20
     operators each: HSystem0, HSystem1, ... Measured on HCVRegion.c (40
     operators -> HSystem0=20 + HSystem1=20) and HOpenCV.c (56 -> 20+20+16). */
  {
    int chunk = 0;
    int start;
    for (start = 0; start < def->num; start += HTS_OPS_PER_FUNCTION, chunk++)
    {
      int stop = start + HTS_OPS_PER_FUNCTION;
      int k;

      if (stop > def->num)
        stop = def->num;
      fprintf(f, "static Herror HSystem%d(int32_t xid)\n{\n", chunk);
      for (k = start; k < stop; k++)
      {
        HtsPutOpBlock(f, &def->op[def->num - 1 - k], k);
        fputc('\n', f);
      }
      fputs("return H_MSG_OK;\n}\n", f);
      if (stop < def->num)
        fputc('\n', f);
    }
  }

  fputs("/******************************/\n"
        "\n"
        "\n"
        "\n"
        "HINT m_offset = -1;\n"
        "\n",
        f);
  fprintf(f,
          "extern HUserExport int H%sGetOffset()\n"
          "{\n"
          "  return m_offset;\n"
          "}\n"
          "\n"
          "\n"
          "HUserExport Herror HXPkgInit(int32_t xpkg_id)\n"
          "{\n"
          "\n"
          "  int32_t osid;\n"
          "  HCkP(HXPkgOpenId(xpkg_id, HALCON_VERSION_CODE,"
          "H_OPERATOR_INFO_DERIVATE, %d, &osid));\n"
          "  m_offset = osid;\n"
          "\n",
          package, def->num);
  {
    int chunk;
    int nchunks = (def->num + HTS_OPS_PER_FUNCTION - 1) / HTS_OPS_PER_FUNCTION;
    for (chunk = 0; chunk < nchunks; chunk++)
      fprintf(f, "  HCkP(HSystem%d(xpkg_id));\n", chunk);
  }
  fputs("  return H_MSG_OK;\n"
        "}\n",
        f);

  fclose(f);
  return 0;
}

/* ------------------------------------------------------------------ main */

int main(int argc, char** argv)
{
  HtsDef   def;
  char*    package = NULL;
  int      mode_h = 0;
  int      user_ext = 0;
  char**   files;
  int      nfiles = 0;
  int      i;
  int      rc;

  memset(&def, 0, sizeof(def));
  files = (char**)HtsAlloc((size_t)(argc > 0 ? argc : 1) * sizeof(char*));

  for (i = 1; i < argc; i++)
  {
    char const* a = argv[i];
    if (a[0] == '-')
    {
      if (strcmp(a, "-H") == 0)
        mode_h = 1;
      else if (strcmp(a, "-u") == 0)
        user_ext = 1;
      else if (a[1] == 'p' && a[2] != '\0')
        package = HtsDup(a + 2);
      else if (strcmp(a, "-p") == 0 && i + 1 < argc)
        package = HtsDup(argv[++i]);
      else if (strcmp(a, "-W") == 0)
        ; /* warnings off: nothing to do yet */
      else if (strcmp(a, "-I") == 0)
        ; /* HlibXpi: handled by the -u path */
      else if (a[1] == 'l' || a[1] == 'a' || a[1] == 'f' || a[1] == 'i' ||
               a[1] == 'x')
        ; /* language / author / copyright / include-exclude: accepted */
      else
      {
        fprintf(stderr, "hcomp: unknown option '%s'\n", a);
        return 1;
      }
    }
    else
    {
      files[nfiles++] = argv[i];
    }
  }

  if (!mode_h || !user_ext || package == NULL || nfiles == 0)
  {
    fprintf(stderr,
            "This is the HALCON compiler 'hcomp' version " HTS_HCOMP_VERSION
            "\n\n"
            "Usage: hcomp -(H|C|P|X|N|Y|M|Rxxx|T) -u [-p<package>] <options>"
            " <def-files>\n\n"
            "This build supports the extension package build only:\n"
            "  hcomp -H -u -p<package> <def-files>\n");
    return 1;
  }

  for (i = 0; i < nfiles; i++)
    if (HtsParseDef(&def, files[i]) != 0)
      return 1;

  if (def.num == 0)
  {
    fprintf(stderr, "hcomp: no operator defined in the given files\n");
    return 1;
  }

  if (HtsValidate(&def) != 0)
    return 1;

  rc = HtsWriteHFile(&def, package);
  free(package);
  free(files);
  return rc;
}