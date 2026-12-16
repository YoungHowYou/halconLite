/* tuple_ops.c -- HalconLite's tuple operators against the shipped answers
 *
 * tests/tuple_ops_data.h is generated from baseline/tuple_ops.txt, which holds
 * the shipped runtime's answers for 724 operator/input combinations. Cases whose
 * operator HalconLite does not implement yet answer 9055 and are counted as
 * "not implemented" instead of a mismatch, so the test stays useful while the
 * P4.1 batch grows.
 */

#define _CRT_SECURE_NO_WARNINGS

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>

#include "Halcon.h"
#include "hlib/HAlloc.h"
#include "hlib/HInstance.h"
#include "hlib/DBNew.h"

#include "hproc_internal.h"
#include "tuple_op.h"

#include "tuple_ops_data.h"

static int failures = 0;
static int compared = 0;
static int unimplemented = 0;

/* ---- input construction -------------------------------------------------- */

typedef struct
{
  char const* name;
  char        kind;   /* I long, D double, S string */
  int         num;
  INT4_8      ival[4];
  double      dval[4];
} InputSpec;

static InputSpec const g_inputs[] = {
    {"i3", 'I', 3, {1, -2, 3}, {0, 0, 0, 0}},
    {"one", 'I', 1, {7, 0, 0}, {0, 0, 0, 0}},
    {"d2", 'D', 2, {0, 0, 0}, {1.5, -2.25, 0, 0}},
    {"oned", 'D', 1, {0, 0, 0}, {2.5, 0, 0, 0}},
    {"s2", 'S', 2, {0, 0, 0}, {0, 0, 0, 0}},
    {"empty", 'I', 0, {0, 0, 0}, {0, 0, 0, 0}},
};

static InputSpec const* find_input(char const* name)
{
  size_t i;
  for (i = 0; i < sizeof(g_inputs) / sizeof(g_inputs[0]); i++)
    if (strcmp(g_inputs[i].name, name) == 0)
      return &g_inputs[i];
  return NULL;
}

/* The baseline was produced through F_create_tuple + F_set_*, i.e. multi
   element tuples are stored as MIXED containers with one Hcpar per element.
   The input builder reproduces exactly that shape. */
static bool make_input(HProcContext* ctx, int par, InputSpec const* spec)
{
  HProcParam** arr = (HProcParam**)*(void**)(void*)((unsigned char*)ctx +
                                                    HPROC_CTX_IN_CTRL_BASE);
  HProcParam*  slot = (HProcParam*)(void*)((unsigned char*)ctx +
                                           HPROC_CTX_IN_PARAM +
                                           (size_t)par * HPROC_PARAM_SIZE);
  int          i;

  memset(slot, 0, sizeof *slot);
  arr[par] = slot;

  if (spec->num == 0)
  {
    slot->type   = HPROC_PARAM_TYPE_LONG;
    slot->num    = 0;
    slot->elem.p = NULL;
    return true;
  }
  if (spec->num == 1)
  {
    if (spec->kind == 'I')
    {
      slot->value.l = spec->ival[0];
      slot->type    = HPROC_PARAM_TYPE_LONG;
      slot->elem.l  = &slot->value.l;
    }
    else if (spec->kind == 'D')
    {
      slot->value.d = spec->dval[0];
      slot->type    = HPROC_PARAM_TYPE_DOUBLE;
      slot->elem.d  = &slot->value.d;
    }
    else
    {
      slot->value.s = (char*)"ab";
      slot->type    = HPROC_PARAM_TYPE_STRING;
      slot->elem.s  = &slot->value.s;
    }
    slot->num = 1;
    return true;
  }
  {
    Hcpar* block = (Hcpar*)calloc((size_t)spec->num, sizeof(Hcpar));
    if (block == NULL)
      return false;
    for (i = 0; i < spec->num; i++)
    {
      if (spec->kind == 'I')
      {
        block[i].par.l = spec->ival[i];
        block[i].type  = 1;
      }
      else if (spec->kind == 'D')
      {
        block[i].par.d = spec->dval[i];
        block[i].type  = 2;
      }
      else
      {
        block[i].par.s = (char*)(i == 0 ? "ab" : "c");
        block[i].type  = 4;
      }
    }
    slot->type      = 8; /* MIXED_PAR */
    slot->num       = spec->num;
    slot->capacity  = spec->num;
    slot->flags     = 0;
    slot->elem.p = block;
  }
  return true;
}

static void free_inputs(HProcContext* ctx, int num)
{
  int i;
  for (i = 0; i < num; i++)
  {
    HProcParam** arr = (HProcParam**)*(void**)(void*)((unsigned char*)ctx +
                                                      HPROC_CTX_IN_CTRL_BASE);
    HProcParam*  slot = arr[i];
    if (slot != NULL && slot->capacity > 0 && slot->type == 8)
      free(slot->elem.p);
  }
}

/* ---- output description ------------------------------------------------- */

