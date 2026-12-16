/*****************************************************************************
 * db.c
 *****************************************************************************
 *
 * Project:     HalconLite
 * Description: HALCON database handle and the five management lists.
 *
 * Reconstructed from the shipped halcon.dll:
 *
 *   DBInitRoots @0x180774f80
 *     - global ready flag, second call returns immediately (0x180774f8a)
 *     - allocates 0xe8 bytes for the DBHandle and zeroes it
 *     - allocates one management root per object class and writes
 *         magic / creator(low 16 bit of proc->creator) / filed = 0
 *         0x38 DBObjectTuple  magic 0x499602d6  creator @+0x14 filed @+0x30
 *         0x48 DBObject       magic 0x499602d5  creator @+0x22 filed @+0x40
 *         0x50 DBRegion       magic 0x499602d3  creator @+0x10 filed @+0x48
 *         0xd8 DBImage        magic 0x499602d4  creator @+0x48 filed @+0x78
 *         0x60 DBXLD          magic 0x499602d7  creator @+0x22 filed @+0x58
 *       (0x499602d7 == DB_MAGIC_OK + MIN_XLD_ID)
 *     - Root/Save slots at DBHandle+0x00/0x08, +0x20/0x28, +0x40/0x48,
 *       +0x60/0x68, +0x80/0x88; usage counters start at +0xa0
 *     - the 13 embedded mutexes are pthread mutex handles (void*)
 *
 *   HDBIsInitial @0x180775840   *is_initial = ready flag; return H_MSG_OK
 *   DBCountObjectTuple @0x180770d80
 *     if (!ready) { *num = 0; return H_MSG_OK; }
 *     *num = db->CountObjectTuple;            (DBHandle+0xa0)
 *
 * Not implemented here: the shipped code initialises every mutex through
 * HpThreadMutexInit and clears the caches of all instances in DBFreeCaches.
 * HalconLite is single threaded at this stage, so the mutex slots stay NULL
 * and DBFreeCaches only reports success.
 */

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#pragma warning(disable : 5105)
#include <windows.h>

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"
#include "hlib/DBNew.h"
#include "hlib/HInstance.h"

#include "hlib/HpThread.h"

#include "hproc_internal.h"

/* The serialising wrappers live at the end of this file, so their bodies
 * are announced here. */
static Herror DBInitRoots_Locked(Hproc_handle proc_handle);
static Herror DBInitHandle_Locked(Hproc_handle proc_handle, bool shared);
static Herror DBWriteBackHandle_Locked(Hproc_handle proc_handle);
static Herror DBFreeCaches_Locked(void);
static Herror DBCountObjectTuple_Locked(INT4_8* num);
static Herror DBCountObject_Locked(INT4_8* num);
static Herror DBCountRegion_Locked(INT4_8* num);
static Herror DBCountImage_Locked(INT4_8* num);
static Herror DBCountXLD_Locked(INT4_8* num);
static Herror DBStoreTuple_Locked(Hproc_handle proc_handle, Hkey const* ids, INT4_8 num, Hkey* id);
static Herror DBFetchTuple_Locked(Hproc_handle proc_handle, Hkey id, Hkey** ids, INT4_8* num);
static Herror DBDelTuple_Locked(Hproc_handle proc_handle, Hkey id);
static Herror DBStoreRegion_Locked(Hproc_handle proc_handle, Hrlregion* region, Hkey* id);
static Herror DBFetchRegion_Locked(Hproc_handle proc_handle, Hkey id, Hrlregion** region);
static Herror DBRequestRegion_Locked(Hproc_handle proc_handle, DBRegion* ptr);
static Herror DBDelRegion_Locked(Hproc_handle proc_handle, DBRegion* ptr);
static Herror DBStoreObject_Locked(Hproc_handle proc_handle, Hkey region_id, Hkey* image_ids, int num, bool copy, Hkey* id);
static Herror DBFetchObject_Locked(Hproc_handle proc_handle, Hkey id, Hkey* region_id, Hkey** image_ids, int* num);
static Herror DBRetainObject_Locked(Hproc_handle proc_handle, Hkey id, Hkey* out);
static Herror DBObjectCount_Locked(Hproc_handle proc_handle, Hkey obj, INT4_8* num);
static Herror DBObjectElement_Locked(Hproc_handle proc_handle, Hkey obj, INT4_8 index, Hkey* out);
static Herror DBObjectRetain_Locked(Hproc_handle proc_handle, Hkey obj, Hkey* out);
static Herror DBObjectRelease_Locked(Hproc_handle proc_handle, Hkey obj);
static Herror DBStoreImage_Locked(Hproc_handle proc_handle, Himage const* image, Hkey* id);
static Herror DBFetchImage_Locked(Hproc_handle proc_handle, Hkey id, Himage** image);
static Herror DBRetainImage_Locked(Hproc_handle proc_handle, DBImage* ptr);
static Herror DBDelImage_Locked(Hproc_handle proc_handle, DBImage* ptr);
extern LONG64 g_db_image_payload_live;
extern LONG64 g_db_obj_create;
extern LONG64 g_db_obj_retire;
extern LONG64 g_db_img_create;
extern LONG64 g_db_img_retire;
static Herror DBDelObject_Locked(Hproc_handle proc_handle, Hkey id);
static Herror DBStoreXLD_Locked(Hproc_handle proc_handle, void* data, int type, Hkey* uses, int32_t num, DBFreeProc free_proc, Hkey* id);
static Herror DBFetchXLD_Locked(Hproc_handle proc_handle, Hkey id, int* type, void* data, Hkey** uses, int32_t* num);
static Herror DBDelXLD_Locked(Hproc_handle proc_handle, Hkey id);
static Herror DBRetainXLD_Locked(Hkey id);
static bool HdbIsXldObj(Hkey obj);
static bool HdbIsXldMagic(uint32_t magic);
static void HdbRetainIconic(void* iconic);
static Herror HdbReleaseIconic(Hproc_handle proc_handle, void* iconic);
static Herror DBCloseRoots_Locked(Hproc_handle proc_handle);
static Herror DBCloseHandle_Locked(Hproc_handle proc_handle);
static Herror DBCopyObjectId_Locked(Hproc_handle proc_handle, Hkey id, Hkey* new_id);
static Herror DBDelObjectId_Locked(Hproc_handle proc_handle, Hkey id);

static DBhandle      g_db_handle;
static volatile long g_db_ready;
static bool          g_db_shared;
static bool          g_db_on;

#define HDB_MAGIC_XLD_ROOT (DB_MAGIC_OK + MIN_XLD_ID)

static uint16_t HdbCreator(Hproc_handle proc_handle)
{
  if (proc_handle == NULL)
    return 0;
  return (uint16_t)((HProcInstance*)proc_handle)->creator;
}

/* ------------------------------------------------------------------------- */
/* management roots                                                          */
/* ------------------------------------------------------------------------- */

extern void hx_report_register_atexit(void);

static Herror HdbInitRoots(Hproc_handle proc_handle, DBhandle db)
{
  uint16_t creator = HdbCreator(proc_handle);
  hx_report_register_atexit();

  db->DBObjectTupleRoot = (DBObjectTuple*)calloc(1, sizeof(DBObjectTuple));
  db->DBObjectRoot      = (DBObject*)calloc(1, sizeof(DBObject));
  db->DBRegionRoot      = (DBRegion*)calloc(1, sizeof(DBRegion));
  db->DBImageRoot       = (DBImage*)calloc(1, sizeof(DBImage));
  db->DBXLDRoot         = (DBXLD*)calloc(1, sizeof(DBXLD));

  if (db->DBObjectTupleRoot == NULL || db->DBObjectRoot == NULL ||
      db->DBRegionRoot == NULL || db->DBImageRoot == NULL || db->DBXLDRoot == NULL)
  {
    free(db->DBObjectTupleRoot);
    free(db->DBObjectRoot);
    free(db->DBRegionRoot);
    free(db->DBImageRoot);
    free(db->DBXLDRoot);
    return H_MSG_FAIL;
  }

  db->DBObjectTupleRoot->magic   = DB_MAGIC_OBJECT_TUPLE;
  db->DBObjectTupleRoot->creator = creator;
  db->DBObjectTupleRoot->filed   = false;

  db->DBObjectRoot->magic   = DB_MAGIC_OBJECT;
  db->DBObjectRoot->creator = creator;
  db->DBObjectRoot->filed   = false;

  db->DBRegionRoot->magic   = DB_MAGIC_REGION;
  db->DBRegionRoot->creator = creator;
  db->DBRegionRoot->filed   = false;

  db->DBImageRoot->magic   = DB_MAGIC_IMAGE;
  db->DBImageRoot->creator = creator;
  db->DBImageRoot->filed   = false;

  db->DBXLDRoot->magic   = HDB_MAGIC_XLD_ROOT;
  db->DBXLDRoot->creator = creator;
  db->DBXLDRoot->filed   = false;

  return H_MSG_OK;
}

/* ------------------------------------------------------------------------- */
/* exported surface                                                          */
/* ------------------------------------------------------------------------- */

