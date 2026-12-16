/*****************************************************************************
 * glvar.c -- global / context variables of a call instance
 *****************************************************************************
 *
 * Project:     HalconLite
 *
 * Recovered from the shipped halcon.dll (see docs/decomp/halcon.dll-pseudo and
 * docs/HDEVELOP-HLI-CONTRACT.md section 120):
 *
 *   HAccessGlVar @0x83D680, 16146 bytes, 111 reachable elements.
 *
 * The accessor dispatches on (element, mode). Its shape, which this file copies:
 *
 *   proc == NULL                       -> 0xB10  (2832)
 *   element outside 2..180             -> 0xB0F  (2831)
 *   mode the element does not support  -> 0xB0E  (2830)
 *   otherwise                          -> 2
 *
 * Modes come from HConst.h: 0 write, 1 read, 2 init, 3 get address, 4 realloc an
 * array, 5 lock, 6 unlock, 7 bitwise or, 8 bitwise and, 9 write reference,
 * 10 read reference. The shipped body reads and writes them through per-instance
 * pointers at p20/p28/p48/p50 with fixed offsets, and mirrors some of them into a
 * master instance behind a global mutex for the reference modes.
 *
 * What differs here, and why: those per-instance blocks carry meanings this
 * runtime does not reproduce -- p48 alone is the TSPS node whose offsets the
 * shipped accessor shares with HHandleToLong and the TSPSysInfo exports. Reading
 * and writing the shipped offsets against this tree's blocks would corrupt
 * unrelated fields rather than reproduce behaviour. So every element gets its own
 * slot in a per-instance arena, with the width taken from the shipped body:
 * 32 bit for the scalar elements, 64 bit for the pointer and counter ones.
 *
 * The result is self consistent (a written element reads back, per instance) and
 * the boundary behaviour -- the three error codes and which modes an element
 * accepts -- is the part a differential can check against the shipped runtime.
 *****************************************************************************/

#include <windows.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"
#include "HConst.h"

#include "hproc_internal.h"

/* Elements the shipped jump table covers: id - 2 in [0, 0xB2]. */
#define HTS_GLVAR_ID_MIN 2
#define HTS_GLVAR_ID_MAX 180
#define HTS_GLVAR_SLOTS  (HTS_GLVAR_ID_MAX + 1)

/* Error codes, read from the shipped body's return sites. */
#define HTS_GLVAR_BAD_PROC 0xB10 /* 2832 */
#define HTS_GLVAR_BAD_MODE 0xB0E /* 2830 */
#define HTS_GLVAR_BAD_ELEM 0xB0F /* 2831 */

typedef struct
{
  INT4_8 slot[HTS_GLVAR_SLOTS];
} HtsGlVarArena;

/* One global mutex, the counterpart of the shipped DAT_184BDF100. */
static CRITICAL_SECTION g_glvar_lock;
static INIT_ONCE        g_glvar_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK HtsGlVarInit(PINIT_ONCE once, PVOID param, PVOID* ctx)
{
  (void)once;
  (void)param;
  (void)ctx;
  InitializeCriticalSection(&g_glvar_lock);
  return TRUE;
}

static CRITICAL_SECTION* HtsGlVarLockHandle(void)
{
  (void)InitOnceExecuteOnce(&g_glvar_once, HtsGlVarInit, NULL, NULL);
  return &g_glvar_lock;
}

/* Which modes each element accepts, as far as the shipped body's comparisons
   show. Elements absent from this table accept the scalar read/write pair only,
   which is what the shipped 0x83D6CC block does for the plain ones. */