static void describe(HProcParam const* t, char* buf, size_t size)
{
  size_t used = 0;
  INT4_8 i;

  buf[0] = '\0';
  if (t->num == 0)
  {
    snprintf(buf, size, "0:");
    return;
  }
  if (t->type == HPROC_PARAM_TYPE_STRING)
  {
    used += (size_t)snprintf(buf + used, size - used, "s:");
    for (i = 0; i < t->num && used < size; i++)
    {
      char const* s = (t->elem.s != NULL) ? t->elem.s[i] : NULL;
      used += (size_t)snprintf(buf + used, size - used, "%s%s", i ? "|" : "",
                               s != NULL ? s : "");
    }
    return;
  }
  if (t->type == HPROC_PARAM_TYPE_LONG)
  {
    used += (size_t)snprintf(buf + used, size - used, "i:");
    for (i = 0; i < t->num && used < size; i++)
      used += (size_t)snprintf(buf + used, size - used, "%s%lld", i ? "|" : "", (long long)
                               t->elem.l[i]);
    return;
  }
  if (t->type == HPROC_PARAM_TYPE_DOUBLE)
  {
    used += (size_t)snprintf(buf + used, size - used, "d:");
    for (i = 0; i < t->num && used < size; i++)
      used += (size_t)snprintf(buf + used, size - used, "%s%.17g", i ? "|" : "",
                               t->elem.d[i]);
    return;
  }
  if (t->type == 8)
  {
    Hcpar const* e = (Hcpar const*)t->elem.p;
    used += (size_t)snprintf(buf + used, size - used, "m:");
    for (i = 0; i < t->num && used < size; i++)
    {
      used += (size_t)snprintf(buf + used, size - used, "%s", i ? "|" : "");
      if (e[i].type == 4)
        used += (size_t)snprintf(buf + used, size - used, "\"%s\"",
                                 e[i].par.s != NULL ? e[i].par.s : "");
      else if (e[i].type == 1)
        used += (size_t)snprintf(buf + used, size - used, "%lld",
                                 (long long)e[i].par.l);
      else if (e[i].type == 0x10)
        used += (size_t)snprintf(buf + used, size - used, "<handle>");
      else
        used += (size_t)snprintf(buf + used, size - used, "%.17g", e[i].par.d);
    }
    return;
  }
  snprintf(buf, size, "?type%d", (int)t->type);
}

/* Split one element of a "m:" list; returns the rest of the string. */
static char const* next_elem(char const* p, char* out, size_t size)
{
  size_t n = 0;
  bool   quoted = (*p == '"');

  if (quoted)
    p++;
  while (*p != '\0')
  {
    if (quoted)
    {
      if (*p == '"')
      {
        p++;
        break;
      }
    }
    else if (*p == '|')
      break;
    if (n + 1 < size)
      out[n++] = *p;
    p++;
  }
  out[n] = '\0';
  if (*p == '|')
    p++;
  return p;
}

static bool same_elem(char const* x, char const* y)
{
  char*  ex;
  char*  ey;
  double vx;
  double vy;

  if (strcmp(x, y) == 0)
    return true;
  vx = strtod(x, &ex);
  vy = strtod(y, &ey);
  if (ex == x || ey == y || *ex != '\0' || *ey != '\0')
    return false;
  return fabs(vx - vy) <= 1e-12 * (1.0 + fabs(vx) + fabs(vy));
}

static bool same_mixed(char const* a, char const* b)
{
  char x[128];
  char y[128];

  while (*a != '\0' || *b != '\0')
  {
    a = next_elem(a, x, sizeof x);
    b = next_elem(b, y, sizeof y);
    if (!same_elem(x, y))
      return false;
    if (*a == '\0' && *b == '\0')
      return true;
  }
  return *a == '\0' && *b == '\0';
}

/* Numbers compare through their value so "1" and "1.0" agree, while the type
   prefix ("i:" / "d:" / "s:") still has to match. */
static bool same_output(char const* got, char const* want)
{
  if (strcmp(got, want) == 0)
    return true;
  if (got[0] != want[0] || got[1] != ':' || want[1] != ':')
    return false;
  if (got[0] == 'm' && want[0] == 'm')
    return same_mixed(got + 2, want + 2);
  /* tolerate 1 vs 1.0 inside numeric lists */
  if (got[0] == 'i' || got[0] == 'd')
  {
    char const* a = got + 2;
    char const* b = want + 2;
    while (*a != '\0' && *b != '\0')
    {
      char* ea;
      char* eb;
      double va = strtod(a, &ea);
      double vb = strtod(b, &eb);
      if (ea == a || eb == b)
        return false;
      /* different libm implementations differ in the last ulp */
      if (fabs(va - vb) > 1e-12 * (1.0 + fabs(va) + fabs(vb)))
        return false;
      a = (*ea == '|') ? ea + 1 : ea;
      b = (*eb == '|') ? eb + 1 : eb;
    }
    return *a == '\0' && *b == '\0';
  }
  return false;
}

/* ---- the driver --------------------------------------------------------- */