static Herror DBInitRoots_Locked(Hproc_handle proc_handle) {
  HProcInstance* inst = (HProcInstance*)proc_handle;
  DBhandle db;
  Herror err;

  if (!g_db_ready)
  {
    db = (DBhandle)calloc(1, sizeof(DBHandle));
    if (db == NULL)
      return H_MSG_FAIL;
    if (HdbInitRoots(proc_handle, db) != H_MSG_OK)
    {
      free(db);
      return H_MSG_FAIL;
    }
    g_db_handle = db;
    g_db_ready  = 1;
  }
  if (inst != NULL && inst->ctx != NULL)
  {
    if (inst->ctx->db != NULL && inst->ctx->db != g_db_handle)
    {
      err = DBWriteBackHandle_Locked(proc_handle);
      if (err != H_MSG_OK)
        return err;
    }
    inst->ctx->db = g_db_handle;
    g_db_shared = true;
  }
  return H_MSG_OK;
}

static Herror DBInitHandle_Locked(Hproc_handle proc_handle, bool shared) {
  HProcInstance* inst = (HProcInstance*)proc_handle;
  Herror err = DBInitRoots_Locked(proc_handle);
  DBhandle db;

  if (err != H_MSG_OK)
    return err;
  if (inst == NULL || inst->ctx == NULL)
    return H_MSG_FAIL;
  if (shared)
  {
    if (inst->ctx->db != NULL && inst->ctx->db != g_db_handle)
    {
      err = DBWriteBackHandle_Locked(proc_handle);
      if (err != H_MSG_OK)
        return err;
    }
    inst->ctx->db = g_db_handle;
    g_db_shared = true;
    return H_MSG_OK;
  }
  if (inst->ctx->db != NULL && inst->ctx->db != g_db_handle)
  {
    g_db_shared = false;
    return H_MSG_OK;
  }
  db = (DBhandle)calloc(1, sizeof(DBHandle));
  if (db == NULL)
    return H_MSG_FAIL;
  if (HdbInitRoots(proc_handle, db) != H_MSG_OK)
  {
    free(db);
    return H_MSG_FAIL;
  }
  inst->ctx->db = db;
  g_db_shared = false;
  return H_MSG_OK;
}

static void HdbWriteBackList(DBhandle src, DBhandle dst, size_t root_offset,
                             size_t count_offset, size_t list_offset,
                             size_t pred_offset, size_t succ_offset)
{
  void* root = *(void**)((unsigned char*)src + root_offset);
  void* first = *(void**)((unsigned char*)root + succ_offset);
  void* last = first;
  void* global_root;
  void* global_first;
  if (first == NULL)
    return;
  do
  {
    *(void**)((unsigned char*)last + list_offset) = dst;
    last = *(void**)((unsigned char*)last + succ_offset);
  } while (last != NULL);
  last = first;
  while (*(void**)((unsigned char*)last + succ_offset) != NULL)
    last = *(void**)((unsigned char*)last + succ_offset);
  global_root = *(void**)((unsigned char*)dst + root_offset);
  global_first = global_root != NULL
                     ? *(void**)((unsigned char*)global_root + succ_offset)
                     : NULL;
  if (global_first != NULL)
    *(void**)((unsigned char*)global_first + pred_offset) = last;
  *(void**)((unsigned char*)last + succ_offset) = global_first;
  *(void**)((unsigned char*)root + succ_offset) = NULL;
  *(void**)((unsigned char*)first + pred_offset) = global_root;
  *(void**)((unsigned char*)global_root + succ_offset) = first;
  *(INT4_8*)((unsigned char*)dst + count_offset) +=
      *(INT4_8*)((unsigned char*)src + count_offset);
  *(INT4_8*)((unsigned char*)src + count_offset) = 0;
}

static Herror DBWriteBackHandle_Locked(Hproc_handle proc_handle) {
  HProcInstance* inst = (HProcInstance*)proc_handle;
  DBhandle src;
  if (inst == NULL || inst->ctx == NULL)
    return H_MSG_FAIL;
  src = (DBhandle)inst->ctx->db;
  if (g_db_on || src == NULL || src == g_db_handle)
    return H_MSG_OK;
  HdbWriteBackList(src, g_db_handle, 0x00, 0xa0, 0x28, 0x18, 0x20);
  HdbWriteBackList(src, g_db_handle, 0x20, 0xa8, 0x38, 0x28, 0x30);
  HdbWriteBackList(src, g_db_handle, 0x40, 0xb0, 0x40, 0x28, 0x30);
  HdbWriteBackList(src, g_db_handle, 0x60, 0xb8, 0x70, 0x60, 0x68);
  g_db_handle->NumImgObjs += src->NumImgObjs;
  src->NumImgObjs = 0;
  HdbWriteBackList(src, g_db_handle, 0x80, 0xc0, 0x50, 0x38, 0x40);
  return H_MSG_OK;
}

static Herror DBFreeCaches_Locked(void) {
  /* The instance contexts carry no operator caches yet (P3). */
  return H_MSG_OK;
}

static void HdbClearActiveList(DBhandle db, size_t root_offset,
                               size_t count_offset, size_t list_offset,
                               size_t filed_offset, size_t succ_offset)
{
  void* root = *(void**)((unsigned char*)db + root_offset);
  void* node = root != NULL ? *(void**)((unsigned char*)root + succ_offset) : NULL;
  while (node != NULL)
  {
    *(bool*)((unsigned char*)node + filed_offset) = false;
    *(void**)((unsigned char*)node + list_offset) = db;
    node = *(void**)((unsigned char*)node + succ_offset);
  }
  if (root != NULL)
    *(void**)((unsigned char*)root + succ_offset) = NULL;
  *(INT4_8*)((unsigned char*)db + count_offset) = 0;
}

Herror HDataBaseSwitch(bool db_on)
{
  if (g_db_handle != NULL && !db_on)
  {
    HdbClearActiveList(g_db_handle, 0x00, 0xa0, 0x28, 0x30, 0x20);
    HdbClearActiveList(g_db_handle, 0x20, 0xa8, 0x38, 0x40, 0x30);
    HdbClearActiveList(g_db_handle, 0x40, 0xb0, 0x40, 0x48, 0x30);
    HdbClearActiveList(g_db_handle, 0x60, 0xb8, 0x70, 0x78, 0x68);
    HdbClearActiveList(g_db_handle, 0x80, 0xc0, 0x50, 0x58, 0x40);
    g_db_handle->NumImgObjs = 0;
  }
  g_db_on = db_on;
  return H_MSG_OK;
}

Herror HDataBaseState(bool* db_on)
{
  if (db_on == NULL)
    return H_MSG_FAIL;
  *db_on = g_db_on;
  return H_MSG_OK;
}

Herror HDBIsInitial(bool* is_initial)
{
  if (is_initial == NULL)
    return H_MSG_FAIL;
  *is_initial = (g_db_ready != 0);
  return H_MSG_OK;
}

static Herror DBCountObjectTuple_Locked(INT4_8* num) {
  if (num == NULL)
    return H_MSG_FAIL;
  *num = (g_db_ready && g_db_handle != NULL) ? g_db_handle->CountObjectTuple : 0;
  return H_MSG_OK;
}

static Herror DBCountObject_Locked(INT4_8* num) {
  if (num == NULL)
    return H_MSG_FAIL;
  *num = (g_db_ready && g_db_handle != NULL) ? g_db_handle->CountObject : 0;
  return H_MSG_OK;
}

static Herror DBCountRegion_Locked(INT4_8* num) {
  if (num == NULL)
    return H_MSG_FAIL;
  *num = (g_db_ready && g_db_handle != NULL) ? g_db_handle->CountRegion : 0;
  return H_MSG_OK;
}

static Herror DBCountImage_Locked(INT4_8* num) {
  if (num == NULL)
    return H_MSG_FAIL;
  *num = (g_db_ready && g_db_handle != NULL) ? g_db_handle->CountImage : 0;
  return H_MSG_OK;
}

static Herror DBCountXLD_Locked(INT4_8* num) {
  if (num == NULL)
    return H_MSG_FAIL;
  *num = (g_db_ready && g_db_handle != NULL) ? g_db_handle->CountXLD : 0;
  return H_MSG_OK;
}

/* ------------------------------------------------------------------------- */
/* object tuple list (DBObjectTuple)                                         */
/* ------------------------------------------------------------------------- */

/* DBStoreTuple @0x180770e40, DBDelTuple @0x180771500, DBFetchTuple @0x1807710c0.
   The shipped error codes for a bad id are returned verbatim (0xfd6 wrong
   object type, 0xfd8 NULL id). */
#define HDB_ERR_WRONG_ID  0xfd6
#define HDB_ERR_NULL_ID   0xfd8

static DBhandle HdbOf(Hproc_handle proc_handle)
{
  HProcInstance* proc = (HProcInstance*)proc_handle;

  if (proc != NULL && proc->ctx != NULL && proc->ctx->db != NULL)
    return (DBhandle)proc->ctx->db;
  return g_db_handle;
}

static void* HdbTakeSave_Locked(DBhandle db, size_t save_offset,
                                size_t succ_offset)
{
  void* node = *(void**)((unsigned char*)db + save_offset);

  if (node != NULL)
  {
    *(void**)((unsigned char*)db + save_offset) =
        *(void**)((unsigned char*)node + succ_offset);
    return node;
  }
  if (db != g_db_handle && g_db_handle != NULL)
  {
    node = *(void**)((unsigned char*)g_db_handle + save_offset);
    if (node != NULL)
      *(void**)((unsigned char*)g_db_handle + save_offset) =
          *(void**)((unsigned char*)node + succ_offset);
  }
  return node;
}

