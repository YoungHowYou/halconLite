/*****************************************************************************
 * handle.h -- HALCON handle layer (Hphandle registry)
 *****************************************************************************/

#ifndef HALCONLITE_HANDLE_H
#define HALCONLITE_HANDLE_H

#include "Halcon.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
  HTS_HANDLE_GENERIC = 0,
  HTS_HANDLE_DICT = 1,
  HTS_HANDLE_MESSAGE = 2,
  HTS_HANDLE_MESSAGE_QUEUE = 3,
  HTS_HANDLE_WINDOW = 4,
  HTS_HANDLE_FILE = 5,
  HTS_HANDLE_THREAD = 6,
  HTS_HANDLE_FRAMEGRABBER = 7,
  HTS_HANDLE_EVENT = 8,
  HTS_HANDLE_SHAPE_MODEL = 9,
  HTS_HANDLE_DATA_CODE_MODEL = 10,
  HTS_HANDLE_METROLOGY_MODEL = 11,
  HTS_HANDLE_SERIALIZED_ITEM = 12
} HtsHandleKind;

/* The complete shipped handle_ref record is 0x30 bytes. Type names and
   callbacks live in HHandleInfo, not in each handle instance. */
typedef struct HtsHandle
{
  const HHandleInfo*  type;
  void*               data;
  int32_t             refcount;
  unsigned int        magic;
  struct HtsHandle*   pred;
  struct HtsHandle*   next;
  void*               list;
} HtsHandle;

#define HTS_HANDLE_MAGIC 0x484C4B48u /* 'HLKH' */
#define HTS_HANDLE_PUBLIC_SIZE 0x30

HtsHandle* HtsHandleNew(HtsHandleKind kind, char const* sem_type,
                        char const* type_name, void* data);
HtsHandle* HtsHandleLookup(void const* p);
HtsHandleKind HtsHandleKindOf(HtsHandle const* h);
char const* HtsHandleSemType(HtsHandle const* h);
bool HtsHandleValid(void const* p);
void HtsHandleAddRef(HtsHandle* h);
void HtsHandleAddRefTrusted(HtsHandle* h);
void HtsHandleReleaseHandle(HtsHandle* h);
void HtsHandleForceDestroy(HtsHandle* h);
INT4_8 HtsHandleToInt(void const* p);
void* HtsHandleFromInt(INT4_8 value);
int HtsHandleLiveCount(void);
void* HtsHandleData(void const* p, HtsHandleKind kind);
void* HtsHandleDictData(void const* p);

#ifdef __cplusplus
}
#endif

#endif /* HALCONLITE_HANDLE_H */