static void run_case(HtsTupleCase const* tc)
{
  Hproc_handle  ph = NULL;
  HProcInstance* proc;
  HProcContext*  ctx;
  HProcParam*    out;
  HProcParam**   outctrl;
  char           got[512];
  char           inputs[128];
  char*          tok;
  int            par = 0;

  if (HCreateHProc(tc->opid, &ph) != H_MSG_OK || ph == NULL)
  {
    printf("FAIL %s/%s: cannot create an instance\n", tc->name, tc->inputs);
    failures++;
    return;
  }
  proc = (HProcInstance*)ph;
  ctx  = proc->ctx;

  strncpy(inputs, tc->inputs, sizeof inputs - 1);
  inputs[sizeof inputs - 1] = '\0';
  for (tok = strtok(inputs, ","); tok != NULL; tok = strtok(NULL, ","))
  {
    InputSpec const* spec = find_input(tok);
    if (spec == NULL || !make_input(ctx, par, spec))
    {
      HDeleteHProc(ph, false, H_MSG_OK);
      return;
    }
    par++;
  }

  /* bind the output control slot like HcInitOCL does */
  outctrl = (HProcParam**)*(void**)(void*)((unsigned char*)ctx +
                                           HPROC_CTX_OUT_CTRL_BASE);
  out = (HProcParam*)(void*)((unsigned char*)ctx + HPROC_CTX_OUT_PARAM);
  memset(out, 0, sizeof *out);
  outctrl[0] = out;
  *((uint32_t*)(void*)((unsigned char*)ctx + HPROC_CTX_INIT_OC_BITS)) |= 1u;

  if (CCallHProc(ph) == 9055)
  {
    unimplemented++;
    free_inputs(ctx, par);
    HDeleteHProc(ph, false, H_MSG_OK);
    return;
  }

  describe(out, got, sizeof got);
  compared++;
  if (!same_output(got, tc->output))
  {
    if (failures < 25)
      printf("FAIL %s(%s): want %s got %s\n", tc->name, tc->inputs,
             tc->output, got);
    failures++;
  }

  /* An operator allocated block carries the two word tuple header in front of
     the payload, but the payload itself comes from HXAlloc (see
     HtsOutBlockAlloc in hlib/tuple/tuple_op.c), so it has to go back through
     HXFreeGeneral -- the C runtime heap is a different one. */
  if (out->flags & HPROC_PARAM_FLAG_HTS_BLOCK)
    HXFreeGeneral(NULL, (size_t*)out->elem.p - 2);
  free_inputs(ctx, par);
  HDeleteHProc(ph, false, H_MSG_OK);
}

/* tuple_rand has no reference answer: the shipped runtime answers a fresh
   sequence on every call, and `srand (0)` does not make it repeatable
   (measured: two rand (3) calls in one hrun process already differ). Only the
   contract is checked here -- N doubles, each in [0,1). */
static void run_rand_shape(void)
{
  Hproc_handle   ph = NULL;
  HProcInstance* proc;
  HProcContext*  ctx;
  HProcParam*    out;
  HProcParam**   outctrl;
  int            k;

  if (HCreateHProc(114, &ph) != H_MSG_OK || ph == NULL)
  {
    printf("FAIL tuple_rand: cannot create an instance\n");
    failures++;
    return;
  }
  proc = (HProcInstance*)ph;
  ctx  = proc->ctx;
  if (!make_input(ctx, 0, find_input("one")))
  {
    HDeleteHProc(ph, false, H_MSG_OK);
    return;
  }
  outctrl = (HProcParam**)*(void**)(void*)((unsigned char*)ctx +
                                           HPROC_CTX_OUT_CTRL_BASE);
  out = (HProcParam*)(void*)((unsigned char*)ctx + HPROC_CTX_OUT_PARAM);
  memset(out, 0, sizeof *out);
  outctrl[0] = out;
  *((uint32_t*)(void*)((unsigned char*)ctx + HPROC_CTX_INIT_OC_BITS)) |= 1u;

  compared++;
  if (CCallHProc(ph) != H_MSG_OK)
  {
    printf("FAIL tuple_rand: call failed\n");
    failures++;
  }
  else if (out->type != 2 || out->num != 7)
  {
    printf("FAIL tuple_rand: want 7 doubles, got type %d num %lld\n",
           (int)out->type, (long long)out->num);
    failures++;
  }
  else
  {
    for (k = 0; k < 7; k++)
    {
      double v = out->elem.d[k];

      if (!(v >= 0.0 && v < 1.0))
      {
        printf("FAIL tuple_rand: element %d is %g, outside [0,1)\n", k, v);
        failures++;
        break;
      }
    }
  }
  if (out->flags & HPROC_PARAM_FLAG_HTS_BLOCK)
    HXFreeGeneral(NULL, (size_t*)out->elem.p - 2);
  free_inputs(ctx, 1);
  HDeleteHProc(ph, false, H_MSG_OK);
}

int main(void)
{
  int i;

  /* unbuffered, so a crash does not swallow the cases that already ran */
  setvbuf(stdout, NULL, _IONBF, 0);

  for (i = 0; i < HTS_TUPLE_CASE_COUNT; i++)
    run_case(&g_tuple_cases[i]);
  run_rand_shape();

  printf("tuple_ops: %d compared, %d not implemented, %d failure(s)\n",
         compared, unimplemented, failures);
  return failures == 0 ? 0 : 1;
}