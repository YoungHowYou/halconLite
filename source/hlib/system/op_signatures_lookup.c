/*****************************************************************************
 * op_signatures_lookup.c -- lookup over the generated argument table
 *****************************************************************************
 *
 * A linear scan of 2312 entries is what the first version did, and it is called
 * from EngPreDeclare for every statement of every procedure call: fib(20) alone
 * makes 21891 calls, each one asking about its own statements, which came to
 * tens of millions of strcmp and made test_jit_speedup.hdev take minutes.
 *
 * The table is indexed into an open addressed hash table, published through an
 * interlocked pointer so that concurrent first use cannot hand a half built
 * table to another thread -- producer_consumer runs procedures in several
 * threads.
 *
 * The index is validated against g_op_signatures_count on every lookup: a
 * lookup can run from a static initializer, before op_signatures.c's own
 * dynamic initializer assigned the shipped count, and a count of 0 would
 * otherwise publish an empty index that stays cached for the whole process.
 * A mismatch (also caused by an extension package appending operators) triggers
 * one rebuild under the same single-builder gate.
 *
 *****************************************************************************/

#include <windows.h>
#include <string.h>

#include "op_signatures.h"

#define OP_HASH_SIZE 8192 /* > 2 * 2312, so the load factor stays under 0.5 */

static int32_t  g_bucket[OP_HASH_SIZE]; /* entry index + 1, 0 means empty */
static int32_t* volatile g_index;       /* NULL until the table is published */
static volatile LONG     g_building;
static volatile LONG     g_index_for = -1; /* count the published index covers */

static unsigned OpHash(char const* s)
{
  unsigned h = 2166136261u; /* FNV-1a */

  while (*s != '\0')
  {
    h ^= (unsigned char)*s++;
    h *= 16777619u;
  }
  return h;
}

static void OpHashBuild(void)
{
  int i;

  memset(g_bucket, 0, sizeof(g_bucket));
  for (i = 0; i < g_op_signatures_count; i++)
  {
    unsigned h = OpHash(g_op_signatures[i].name) & (OP_HASH_SIZE - 1);

    while (g_bucket[h] != 0)
      h = (h + 1) & (OP_HASH_SIZE - 1);
    g_bucket[h] = i + 1;
  }
  InterlockedExchange(&g_index_for, g_op_signatures_count);
  InterlockedExchangePointer((void* volatile*)&g_index, (void*)g_bucket);
}

HLibExport void HtsOpSigRebuild(void)
{
  if (InterlockedCompareExchange(&g_building, 1, 0) == 0)
  {
    OpHashBuild();
    InterlockedExchange(&g_building, 0);
  }
  else
  {
    LONG want = g_op_signatures_count;

    while (g_index == NULL || g_index_for != want)
      Sleep(0);
  }
}

HLibExport HOpSig const* HOpSigFind(char const* name)
{
  unsigned h;
  int32_t  slot;

  if (name == NULL)
    return NULL;
  for (;;)
  {
    LONG want = g_op_signatures_count;

    if (g_index != NULL && g_index_for == want)
      break;
    if (InterlockedCompareExchange(&g_building, 1, 0) == 0)
    {
      OpHashBuild();
      InterlockedExchange(&g_building, 0);
      break;
    }
    while (g_index == NULL || g_index_for != g_op_signatures_count)
      Sleep(0);
  }
  h = OpHash(name) & (OP_HASH_SIZE - 1);
  for (;;)
  {
    slot = g_bucket[h];
    if (slot == 0)
      return NULL;
    if (strcmp(g_op_signatures[slot - 1].name, name) == 0)
      return &g_op_signatures[slot - 1];
    h = (h + 1) & (OP_HASH_SIZE - 1);
  }
}

/* Lookup by id is called once per dispatch, not per statement, so the linear
   scan is left in place there. */
HLibExport HOpSig const* HOpSigById(int32_t opid)
{
  int i;

  for (i = 0; i < g_op_signatures_count; i++)
    if (g_op_signatures[i].opid == opid)
      return &g_op_signatures[i];
  return NULL;
}