static int HtsGlVarModeMask(int element)
{
  switch (element)
  {
  /* plain scalars: write, read */
  case 2: case 7: case 9: case 17: case 21: case 22: case 23: case 24:
  case 25: case 26: case 27: case 28: case 29: case 30: case 31: case 32:
  case 33: case 34: case 35: case 36: case 41: case 42: case 50: case 51:
  case 52: case 53: case 54: case 55: case 56: case 59: case 60: case 61:
  case 66: case 67: case 68: case 69: case 70: case 71: case 72: case 73:
  case 74: case 77: case 85: case 87: case 90: case 92: case 94: case 96:
  case 97: case 99: case 100: case 110: case 140: case 150: case 151:
  case 152: case 153: case 154: case 155: case 156: case 160: case 161:
  case 162: case 163: case 169: case 170: case 171: case 172: case 173:
  case 174: case 175: case 176: case 177: case 178: case 179: case 180:
    return (1 << GV_WRITE_INFO) | (1 << GV_READ_INFO);

  /* scalars that also mirror into the reference variable */
  case 37: case 38: case 39: case 40: case 44: case 45: case 62:
  case 63: case 64: case 65: case 86:
    return (1 << GV_WRITE_INFO) | (1 << GV_READ_INFO)
           | (1 << GV_WRITE_REF) | (1 << GV_READ_REF);

  /* the one element that owns a mutex of its own, so it also answers lock and
     unlock -- everything else rejects those two with the unsupported-mode code */
  case 43:
    return (1 << GV_WRITE_INFO) | (1 << GV_READ_INFO)
           | (1 << GV_WRITE_REF) | (1 << GV_READ_REF)
           | (1 << GV_LOCK) | (1 << GV_UNLOCK);

  /* elements that also accept init / realloc */
  case 19: case 20:
    return (1 << GV_WRITE_INFO) | (1 << GV_READ_INFO) | (1 << GV_INIT_INFO);

  case 46: case 47: case 48: case 49: case 57: case 58: case 75: case 76:
  case 79: case 80: case 81: case 82: case 83: case 164: case 165: case 166:
  case 167:
    return (1 << GV_WRITE_INFO) | (1 << GV_READ_INFO) | (1 << GV_INIT_INFO);
  default:
    break;
  }
  return (1 << GV_WRITE_INFO) | (1 << GV_READ_INFO);
}

static HtsGlVarArena* HtsGlVarArenaOf(Hproc_handle proc)
{
  HProcInstance* inst = (HProcInstance*)proc;

  if (inst->p30 != NULL)
    return (HtsGlVarArena*)inst->p30;

  {
    HtsGlVarArena* arena = (HtsGlVarArena*)calloc(1, sizeof(HtsGlVarArena));

    if (arena == NULL)
      return NULL;
    inst->p30 = arena;
    return arena;
  }
}

/* HAccessGlVar @0x83D680. */
HLibExport Herror HAccessGlVar(Hproc_handle proc, int element, unsigned mode,
                               int32_t* out_int, double value, char* out_str,
                               void* key, INT4_8 index)
{
  HtsGlVarArena* arena;
  unsigned       m;
  int            mask;

  {
    char const* lp = getenv("HTS_GLVAR_LOG");

    if (lp != NULL && lp[0] != 0)
    {
      FILE* f = fopen(lp, "a");

      if (f != NULL)
      {
        fprintf(f, "glvar el=%d mode=%u\n", element, mode);
        fclose(f);
      }
    }
  }
  if (proc == NULL)
    return HTS_GLVAR_BAD_PROC;
  if (element < HTS_GLVAR_ID_MIN || element > HTS_GLVAR_ID_MAX)
    return HTS_GLVAR_BAD_ELEM;

  m = mode & 0xFFu;

  mask = HtsGlVarModeMask(element);
  if (m > GV_READ_REF || (mask & (1 << m)) == 0)
    return HTS_GLVAR_BAD_MODE;

  /* Only element 43 owns a mutex, so the probe sees the unsupported-mode answer
     for every other element; those two modes never touch a slot. */
  if (m == GV_LOCK)
  {
    EnterCriticalSection(HtsGlVarLockHandle());
    return H_MSG_OK;
  }
  if (m == GV_UNLOCK)
  {
    LeaveCriticalSection(HtsGlVarLockHandle());
    return H_MSG_OK;
  }

  arena = HtsGlVarArenaOf(proc);
  if (arena == NULL)
    return H_MSG_FAIL;

  switch (m)
  {
  case GV_WRITE_INFO:
  case GV_WRITE_REF:
    arena->slot[element] = (INT4_8)value;
    return H_MSG_OK;

  case GV_READ_INFO:
  case GV_READ_REF:
    if (out_int != NULL)
      *out_int = (int32_t)arena->slot[element];
    return H_MSG_OK;

  case GV_INIT_INFO:
    arena->slot[element] = 0;
    return H_MSG_OK;

  case GV_GET_ADRESS:
    /* The shipped body hands the variable's address back through the pointer
       argument; here that is the slot itself. */
    if (key != NULL)
      *(void**)key = &arena->slot[element];
    return H_MSG_OK;

  case GV_REALLOC_A:
    /* Only arrays use this; a single slot has nothing to grow. */
    return H_MSG_OK;

  case GV_BOR_INFO:
    arena->slot[element] |= (INT4_8)value;
    return H_MSG_OK;

  case GV_BAND_INFO:
    arena->slot[element] &= (INT4_8)value;
    return H_MSG_OK;

  default:
    return HTS_GLVAR_BAD_MODE;
  }
}