static Herror DBStoreTuple_Locked(Hproc_handle proc_handle, Hkey const* ids, INT4_8 num, Hkey* id) {
  DBhandle       db = HdbOf(proc_handle);
  DBObjectTuple* node;
  uint16_t       creator = HdbCreator(proc_handle);

  if (id == NULL)
    return HDB_ERR_NULL_ID;
  *id = NULL;
  if (db == NULL)
    return H_MSG_FAIL;

  node = (DBObjectTuple*)HdbTakeSave_Locked(
      db, offsetof(DBHandle, DBObjectTupleSave), offsetof(DBObjectTuple, succ));
  if (node == NULL)
  {
    node = (DBObjectTuple*)calloc(1, sizeof(DBObjectTuple));
    if (node == NULL)
      return H_MSG_FAIL;
  }

  node->magic   = DB_MAGIC_OBJECT_TUPLE;
  node->creator = creator;
  node->filed   = g_db_on;
  node->num     = (num > 0) ? (uint32_t)num : 0;
  node->object  = NULL;
  node->list    = db;

  if (num > 0)
  {
    node->object = (DBObjectPtr*)malloc((size_t)num * sizeof(DBObjectPtr));
    if (node->object == NULL)
    {
      free(node);
      return H_MSG_FAIL;
    }
    memcpy(node->object, ids, (size_t)num * sizeof(Hkey));
  }

  {
    node->succ = db->DBObjectTupleRoot->succ;
    if (node->succ != NULL)
      node->succ->pred = node;
    db->DBObjectTupleRoot->succ = node;
    node->pred = db->DBObjectTupleRoot;
  }
  db->CountObjectTuple++;
  *id = (Hkey)node;
  return H_MSG_OK;
}

static Herror DBFetchTuple_Locked(Hproc_handle proc_handle, Hkey id, Hkey** ids, INT4_8* num) {
  DBObjectTuple* node = (DBObjectTuple*)id;

  (void)proc_handle;
  if (node == NULL)
    return HDB_ERR_NULL_ID;
  if (node->magic != DB_MAGIC_OBJECT_TUPLE)
    return HDB_ERR_WRONG_ID;

  if (ids != NULL)
    *ids = (Hkey*)node->object;
  if (num != NULL)
    *num = (INT4_8)node->num;
  return H_MSG_OK;
}

static Herror DBDelTuple_Locked(Hproc_handle proc_handle, Hkey id) {
  DBObjectTuple* node = (DBObjectTuple*)id;
  DBhandle       db   = HdbOf(proc_handle);

  if (node == NULL)
    return HDB_ERR_NULL_ID;
  if (node->magic != DB_MAGIC_OBJECT_TUPLE || db == NULL)
    return HDB_ERR_WRONG_ID;

  free(node->object); /* @0x18077157d frees [id+8] */
  node->object = NULL;

  /* Unlink first: the shipped retire path (@0x18076a9c0) only marks the node
     and pushes it onto the save list, but leaving it linked would expose a
     cleared node to list walks. */
  if (node->pred != NULL)
    node->pred->succ = node->succ;
  if (node->succ != NULL)
    node->succ->pred = node->pred;
  node->pred = NULL;

  node->magic = DB_MAGIC_CLEARED + TUPLE_ID; /* 0x767932b4 @0x18076a9d3 */
  if (node->list != NULL)
    db = (DBhandle)node->list;
  node->succ  = db->DBObjectTupleSave;
  db->DBObjectTupleSave = node;
  node->num   = 0;

  if (db->CountObjectTuple > 0)
    db->CountObjectTuple--;
  return H_MSG_OK;
}
/* ------------------------------------------------------------------------- */
/* region list (DBRegion)                                                    */
/* ------------------------------------------------------------------------- */

/* DBStoreRegion @0x18076e240, DBFetchRegion @0x18076e580,
   DBRequestRegion @0x18076eac0, DBDelRegion @0x18076ea00.
   Reference counting lives in DBRegion.counter (+0x18): storing sets it to 0,
   fetching does not touch it, DBRequestRegion increments it atomically and
   DBDelRegion decrements it and retires the node once it reaches zero. */
#define HDB_ERR_WRONG_REGION 0xfdd
#define HDB_ERR_XLD_AS_REGION 0xfdc

static Herror DBStoreRegion_Locked(Hproc_handle proc_handle, Hrlregion* region, Hkey* id) {
  DBhandle  db = HdbOf(proc_handle);
  DBRegion* node;
  uint16_t  creator = HdbCreator(proc_handle);

  if (id == NULL)
    return HDB_ERR_NULL_ID;
  *id = NULL;
  if (db == NULL)
    return H_MSG_FAIL;

  node = (DBRegion*)HdbTakeSave_Locked(
      db, offsetof(DBHandle, DBRegionSave), offsetof(DBRegion, succ));
  if (node == NULL)
  {
    node = (DBRegion*)calloc(1, sizeof(DBRegion));
    if (node == NULL)
      return H_MSG_FAIL;
  }

  node->magic   = DB_MAGIC_REGION;
  node->creator = creator;
  node->filed   = g_db_on;
  node->list    = db;

  {
    node->succ = db->DBRegionRoot->succ;
    if (node->succ != NULL)
      node->succ->pred = node;
    db->DBRegionRoot->succ = node;
    node->pred = db->DBRegionRoot;
  }
  db->CountRegion++;

  node->region        = region; /* ownership moves to the database */
  node->counter       = 0;
  node->mutex_counter = db->mutex_DBRegionCount;

  *id = (Hkey)node;
  return H_MSG_OK;
}

static Herror DBFetchRegion_Locked(Hproc_handle proc_handle, Hkey id, Hrlregion** region) {
  DBRegion* node = (DBRegion*)id;

  (void)proc_handle;
  if (node == NULL)
    return HDB_ERR_NULL_ID;
  if (node->magic != DB_MAGIC_REGION)
    return HDB_ERR_WRONG_REGION;

  if (region != NULL)
    *region = node->region;
  return H_MSG_OK;
}

static Herror DBRequestRegion_Locked(Hproc_handle proc_handle, DBRegion* ptr) {
  (void)proc_handle;
  if (ptr == NULL)
    return HDB_ERR_NULL_ID;
  if (ptr->magic != DB_MAGIC_REGION)
    return HDB_ERR_WRONG_REGION;

  InterlockedIncrement64(&ptr->counter);
  return H_MSG_OK;
}

/* Retire a region node: mark it cleared, drop the payload and recycle it.
   The runlength payload itself is owned by the region domain (P4); only the
   reference is released here. */
static Herror HdbRetireRegion(Hproc_handle proc_handle, DBhandle db,
                              DBRegion* node)
{
  Herror err = HXFreeRL(proc_handle, node->region,
                        "../../source/hlib/base/DBNew.c", 0x3c1);
  if (err != H_MSG_OK)
    return err;
  node->magic  = DB_MAGIC_CLEARED + REGION_ID; /* 0x767932b1 @0x18076a031 */
  node->region = NULL;

  if (node->pred != NULL)
    node->pred->succ = node->succ;
  if (node->succ != NULL)
    node->succ->pred = node->pred;
  node->pred = NULL;

  if (node->list != NULL)
    db = (DBhandle)node->list;
  node->succ            = db->DBRegionSave;
  db->DBRegionSave      = node;
  if (db->CountRegion > 0)
    db->CountRegion--;
  return H_MSG_OK;
}

static Herror DBDelRegion_Locked(Hproc_handle proc_handle, DBRegion* ptr) {
  DBhandle db = HdbOf(proc_handle);
  INT4_8   remaining;

  if (ptr == NULL)
    return HDB_ERR_NULL_ID;
  if (ptr->magic != DB_MAGIC_REGION || db == NULL)
    return HDB_ERR_WRONG_REGION;

  remaining = InterlockedDecrement64(&ptr->counter);
  /* @0x18076ea5d: test rax,rax / jg -> retire unless the counter is > 0 */
  if (remaining <= 0)
  {
    return HdbRetireRegion(proc_handle, db, ptr);
  }
  return H_MSG_OK;
}
/* ------------------------------------------------------------------------- */
/* object list (DBObject)                                                    */
/* ------------------------------------------------------------------------- */

/* DBStoreObject @0x18076ee40, DBFetchObject @0x18076f400.
   Observed behaviour:
     - the node is stamped DB_MAGIC_OBJECT and inserted behind DBObjectRoot
       (DBHandle+0x20), CountObject (DBHandle+0xa8) is incremented
     - the region reference is ALWAYS counted (lock xadd [region+0x18], 1)
       regardless of `copy`
     - with copy == true the image id array is duplicated and every non NULL
       image gets lock xadd [image+0x50], 1   (DBImage.counter lives at +0x50)
     - with copy == false the caller's image id array is referenced as is
     - DBFetchObject validates the object/region magics and returns the three
       fields; it does not touch any reference counter
   datasize (DBObject+0x08) is the AOP size hint computed from Hrlregion
   internals (@0x18076ef3c..0x18076efb2); those fields belong to the region
   domain (P4) so it is left at 0 here. */
#define HDB_ERR_WRONG_OBJECT 0xfd4
#define HDB_ERR_XLD_AS_OBJECT 0xfd3

static Herror DBStoreObject_Locked(Hproc_handle proc_handle, Hkey region_id, Hkey* image_ids, int num,
                     bool copy, Hkey* id) {
  DBhandle  db = HdbOf(proc_handle);
  DBObject* node;
  uint16_t  creator = HdbCreator(proc_handle);
  Hkey      region = region_id;
  int       i;

  if (id == NULL)
    return HDB_ERR_NULL_ID;
  *id = NULL;
  if (db == NULL)
    return H_MSG_FAIL;

  node = (DBObject*)HdbTakeSave_Locked(
      db, offsetof(DBHandle, DBObjectSave), offsetof(DBObject, succ));
  if (node == NULL)
  {
    node = (DBObject*)calloc(1, sizeof(DBObject));
    if (node == NULL)
      return H_MSG_FAIL;
  }

  node->magic   = DB_MAGIC_OBJECT;
  node->creator = creator;
  node->filed   = g_db_on;
  node->datasize = 0;
  node->region  = (DBRegion*)region;
  node->num     = (num > 0) ? (uint16_t)num : 0;
  node->image   = NULL;

  HdbRetainIconic(node->region);

  if (num > 0 && image_ids != NULL)
  {
    if (copy)
    {
      if (HXAllocGeneral(proc_handle, 0, (size_t)num * sizeof(DBImagePtr),
                         &node->image, NULL, 0) != H_MSG_OK)
      {
        free(node);
        return H_MSG_FAIL;
      }
      for (i = 0; i < num; i++)
      {
        node->image[i] = (DBImage*)image_ids[i];
        if (node->image[i] != NULL)
          InterlockedIncrement64(&node->image[i]->counter);
      }
    }
    else
      node->image = (DBImagePtr*)image_ids; /* ownership of the array moves */
  }

  node->list = db;
  {
    node->succ = db->DBObjectRoot->succ;
    if (node->succ != NULL)
      node->succ->pred = node;
    db->DBObjectRoot->succ = node;
    node->pred = db->DBObjectRoot;
  }
  db->CountObject++;
  *id = (Hkey)node;
  return H_MSG_OK;
}

static Herror DBFetchObject_Locked(Hproc_handle proc_handle, Hkey id, Hkey* region_id, Hkey** image_ids,
                     int* num) {
  DBObject* node = (DBObject*)id;

  (void)proc_handle;
  if (node == NULL)
    return HDB_ERR_NULL_ID;
  if (node->magic != DB_MAGIC_OBJECT)
    return HDB_ERR_WRONG_OBJECT;
  /* The region slot may hold an XLD key (gen_*_xld stores its result there,
     which is why count_obj / select_obj accept the object at all), so both
     magics pass. */
  if (node->region != NULL && node->region->magic != DB_MAGIC_REGION &&
      !HdbIsXldMagic(node->region->magic))
    return HDB_ERR_WRONG_REGION;

  if (region_id != NULL)
    *region_id = (Hkey)node->region;
  if (image_ids != NULL)
    *image_ids = (Hkey*)node->image;
  if (num != NULL)
    *num = (int)node->num;
  return H_MSG_OK;
}
/* DBRetainObject -- the shipped helper at rva 0x76f500 (reached from
   CGetDictObject, not an export). For an object handle it does not share the
   DBObject node: it calls DBStoreObject with copy == true, so a fresh node is
   inserted and the region/image counters are bumped. A dict entry therefore
   keeps its objects alive after the caller clears its own handle. */
static Herror DBRetainObject_Locked(Hproc_handle proc_handle, Hkey id, Hkey* out) {
  Hkey   region_id = NULL;
  Hkey*  images    = NULL;
  int    num       = 0;
  Herror err;

  if (out == NULL)
    return HDB_ERR_NULL_ID;
  *out = NULL;
  if (id == NULL)
    return HDB_ERR_NULL_ID;

  /* an XLD object is retained by one more reference, not by re-storing a node */
  if (HdbIsXldObj(id))
  {
    err = DBRetainXLD_Locked(id);
    if (err == H_MSG_OK)
      *out = id;
    return err;
  }
  err = DBFetchObject_Locked(proc_handle, id, &region_id, &images, &num);
  if (err != H_MSG_OK)
    return err;
  return DBStoreObject_Locked(proc_handle, region_id, (Hkey*)images, num, true, out);
}

/* ------------------------------------------------------------------------- */
/* Hobject handles: one DBObject or one DBObjectTuple                        */
/* ------------------------------------------------------------------------- */

/* 0xfd3 is what the shipped object accessors answer for a handle that was
   already released; hrun prints "object has been deleted already". */
#define HDB_ERR_DELETED 0xfd3

static bool HdbIsClearedMagic(uint32_t magic)
{
  return (magic >= (uint32_t)(DB_MAGIC_CLEARED + MIN_XLD_ID) &&
          magic <= (uint32_t)(DB_MAGIC_CLEARED + MAX_XLD_ID)) ||
         magic == (uint32_t)DB_CLEARED_OBJECT ||
         magic == (uint32_t)DB_CLEARED_OBJECT_TUPLE;
}


static bool HdbIsObjectTuple(Hkey obj)
{
  return *(uint32_t const*)obj == (uint32_t)DB_MAGIC_OBJECT_TUPLE;
}

static Herror DBObjectCount_Locked(Hproc_handle proc_handle, Hkey obj, INT4_8* num) {
  (void)proc_handle;
  if (num == NULL)
    return HDB_ERR_NULL_ID;
  *num = 0;
  if (obj == NULL)
    return HDB_ERR_NULL_ID;
  if (HdbIsClearedMagic(*(uint32_t const*)obj))
    return HDB_ERR_DELETED;
  if (HdbIsObjectTuple(obj))
  {
    *num = (INT4_8)((DBObjectTuple*)obj)->num;
    return H_MSG_OK;
  }
  if (HdbIsXldObj(obj))
  {
    *num = 1;
    return H_MSG_OK;
  }
  if (*(uint32_t const*)obj != (uint32_t)DB_MAGIC_OBJECT)
    return HDB_ERR_WRONG_OBJECT;
  *num = 1;
  return H_MSG_OK;
}

static Herror DBObjectElement_Locked(Hproc_handle proc_handle, Hkey obj, INT4_8 index,
                       Hkey* out) {
  INT4_8 num = 0;
  Herror err;

  if (out == NULL)
    return HDB_ERR_NULL_ID;
  *out = NULL;
  err  = DBObjectCount_Locked(proc_handle, obj, &num);
  if (err != H_MSG_OK)
    return err;
  if (index < 0 || index >= num)
    return HDB_ERR_WRONG_OBJECT;
  if (HdbIsObjectTuple(obj))
    *out = (Hkey)((DBObjectTuple*)obj)->object[index];
  else
    *out = obj; /* a single DBObject or a single XLD */
  return *out != NULL ? H_MSG_OK : HDB_ERR_WRONG_OBJECT;
}

static Herror DBObjectRetain_Locked(Hproc_handle proc_handle, Hkey obj, Hkey* out) {
  DBObjectTuple* src;
  Hkey*          copies;
  INT4_8         num = 0;
  INT4_8         i;
  Herror         err;

  if (out == NULL)
    return HDB_ERR_NULL_ID;
  *out = NULL;
  err  = DBObjectCount_Locked(proc_handle, obj, &num);
  if (err != H_MSG_OK)
    return err;
  if (!HdbIsObjectTuple(obj))
    return DBRetainObject_Locked(proc_handle, obj, out);

  src    = (DBObjectTuple*)obj;
  copies = NULL;
  if (num > 0)
  {
    copies = (Hkey*)calloc((size_t)num, sizeof(Hkey));
    if (copies == NULL)
      return H_MSG_FAIL;
    for (i = 0; i < num; i++)
    {
      err = DBRetainObject_Locked(proc_handle, (Hkey)src->object[i], &copies[i]);
      if (err != H_MSG_OK)
      {
        INT4_8 k;
        for (k = 0; k < i; k++)
          DBDelObject_Locked(proc_handle, copies[k]);
        free(copies);
        return err;
      }
    }
  }
  err = DBStoreTuple_Locked(proc_handle, copies, num, out);
  free(copies);
  return err;
}

static Herror DBObjectRelease_Locked(Hproc_handle proc_handle, Hkey obj) {
  DBObjectTuple* node;
  INT4_8         num = 0;
  INT4_8         i;
  Herror         err;

  err = DBObjectCount_Locked(proc_handle, obj, &num);
  if (err != H_MSG_OK)
    return err;
  if (HdbIsXldObj(obj))
    return DBDelXLD_Locked(proc_handle, obj);
  if (!HdbIsObjectTuple(obj))
    return DBDelObject_Locked(proc_handle, obj);

  node = (DBObjectTuple*)obj;
  for (i = 0; i < num; i++)
    if (node->object[i] != NULL)
      DBDelObject_Locked(proc_handle, (Hkey)node->object[i]);
  return DBDelTuple_Locked(proc_handle, obj);
}

/* ------------------------------------------------------------------------- */
/* image list (DBImage)                                                      */
/* ------------------------------------------------------------------------- */

/* DBStoreImage @0x18076d8c0, DBFetchImage @0x18076db60,
   DBRetainImage @0x18076eb40, DBDelImage @0x18076df80.
   Recovered behaviour:
     - the node is stamped DB_MAGIC_IMAGE, the Himage (0x40 bytes) is COPIED
       into DBImage.image (+0x08), counter (+0x50) starts at 0,
       mutex_counter (+0x58) comes from DBHandle+0xd8, list (+0x70) is the db
     - DBHandle CountImage (+0xb8) and NumImgObjs (+0xc8) are both incremented
     - DBFetchImage returns the pointer to the stored Himage without counting
     - DBRetainImage is lock xadd counter, +1
     - DBDelImage is counter-- and retires the node once the counter is <= 0
       (@0x18076e01d `test rax,rax; jg`), exactly like DBDelRegion */
#define HDB_ERR_WRONG_IMAGE 0xfdb
#define HDB_ERR_IMAGE_STATE 0xfda

static Herror DBStoreImage_Locked(Hproc_handle proc_handle, Himage const* image, Hkey* id) {
  DBhandle db = HdbOf(proc_handle);
  DBImage* node;
  uint16_t creator = HdbCreator(proc_handle);

  if (id == NULL)
    return HDB_ERR_NULL_ID;
  *id = NULL;
  if (db == NULL || image == NULL)
    return H_MSG_FAIL;

  node = (DBImage*)HdbTakeSave_Locked(
      db, offsetof(DBHandle, DBImageSave), offsetof(DBImage, succ));
  if (node == NULL)
  {
    node = (DBImage*)calloc(1, sizeof(DBImage));
    if (node == NULL)
      return H_MSG_FAIL;
  }

  node->magic   = DB_MAGIC_IMAGE;
  node->creator = creator;
  node->filed   = g_db_on;
  node->image   = *image; /* Himage is copied, not referenced */
  node->counter = 0;
  InterlockedIncrement64((volatile LONG64*)&g_db_img_create);
  node->mutex_counter = db->mutex_DBImageCount;
  node->list    = db;
  memset(&node->device_data, 0, sizeof(node->device_data));
  node->device_data.state = HCD_STD_FLAGS;

  {
    node->succ = db->DBImageRoot->succ;
    if (node->succ != NULL)
      node->succ->pred = node;
    db->DBImageRoot->succ = node;
    node->pred = db->DBImageRoot;
  }
  db->CountImage++;
  db->NumImgObjs++;

  *id = (Hkey)node;
  return H_MSG_OK;
}

static Herror DBFetchImage_Locked(Hproc_handle proc_handle, Hkey id, Himage** image) {
  DBImage* node = (DBImage*)id;

  (void)proc_handle;
  if (node == NULL)
    return HDB_ERR_NULL_ID;
  if (node->magic != DB_MAGIC_IMAGE)
    return HDB_ERR_WRONG_IMAGE;

  if (image != NULL)
    *image = &node->image;
  return H_MSG_OK;
}

static Herror DBRetainImage_Locked(Hproc_handle proc_handle, DBImage* ptr) {
  (void)proc_handle;
  if (ptr == NULL)
    return HDB_ERR_NULL_ID;
  if (ptr->magic != DB_MAGIC_IMAGE)
    return HDB_ERR_WRONG_IMAGE;

  InterlockedIncrement64(&ptr->counter);
  return H_MSG_OK;
}

static Herror HdbFreeImagePayload(Hproc_handle proc_handle, DBImage* node)
{
  HCDImageInfo* info = &node->device_data;
  Herror err = H_MSG_OK;
  if (getenv("HTS_ALLOC_TRACK"))
    InterlockedDecrement64((volatile LONG64*)&g_db_image_payload_live);
  if ((info->state & HCD_HOST_MEM_ALLOCATED) != 0)
  {
    if ((info->state & HCD_HOST_IS_PINNED) != 0)
    {
      typedef Herror (*PinnedFreeFn)(Hproc_handle, void*, HCDPinnedPtr);
      HMODULE kernel = GetModuleHandleA("halcon.dll");
      PinnedFreeFn pinned_free = kernel != NULL
          ? (PinnedFreeFn)GetProcAddress(kernel, "HXFreePinnedCachedOpenCL")
          : NULL;

      if (pinned_free == NULL)
        return H_MSG_FAIL;
      err = pinned_free(proc_handle, node->image.pixel.b, info->pinned_mem_ptr);
    }
    else
      err = HFreeImage(proc_handle, &node->image);
    if (err != H_MSG_OK)
      return err;
  }
  if ((info->state & HCD_DEVICE_MEM_ALLOCATED) != 0)
  {
    HCDPtr device = info->device_ptr;
    Hdevice_handle_header* handle;
    if (device == NULL || device->device_handle == NULL)
      return H_MSG_FAIL;
    handle = (Hdevice_handle_header*)device->device_handle;
    err = HpThreadMutexLock(&handle->sync_mutex);
    if (err != H_MSG_OK)
      return err;
    if ((info->state & (HCD_HAS_COMPUTE_EVENT | HCD_HAS_UPLOAD_EVENT)) != 0)
    {
      if (info->sync_proc != NULL)
      {
        err = info->sync_proc(proc_handle, info);
        if (err != H_MSG_OK)
        {
          (void)HpThreadMutexUnlock(&handle->sync_mutex);
          return err;
        }
      }
      info->state &= ~(HCD_HAS_COMPUTE_EVENT | HCD_HAS_UPLOAD_EVENT);
    }
    if (info->cleanup_proc != NULL)
    {
      err = info->cleanup_proc(proc_handle, info->cleanup_data);
      if (err != H_MSG_OK)
      {
        (void)HpThreadMutexUnlock(&handle->sync_mutex);
        return err;
      }
      info->cleanup_proc = NULL;
    }
    err = HpThreadMutexUnlock(&handle->sync_mutex);
    if (err != H_MSG_OK)
      return err;
    if (info->free_device_mem_proc != NULL)
      err = info->free_device_mem_proc(proc_handle, device);
    if (err != H_MSG_OK)
      return err;
  }
  return H_MSG_OK;
}

static Herror HdbRetireImage(Hproc_handle proc_handle, DBhandle db, DBImage* node)
{
  Herror err = HdbFreeImagePayload(proc_handle, node);
  if (err != H_MSG_OK)
    return err;
  node->magic = DB_MAGIC_CLEARED + IMAGE_ID; /* 0x767932b2 */
  memset(&node->image, 0, sizeof(node->image));

  if (node->pred != NULL)
    node->pred->succ = node->succ;
  if (node->succ != NULL)
    node->succ->pred = node->pred;
  node->pred = NULL;

  if (node->list != NULL)
    db = (DBhandle)node->list;
  node->succ = db->DBImageSave;
  db->DBImageSave = node;

  if (db->CountImage > 0)
    db->CountImage--;
  if (db->NumImgObjs > 0)
    db->NumImgObjs--;
  InterlockedIncrement64((volatile LONG64*)&g_db_img_retire);
  return H_MSG_OK;
}

static Herror DBDelImage_Locked(Hproc_handle proc_handle, DBImage* ptr) {
  DBhandle db = HdbOf(proc_handle);
  INT4_8   remaining;

  if (ptr == NULL)
    return HDB_ERR_NULL_ID;
  if (ptr->magic != DB_MAGIC_IMAGE || db == NULL)
    return HDB_ERR_WRONG_IMAGE;

  remaining = InterlockedDecrement64(&ptr->counter);
  if (remaining <= 0) /* @0x18076e01d: retire unless still referenced */
  {
    return HdbRetireImage(proc_handle, db, ptr);
  }
  return H_MSG_OK;
}
/* DBDelObject @0x180771700: releases the region reference (counter-- and
   retire at <= 0), walks the image array releasing every reference, frees the
   array itself (@0x18077190a) and retires the object with
   DB_MAGIC_CLEARED + OBJECT_ID. Note that the shipped code frees the array
   regardless of how it was attached, so callers that passed copy == false
   hand over ownership of their array. */
static Herror DBDelObject_Locked(Hproc_handle proc_handle, Hkey id) {
  DBObject* node = (DBObject*)id;
  DBhandle  db   = HdbOf(proc_handle);
  uint16_t  num;
  int       i;

  if (node == NULL)
    return HDB_ERR_NULL_ID;
  if (node->magic != DB_MAGIC_OBJECT || db == NULL)
    return HDB_ERR_WRONG_OBJECT;
  if (node->region != NULL)
  {
    Herror err = HdbReleaseIconic(proc_handle, node->region);
    if (err != H_MSG_OK)
      return err;
    node->region = NULL;
  }

  num = node->num;
  if (node->image != NULL && num > 0)
  {
    for (i = 0; i < (int)num; i++)
    {
      DBImage* img = node->image[i];
      if (img == NULL)
        continue;
      {
        Herror err = DBDelImage_Locked(proc_handle, img);
        if (err != H_MSG_OK)
          return err;
      }
      node->image[i] = NULL;
    }
    (void)HXFreeGeneral(proc_handle, node->image);
    node->image = NULL;
  }

  node->magic = DB_MAGIC_CLEARED + OBJECT_ID; /* 0x767932b3 */
  node->num   = 0;

  if (node->pred != NULL)
    node->pred->succ = node->succ;
  if (node->succ != NULL)
    node->succ->pred = node->pred;
  node->pred = NULL;

  if (node->list != NULL)
    db = (DBhandle)node->list;
  node->succ        = db->DBObjectSave;
  db->DBObjectSave  = node;
  if (db->CountObject > 0)
    db->CountObject--;
  return H_MSG_OK;
}
/* ------------------------------------------------------------------------- */
/* XLD list (DBXLD)                                                          */
/* ------------------------------------------------------------------------- */

/* DBStoreXLD @0x18076fe80, DBFetchXLD, DBDelXLD @0x18076ac40.
   Recovered behaviour:
     - magic is DB_MAGIC_OK + type, i.e. 0x499602d7..0x499602db for the five
       XLD kinds (contour / polygon / parallel / mod parallel / ext parallel)
     - counter (+0x28) starts at 1, unlike regions and images which start at 0
     - xld (+0x10) is the caller's payload, clear (+0x48) is its DBFreeProc,
       list (+0x50) is the db, creator (+0x22) the operator index
     - the uses array is copied and every referenced XLD gets counter++
     - CountXLD (DBHandle+0xc0) is incremented
     - DBDelXLD decrements counter and retires at <= 0, calling the clear
       callback and releasing the uses references
     - error codes: 0xcb8 NULL id, 0xcba already cleared, 0xcbb wrong magic,
       0xcb2 unknown XLD type on store */
#define HDB_ERR_NULL_XLD    0xcb8
#define HDB_ERR_CLEARED_XLD 0xcba
#define HDB_ERR_WRONG_XLD   0xcbb
#define HDB_ERR_XLD_TYPE    0xcb2

static bool HdbIsXldMagic(uint32_t magic)
{
  return magic >= (uint32_t)(DB_MAGIC_OK + MIN_XLD_ID) &&
         magic <= (uint32_t)(DB_MAGIC_OK + MAX_XLD_ID);
}

/* An XLD key is a valid iconic object in its own right.  DBTestObjektID
   @0x18076ed40 answers H_MSG_OK for `magic - 0x499602d7 <= 4`, i.e. for the
   five XLD kinds, without looking at a surrounding object node -- that is why
   count_obj / select_obj / concat_obj accept the result of gen_*_xld. */
static bool HdbIsXldObj(Hkey obj)
{
  return obj != NULL && HdbIsXldMagic(*(uint32_t const*)obj);
}

/* The region slot of an object node holds either a DBRegion or an XLD.  The
   shipped runtime stores gen_*_xld results exactly there -- that is why
   count_obj / select_obj accept them -- and the two structs keep their
   reference counter at different offsets (DB_REGION at 0x18, DB_XLD at
   0x28), so every retain and release has to look at the magic first. */
static void HdbRetainIconic(void* iconic)
{
  if (iconic == NULL)
    return;
  if (HdbIsXldMagic(*(uint32_t const*)iconic))
    InterlockedIncrement64(&((DBXLD*)iconic)->counter);
  else
    InterlockedIncrement64(&((DBRegion*)iconic)->counter);
}

static Herror HdbReleaseIconic(Hproc_handle proc_handle, void* iconic)
{
  if (iconic == NULL)
    return H_MSG_OK;
  if (HdbIsXldMagic(*(uint32_t const*)iconic))
    return DBDelXLD_Locked(proc_handle, (Hkey)iconic);
  return DBDelRegion_Locked(proc_handle, (DBRegion*)iconic);
}

/* Take one more reference of an XLD object (@DBDelXLD's counterpart). */
static Herror DBRetainXLD_Locked(Hkey id)
{
  DBXLD* node = (DBXLD*)id;

  if (node == NULL)
    return HDB_ERR_NULL_XLD;
  if (!HdbIsXldMagic(node->magic))
    return HDB_ERR_WRONG_XLD;
  InterlockedIncrement64(&node->counter);
  return H_MSG_OK;
}

static Herror DBStoreXLD_Locked(Hproc_handle proc_handle, void* data, int type, Hkey* uses, int32_t num,
                  DBFreeProc free_proc, Hkey* id) {
  DBhandle db = HdbOf(proc_handle);
  DBXLD*   node;
  uint16_t creator = HdbCreator(proc_handle);
  int32_t  i;

  if (id == NULL)
    return HDB_ERR_NULL_XLD;
  *id = NULL;
  if (db == NULL || data == NULL)
    return H_MSG_FAIL;
  if (type < MIN_XLD_ID || type > MAX_XLD_ID)
    return HDB_ERR_XLD_TYPE;

  node = (DBXLD*)HdbTakeSave_Locked(
      db, offsetof(DBHandle, DBXLDSave), offsetof(DBXLD, succ));
  if (node == NULL)
  {
    node = (DBXLD*)calloc(1, sizeof(DBXLD));
    if (node == NULL)
      return H_MSG_FAIL;
  }

  node->magic   = (uint32_t)(DB_MAGIC_OK + type);
  node->creator = creator;
  node->filed   = g_db_on;
  node->counter = 1; /* XLD payloads are born with one reference */
  node->xld     = data;
  node->clear   = free_proc;
  node->uses    = NULL;
  node->num_uses = 0;
  node->list    = db;

  /* datasize hint, @0x1807701a9..0x1807701c3 */
  if (type == XLD_CONTOUR_ID || type == XLD_POLYGON_ID)
    node->datasize = (INT4_8)(*(int32_t const*)data);
  else
  {
    int32_t const* p = (int32_t const*)data;
    node->datasize = (INT4_8)((p[5] - p[4]) + (p[7] - p[6]) + 2);
  }

  if (num > 0 && uses != NULL)
  {
    node->uses = (Hkey*)malloc((size_t)num * sizeof(Hkey));
    if (node->uses == NULL)
    {
      free(node);
      return H_MSG_FAIL;
    }
    for (i = 0; i < num; i++)
    {
      node->uses[i] = uses[i];
      if (uses[i] != NULL)
        InterlockedIncrement64(&((DBXLD*)uses[i])->counter);
    }
    node->num_uses = (uint16_t)num;
  }

  {
    node->succ = db->DBXLDRoot->succ;
    if (node->succ != NULL)
      node->succ->pred = node;
    db->DBXLDRoot->succ = node;
    node->pred = db->DBXLDRoot;
  }
  db->CountXLD++;
  *id = (Hkey)node;
  return H_MSG_OK;
}

static Herror DBFetchXLD_Locked(Hproc_handle proc_handle, Hkey id, int* type, void* data, Hkey** uses,
                  int32_t* num) {
  DBXLD* node = (DBXLD*)id;

  (void)proc_handle;
  if (node == NULL)
    return HDB_ERR_NULL_XLD;
  if (!HdbIsXldMagic(node->magic))
    return HDB_ERR_WRONG_XLD;

  if (type != NULL)
    *type = (int)(node->magic - DB_MAGIC_OK);
  if (data != NULL)
    *(void**)data = node->xld;
  if (uses != NULL)
    *uses = node->uses;
  if (num != NULL)
    *num = (int32_t)node->num_uses;
  return H_MSG_OK;
}

static Herror DBDelXLD_Locked(Hproc_handle proc_handle, Hkey id) {
  DBXLD*   node = (DBXLD*)id;
  DBhandle db   = HdbOf(proc_handle);
  INT4_8   remaining;
  int32_t  i;

  if (node == NULL)
    return HDB_ERR_NULL_XLD;
  if (!HdbIsXldMagic(node->magic) || db == NULL)
    return HDB_ERR_WRONG_XLD;

  remaining = InterlockedDecrement64(&node->counter);
  if (remaining > 0) /* @0x18076accd: retire unless still referenced */
    return H_MSG_OK;

  if (node->uses != NULL)
  {
    for (i = 0; i < (int32_t)node->num_uses; i++)
      if (node->uses[i] != NULL)
        DBDelXLD_Locked(proc_handle, node->uses[i]);
    if (node->clear != NULL && node->xld != NULL)
      node->clear(proc_handle, node->xld);
    node->xld = NULL;
    free(node->uses);
    node->uses = NULL;
  }
  else if (node->clear != NULL && node->xld != NULL)
  {
    node->clear(proc_handle, node->xld);
    node->xld = NULL;
  }
  node->num_uses = 0;

  node->magic = (uint32_t)(DB_MAGIC_CLEARED + (node->magic - DB_MAGIC_OK));

  if (node->pred != NULL)
    node->pred->succ = node->succ;
  if (node->succ != NULL)
    node->succ->pred = node->pred;
  node->pred = NULL;

  if (node->list != NULL)
    db = (DBhandle)node->list;
  node->succ = db->DBXLDSave;
  db->DBXLDSave = node;
  if (db->CountXLD > 0)
    db->CountXLD--;
  return H_MSG_OK;
}

/* ------------------------------------------------------------------------- */
/* shutdown                                                                  */
/* ------------------------------------------------------------------------- */

/* DBCloseRoots @0x180768bc0 walks every management list and disposes of the
   remaining objects; DBCloseHandle additionally releases the handle itself.
   Payloads owned by other domains (runlength regions, images, XLD data) are
   released by those domains, so only the nodes are freed here. */

static void HdbFreeSaveChain(void* first, size_t node_size)
{
  unsigned char* node = (unsigned char*)first;
  size_t succ_offset;

  if (node_size == sizeof(DBObjectTuple))
    succ_offset = 0x20;
  else if (node_size == sizeof(DBObject))
    succ_offset = 0x30;
  else if (node_size == sizeof(DBRegion))
    succ_offset = 0x30;
  else if (node_size == sizeof(DBImage))
    succ_offset = 0x68;
  else if (node_size == sizeof(DBXLD))
    succ_offset = 0x40;
  else
    return;
  while (node != NULL)
  {
    unsigned char* next = *(unsigned char**)(node + succ_offset);
    free(node);
    node = next;
  }
}

static Herror DBCloseRoots_Locked(Hproc_handle proc_handle) {
  DBhandle db = HdbOf(proc_handle);

  if (db == NULL)
    return H_MSG_OK;

  while (db->DBObjectTupleRoot != NULL && db->DBObjectTupleRoot->succ != NULL)
  {
    DBObjectTuple* node = db->DBObjectTupleRoot->succ;
    db->DBObjectTupleRoot->succ = node->succ;
    if (node->succ != NULL)
      node->succ->pred = db->DBObjectTupleRoot;
    free(node->object);
    free(node);
  }
  while (db->DBObjectRoot != NULL && db->DBObjectRoot->succ != NULL)
  {
    DBObject* node = db->DBObjectRoot->succ;
    db->DBObjectRoot->succ = node->succ;
    if (node->succ != NULL)
      node->succ->pred = db->DBObjectRoot;
    (void)HXFreeGeneral(proc_handle, node->image);
    free(node);
  }
  while (db->DBRegionRoot != NULL && db->DBRegionRoot->succ != NULL)
  {
    DBRegion* node = db->DBRegionRoot->succ;
    Herror err;
    node->counter = 0;
    err = DBDelRegion_Locked(proc_handle, node);
    if (err != H_MSG_OK)
      return err;
  }
  while (db->DBImageRoot != NULL && db->DBImageRoot->succ != NULL)
  {
    DBImage* node = db->DBImageRoot->succ;
    Herror err;
    if (node->magic != DB_MAGIC_IMAGE)
    {
      db->DBImageRoot->succ = node->succ;
      if (node->succ != NULL)
        node->succ->pred = db->DBImageRoot;
      node->pred = NULL;
      node->succ = db->DBImageSave;
      db->DBImageSave = node;
      if (db->CountImage > 0)
        db->CountImage--;
      if (db->NumImgObjs > 0)
        db->NumImgObjs--;
      continue;
    }
    node->counter = 0;
    err = DBDelImage_Locked(proc_handle, node);
    if (err != H_MSG_OK)
      return err;
  }
  while (db->DBXLDRoot != NULL && db->DBXLDRoot->succ != NULL)
  {
    DBXLD* node = db->DBXLDRoot->succ;
    Herror err;
    node->counter = 0;
    err = DBDelXLD_Locked(proc_handle, node);
    if (err != H_MSG_OK)
      return err;
  }

  HdbFreeSaveChain(db->DBObjectTupleSave, sizeof(DBObjectTuple));
  HdbFreeSaveChain(db->DBObjectSave, sizeof(DBObject));
  HdbFreeSaveChain(db->DBRegionSave, sizeof(DBRegion));
  HdbFreeSaveChain(db->DBImageSave, sizeof(DBImage));
  HdbFreeSaveChain(db->DBXLDSave, sizeof(DBXLD));

  free(db->DBObjectTupleRoot);
  free(db->DBObjectRoot);
  free(db->DBRegionRoot);
  free(db->DBImageRoot);
  free(db->DBXLDRoot);

  db->DBObjectTupleRoot = NULL;
  db->DBObjectTupleSave = NULL;
  db->DBObjectRoot      = NULL;
  db->DBObjectSave      = NULL;
  db->DBRegionRoot      = NULL;
  db->DBRegionSave      = NULL;
  db->DBImageRoot       = NULL;
  db->DBImageSave       = NULL;
  db->DBXLDRoot         = NULL;
  db->DBXLDSave         = NULL;

  db->CountObjectTuple = 0;
  db->CountObject      = 0;
  db->CountRegion      = 0;
  db->CountImage       = 0;
  db->CountXLD         = 0;
  db->NumImgObjs       = 0;

  return H_MSG_OK;
}

static Herror DBCloseHandle_Locked(Hproc_handle proc_handle) {
  HProcInstance* inst = (HProcInstance*)proc_handle;
  DBhandle db = HdbOf(proc_handle);
  Herror err;
  if (inst == NULL || inst->ctx == NULL || db == NULL)
    return H_MSG_OK;
  if (db != g_db_handle)
  {
    err = DBWriteBackHandle_Locked(proc_handle);
    if (err != H_MSG_OK)
      return err;
  }
  err = DBCloseRoots_Locked(proc_handle);
  if (err != H_MSG_OK)
    return err;
  free(db);
  if (db == g_db_handle)
  {
    g_db_handle = NULL;
    g_db_ready = 0;
    g_db_shared = false;
  }
  inst->ctx->db = NULL;
  return H_MSG_OK;
}

/* DBCopyObjectId / DBDelObjectId -- the shipped halcon.dll exports these two
   and halconcpp's HalconAPI::CopyObject / ClearObject call them. In this tree
   the tuple aware retain/release helpers above already do the work, so the ids
   are just aliases. */
static Herror DBCopyObjectId_Locked(Hproc_handle proc_handle, Hkey id,
                                 Hkey* new_id) {
  return DBObjectRetain_Locked(proc_handle, id, new_id);
}

static Herror DBDelObjectId_Locked(Hproc_handle proc_handle, Hkey id) {
  /* Called from halconcpp's HObjectBase destructor, which has no call instance
     to hand down. An output parameter is not always a single DBObject: an
     operator such as connection publishes its components as one
     DBObjectTuple, so this has to go through the tuple aware release --
     DBDelObject alone answers HDB_ERR_WRONG_OBJECT for a tuple, and
     HalconAPI::ClearObject turns that into an exception thrown from a
     destructor. */
  if (id == NULL)
    return H_MSG_OK;
  return DBObjectRelease_Locked(proc_handle, id);
}


/*===========================================================================*/
/*                          database entry serialisation                     */
/*===========================================================================*/

/*
 * One re-entrant lock serialises every public entry point.  Re-entrancy is
 * required, not optional: DBDelObject reaches DBDelRegion, DBStoreObject
 * reaches DBRequestRegion, DBObjectCount walks the object table.  Before this
 * lock existed the handle list and the object counters in this file were
 * plain memory writes, so two threads calling gen_region_runs and
 * DBStoreRegion at once corrupted them.  HpThreadRecursiveMutex* is the
 * primitive HpThread.h provides for exactly this shape.
 */
static H_pthread_mutex_t g_db_lock;
static INIT_ONCE         g_db_lock_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK HdbLockInit(PINIT_ONCE once, PVOID param, PVOID* ctx)
{
  (void)once;
  (void)param;
  (void)ctx;
  return HpThreadRecursiveMutexInit(&g_db_lock) == H_MSG_OK ? TRUE : FALSE;
}

static void HdbLock(void)
{
  InitOnceExecuteOnce(&g_db_lock_once, HdbLockInit, NULL, NULL);
  HpThreadRecursiveMutexLock(&g_db_lock);
}

static void HdbUnlock(void)
{
  HpThreadRecursiveMutexUnlock(&g_db_lock);
}

Herror DBInitRoots(Hproc_handle proc_handle)
{
  Herror err;

  HdbLock();
  err = DBInitRoots_Locked(proc_handle);
  HdbUnlock();
  return err;
}

Herror DBInitHandle(Hproc_handle proc_handle, bool shared)
{
  Herror err;

  HdbLock();
  err = DBInitHandle_Locked(proc_handle, shared);
  HdbUnlock();
  return err;
}

Herror DBWriteBackHandle(Hproc_handle proc_handle)
{
  HProcInstance* inst = (HProcInstance*)proc_handle;
  DBhandle src;
  Herror err;

  if (inst == NULL || inst->ctx == NULL)
    return H_MSG_FAIL;
  src = (DBhandle)inst->ctx->db;
  if (g_db_on || src == NULL || src == g_db_handle)
    return H_MSG_OK;
  if (src->CountObjectTuple == 0 && src->CountObject == 0 &&
      src->CountRegion == 0 && src->CountImage == 0 && src->CountXLD == 0 &&
      src->NumImgObjs == 0)
    return H_MSG_OK;
  HdbLock();
  err = DBWriteBackHandle_Locked(proc_handle);
  HdbUnlock();
  return err;
}

Herror DBFreeCaches(void)
{
  Herror err;

  HdbLock();
  err = DBFreeCaches_Locked();
  HdbUnlock();
  return err;
}

Herror DBCountObjectTuple(INT4_8* num)
{
  Herror err;

  HdbLock();
  err = DBCountObjectTuple_Locked(num);
  HdbUnlock();
  return err;
}

Herror DBCountObject(INT4_8* num)
{
  Herror err;

  HdbLock();
  err = DBCountObject_Locked(num);
  HdbUnlock();
  return err;
}

Herror DBCountRegion(INT4_8* num)
{
  Herror err;

  HdbLock();
  err = DBCountRegion_Locked(num);
  HdbUnlock();
  return err;
}

Herror DBCountImage(INT4_8* num)
{
  Herror err;

  HdbLock();
  err = DBCountImage_Locked(num);
  HdbUnlock();
  return err;
}

Herror DBCountXLD(INT4_8* num)
{
  Herror err;

  HdbLock();
  err = DBCountXLD_Locked(num);
  HdbUnlock();
  return err;
}

Herror DBStoreTuple(Hproc_handle proc_handle, Hkey const* ids, INT4_8 num, Hkey* id)
{
  Herror err;

  HdbLock();
  err = DBStoreTuple_Locked(proc_handle, ids, num, id);
  HdbUnlock();
  return err;
}

Herror DBFetchTuple(Hproc_handle proc_handle, Hkey id, Hkey** ids, INT4_8* num)
{
  Herror err;

  HdbLock();
  err = DBFetchTuple_Locked(proc_handle, id, ids, num);
  HdbUnlock();
  return err;
}

Herror DBDelTuple(Hproc_handle proc_handle, Hkey id)
{
  Herror err;

  HdbLock();
  err = DBDelTuple_Locked(proc_handle, id);
  HdbUnlock();
  return err;
}

Herror DBStoreRegion(Hproc_handle proc_handle, Hrlregion* region, Hkey* id)
{
  Herror err;

  HdbLock();
  err = DBStoreRegion_Locked(proc_handle, region, id);
  HdbUnlock();
  return err;
}

Herror DBFetchRegion(Hproc_handle proc_handle, Hkey id, Hrlregion** region)
{
  Herror err;

  HdbLock();
  err = DBFetchRegion_Locked(proc_handle, id, region);
  HdbUnlock();
  return err;
}

Herror DBRequestRegion(Hproc_handle proc_handle, DBRegion* ptr)
{
  Herror err;

  HdbLock();
  err = DBRequestRegion_Locked(proc_handle, ptr);
  HdbUnlock();
  return err;
}

Herror DBDelRegion(Hproc_handle proc_handle, DBRegion* ptr)
{
  Herror err;

  HdbLock();
  err = DBDelRegion_Locked(proc_handle, ptr);
  HdbUnlock();
  return err;
}

Herror DBStoreObject(Hproc_handle proc_handle, Hkey region_id, Hkey* image_ids, int num, bool copy, Hkey* id)
{
  Herror err;

  HdbLock();
  err = DBStoreObject_Locked(proc_handle, region_id, image_ids, num, copy, id);
  HdbUnlock();
  return err;
}

Herror DBFetchObject(Hproc_handle proc_handle, Hkey id, Hkey* region_id, Hkey** image_ids, int* num)
{
  Herror err;

  HdbLock();
  err = DBFetchObject_Locked(proc_handle, id, region_id, image_ids, num);
  HdbUnlock();
  return err;
}

Herror DBRetainObject(Hproc_handle proc_handle, Hkey id, Hkey* out)
{
  Herror err;

  HdbLock();
  err = DBRetainObject_Locked(proc_handle, id, out);
  HdbUnlock();
  return err;
}

Herror DBObjectCount(Hproc_handle proc_handle, Hkey obj, INT4_8* num)
{
  Herror err;

  HdbLock();
  err = DBObjectCount_Locked(proc_handle, obj, num);
  HdbUnlock();
  return err;
}

Herror DBObjectElement(Hproc_handle proc_handle, Hkey obj, INT4_8 index, Hkey* out)
{
  Herror err;

  HdbLock();
  err = DBObjectElement_Locked(proc_handle, obj, index, out);
  HdbUnlock();
  return err;
}

Herror DBObjectRetain(Hproc_handle proc_handle, Hkey obj, Hkey* out)
{
  Herror err;

  HdbLock();
  err = DBObjectRetain_Locked(proc_handle, obj, out);
  HdbUnlock();
  return err;
}

Herror DBObjectRelease(Hproc_handle proc_handle, Hkey obj)
{
  Herror err;

  HdbLock();
  err = DBObjectRelease_Locked(proc_handle, obj);
  HdbUnlock();
  return err;
}

/* DBCopyObject -- declared in DBNew.h and imported by extension package
   supply code (HPCopyObj @0x75e840 calls it). The shipped helper behind it
   re-stores region and images with copy == true, producing an independent
   object node, which is exactly what DBObjectRetain_Locked does. */
HLibExport Herror DBCopyObject(Hproc_handle proc_handle, Hkey id, Hkey* new_id)
{
  Herror err;

  HdbLock();
  err = DBObjectRetain_Locked(proc_handle, id, new_id);
  HdbUnlock();
  return err;
}

Herror DBStoreImage(Hproc_handle proc_handle, Himage const* image, Hkey* id)
{
  Herror err;

  HdbLock();
  err = DBStoreImage_Locked(proc_handle, image, id);
  HdbUnlock();
  return err;
}

Herror DBFetchImage(Hproc_handle proc_handle, Hkey id, Himage** image)
{
  Herror err;

  HdbLock();
  err = DBFetchImage_Locked(proc_handle, id, image);
  HdbUnlock();
  return err;
}

Herror DBRetainImage(Hproc_handle proc_handle, DBImage* ptr)
{
  Herror err;

  HdbLock();
  err = DBRetainImage_Locked(proc_handle, ptr);
  HdbUnlock();
  return err;
}

Herror DBDelImage(Hproc_handle proc_handle, DBImage* ptr)
{
  Herror err;

  HdbLock();
  err = DBDelImage_Locked(proc_handle, ptr);
  HdbUnlock();
  return err;
}

Herror DBDelObject(Hproc_handle proc_handle, Hkey id)
{
  Herror err;

  HdbLock();
  err = DBDelObject_Locked(proc_handle, id);
  HdbUnlock();
  return err;
}

/* Attach (or replace) one image channel of a stored object.  Growing the
   channel table when comp exceeds the current count.  This is the mutation
   the extension-package HLI (HCrObj/HPutDImage) builds on: the object is
   created empty and filled in place, the way the shipped runtime does it. */
Herror DBObjectSetImage(Hproc_handle proc_handle, Hkey id, int comp, Hkey image_id)
{
  DBObject* node = (DBObject*)id;
  DBImage*  img  = (DBImage*)image_id;
  Herror    err  = H_MSG_OK;

  if (node == NULL || comp < 1 || node->magic != DB_MAGIC_OBJECT)
    return H_MSG_FAIL;

  HdbLock();
  if ((int)node->num < comp)
  {
    DBImagePtr* grown;
    int         old = (int)node->num;
    int         n   = comp;

    if (HXAllocGeneral(proc_handle, 0, (size_t)n * sizeof(DBImagePtr),
                       (void**)&grown, NULL, 0) != H_MSG_OK)
    {
      HdbUnlock();
      return H_MSG_FAIL;
    }
    if (node->image != NULL)
    {
      memcpy(grown, node->image, (size_t)old * sizeof(DBImagePtr));
      /* the old array came from the HAlloc pool */
      (void)HXFree(proc_handle, node->image);
    }
    memset(grown + old, 0, (size_t)(n - old) * sizeof(DBImagePtr));
    node->image = grown;
    node->num   = (uint16_t)n;
  }
  {
    DBImage* old_img = node->image[comp - 1];

    if (old_img != NULL && old_img != img)
      (void)HdbReleaseIconic(proc_handle, old_img);
    node->image[comp - 1] = img;
    if (img != NULL)
      InterlockedIncrement64(&img->counter);
  }
  HdbUnlock();
  return err;
}

/* Replace the domain region of a stored object (HPutRect). */
Herror DBObjectSetRegion(Hproc_handle proc_handle, Hkey id, Hkey region_id)
{
  DBObject* node = (DBObject*)id;
  DBRegion* reg  = (DBRegion*)region_id;

  if (node == NULL || node->magic != DB_MAGIC_OBJECT)
    return H_MSG_FAIL;

  HdbLock();
  if (node->region != reg)
  {
    if (reg != NULL)
      HdbRetainIconic(reg);
    if (node->region != NULL)
      (void)HdbReleaseIconic(proc_handle, node->region);
    node->region = reg;
  }
  HdbUnlock();
  return H_MSG_OK;
}

Herror DBStoreXLD(Hproc_handle proc_handle, void* data, int type, Hkey* uses, int32_t num, DBFreeProc free_proc, Hkey* id)
{
  Herror err;

  HdbLock();
  err = DBStoreXLD_Locked(proc_handle, data, type, uses, num, free_proc, id);
  HdbUnlock();
  return err;
}

Herror DBFetchXLD(Hproc_handle proc_handle, Hkey id, int* type, void* data, Hkey** uses, int32_t* num)
{
  Herror err;

  HdbLock();
  err = DBFetchXLD_Locked(proc_handle, id, type, data, uses, num);
  HdbUnlock();
  return err;
}

Herror DBDelXLD(Hproc_handle proc_handle, Hkey id)
{
  Herror err;

  HdbLock();
  err = DBDelXLD_Locked(proc_handle, id);
  HdbUnlock();
  return err;
}

Herror DBCloseRoots(Hproc_handle proc_handle)
{
  Herror err;

  HdbLock();
  err = DBCloseRoots_Locked(proc_handle);
  HdbUnlock();
  return err;
}

Herror DBCloseHandle(Hproc_handle proc_handle)
{
  Herror err;

  HdbLock();
  err = DBCloseHandle_Locked(proc_handle);
  HdbUnlock();
  return err;
}

HLibExport Herror DBCopyObjectId(Hproc_handle proc_handle, Hkey id, Hkey* new_id)
{
  Herror err;

  HdbLock();
  err = DBCopyObjectId_Locked(proc_handle, id, new_id);
  HdbUnlock();
  return err;
}

HLibExport Herror DBDelObjectId(Hproc_handle proc_handle, Hkey id)
{
  Herror err;

  HdbLock();
  err = DBDelObjectId_Locked(proc_handle, id);
  HdbUnlock();
  return err;
}
