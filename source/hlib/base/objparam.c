/*****************************************************************************
 * objparam.c -- object parameter helpers shared by the operator bodies
 *****************************************************************************
 *
 * CStoreInpKeyPar keeps the original Hobject handle in the handle slot
 * (ctx+0x050) for every input object, which is where the DBFetchObject result
 * for a non-database handle also points. The shipped code only fills that slot
 * for non-database handles, so HalconLite's slot is a strict superset: the
 * database case additionally remembers the handle so an operator body can fetch
 * the images of its input object again.
 *
 *****************************************************************************/

#include <stdio.h>
#include <stdlib.h>

#include "Halcon.h"
#include "hlib/DBNew.h"

#include "objparam.h"
#include "tuple_op.h"

Himage* HProcInObjImage(Hproc_handle proc_handle, int par)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx;
  Hkey           handle;
  Hkey           region_id = 0;
  Hkey*          images = NULL;
  int            num = 0;

  if (p == NULL || p->ctx == NULL)
    return NULL;
  ctx = p->ctx;
  if (par <= 0 || par >= HPROC_MAX_OBJ_PAR)
    return NULL;

  handle = HProcInObjHandle(ctx, par);
  if (handle == NULL)
    return NULL;

  if (DBFetchObject(proc_handle, handle, &region_id, &images, &num) != H_MSG_OK)
    return NULL;
  if (images == NULL || num <= 0)
    return NULL;

  return &((DBImage*)images[0])->image;
}

Hrlregion* HProcInObjRegion(Hproc_handle proc_handle, int par)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx;
  Hkey           handle;
  Hkey           region_id = 0;
  Hkey*          images = NULL;
  int            num = 0;
  Hrlregion*     region = NULL;

  if (p == NULL || p->ctx == NULL)
    return NULL;
  ctx = p->ctx;
  if (par <= 0 || par >= HPROC_MAX_OBJ_PAR)
    return NULL;

  handle = HProcInObjHandle(ctx, par);
  if (handle == NULL)
    return NULL;
  /* handle is already the resolved object: CStoreInpKeyPar unwraps a one
     element object tuple before it stores the handle (see storeobj.c) */
  if (DBFetchObject(proc_handle, handle, &region_id, &images, &num) != H_MSG_OK)
    return NULL;
  if (region_id == 0)
    return NULL;
  if (DBFetchRegion(proc_handle, region_id, &region) != H_MSG_OK)
    return NULL;
  return region;
}

/* HcStoreOO (halconc @0x180001580) answers with *(Hobject*)ctx[0x570 + par*8]
   after checking that ctx[0x5c0 + par*8] holds exactly 1, so publishing means
   writing the handle into the per-parameter cell and pointing the data slot at
   it. */
static Herror HProcPublishOutObj(HProcContext* ctx, int par, Hkey obj_key)
{
  Hkey*   cells;
  void**  data;
  INT4_8* defined;

  cells   = (Hkey*)(void*)((unsigned char*)ctx + HPROC_CTX_OUT_OBJ_CELL);
  data    = (void**)(void*)((unsigned char*)ctx + HPROC_CTX_OUT_OBJ_DATA);
  defined = (INT4_8*)(void*)((unsigned char*)ctx + HPROC_CTX_OUT_OBJ_DEF);

  cells[par]   = obj_key;
  data[par]    = (void*)&cells[par];
  defined[par] = 1;
  return H_MSG_OK;
}

Herror HProcSetOutObjHandle(Hproc_handle proc_handle, int par, Hkey obj_key)
{
  HProcInstance* p = (HProcInstance*)proc_handle;

  if (p == NULL || p->ctx == NULL || obj_key == NULL)
    return H_MSG_FAIL;
  if (par <= 0 || par >= HPROC_MAX_OBJ_PAR)
    return H_MSG_FAIL;
  return HProcPublishOutObj(p->ctx, par, obj_key);
}

/* Store one region as a database object; ownership of `region` moves in. */
static Herror HProcSetOutObjRegionSingle(HProcInstance* p, Hrlregion* region,
                                         Hkey* out)
{
  Hkey region_key = NULL;

  if (out == NULL || region == NULL)
    return H_MSG_FAIL;
  *out = NULL;
  if (DBStoreRegion((Hproc_handle)p, region, &region_key) != H_MSG_OK)
    return H_MSG_FAIL;
  /* A threshold style region carries no gray values, hence no image array. */
  return DBStoreObject((Hproc_handle)p, region_key, NULL, 0, true, out);
}

Herror HProcSetOutObjRegion(Hproc_handle proc_handle, int par, Hrlregion* region)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Hkey           obj_key = NULL;

  if (p == NULL || p->ctx == NULL || region == NULL)
    return H_MSG_FAIL;
  if (par <= 0 || par >= HPROC_MAX_OBJ_PAR)
    return H_MSG_FAIL;
  if (HProcSetOutObjRegionSingle(p, region, &obj_key) != H_MSG_OK)
    return H_MSG_FAIL;
  return HProcSetOutObjHandle(proc_handle, par, obj_key);
}

int HProcInObjChannelCount(Hproc_handle proc_handle, int par)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Hkey           handle;
  Hkey           region_id = 0;
  Hkey*          images = NULL;
  int            num = 0;

  if (p == NULL || p->ctx == NULL)
    return 0;
  if (par <= 0 || par >= HPROC_MAX_OBJ_PAR)
    return 0;
  handle = HProcInObjHandle(p->ctx, par);
  if (handle == NULL)
    return 0;
  if (DBFetchObject(proc_handle, handle, &region_id, &images, &num) != H_MSG_OK)
    return 0;
  return num;
}

Himage* HProcInObjImageChannel(Hproc_handle proc_handle, int par, int ch)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Hkey           handle;
  Hkey           region_id = 0;
  Hkey*          images = NULL;
  int            num = 0;

  if (p == NULL || p->ctx == NULL || ch < 0)
    return NULL;
  if (par <= 0 || par >= HPROC_MAX_OBJ_PAR)
    return NULL;
  handle = HProcInObjHandle(p->ctx, par);
  if (handle == NULL)
    return NULL;
  if (DBFetchObject(proc_handle, handle, &region_id, &images, &num) != H_MSG_OK)
    return NULL;
  if (images == NULL || ch >= num)
    return NULL;
  return &((DBImage*)images[ch])->image;
}

Herror HProcStoreObjImageChannel(Hproc_handle proc_handle, int par, int ch,
                                 Hkey* out)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Hkey           handle;
  Hkey           region_id = 0;
  Hkey*          images = NULL;
  int            num = 0;

  if (out == NULL)
    return H_MSG_FAIL;
  *out = NULL;
  if (p == NULL || p->ctx == NULL || ch < 0 ||
      par <= 0 || par >= HPROC_MAX_OBJ_PAR)
    return H_MSG_FAIL;
  handle = HProcInObjHandle(p->ctx, par);
  if (handle == NULL ||
      DBFetchObject(proc_handle, handle, &region_id, &images, &num) != H_MSG_OK ||
      region_id == NULL || images == NULL || ch >= num)
    return H_MSG_FAIL;
  return DBStoreObject(proc_handle, region_id, &images[ch], 1, true, out);
}

Herror HProcStoreObjImageDomain(Hproc_handle proc_handle, int par,
                                Hkey region_id, Hkey* out)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Hkey           handle;
  Hkey           input_region = NULL;
  Hkey*          images = NULL;
  int            num = 0;

  if (out == NULL)
    return H_MSG_FAIL;
  *out = NULL;
  if (p == NULL || p->ctx == NULL || region_id == NULL ||
      par <= 0 || par >= HPROC_MAX_OBJ_PAR)
    return H_MSG_FAIL;
  handle = HProcInObjHandle(p->ctx, par);
  if (handle == NULL ||
      DBFetchObject(proc_handle, handle, &input_region, &images, &num) != H_MSG_OK ||
      images == NULL || num <= 0)
    return H_MSG_FAIL;
  return DBStoreObject(proc_handle, region_id, images, num, true, out);
}

Herror HProcSetOutObjImage(Hproc_handle proc_handle, int par, Himage* image,
                           Hrlregion* domain)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx;
  Hkey           image_key = NULL;
  Hkey           region_key = NULL;
  Hkey           obj_key = NULL;
  Hkey           image_ids[1];

  if (p == NULL || p->ctx == NULL || image == NULL || domain == NULL)
    return H_MSG_FAIL;
  if (par <= 0 || par >= HPROC_MAX_OBJ_PAR)
    return H_MSG_FAIL;
  ctx = p->ctx;

  if (DBStoreImage(proc_handle, image, &image_key) != H_MSG_OK)
    return H_MSG_FAIL;
  if (DBStoreRegion(proc_handle, domain, &region_key) != H_MSG_OK)
    return H_MSG_FAIL;

  /* copy == true: the database copies the image array and takes its own
     references, the caller keeps ownership of the temporary array */
  image_ids[0] = image_key;
  if (DBStoreObject(proc_handle, region_key, image_ids, 1, true, &obj_key) !=
      H_MSG_OK)
    return H_MSG_FAIL;

  return HProcPublishOutObj(ctx, par, obj_key);
}

Herror HProcStoreObjImage(Hproc_handle proc_handle, Himage* image,
                          Hrlregion* domain, Hkey* out)
{
  Hkey image_key = NULL;
  Hkey region_key = NULL;
  Hkey image_ids[1];

  if (out == NULL || image == NULL || domain == NULL)
    return H_MSG_FAIL;
  *out = NULL;
  if (DBStoreImage(proc_handle, image, &image_key) != H_MSG_OK)
    return H_MSG_FAIL;
  if (DBStoreRegion(proc_handle, domain, &region_key) != H_MSG_OK)
    return H_MSG_FAIL;

  image_ids[0] = image_key;
  return DBStoreObject(proc_handle, region_key, image_ids, 1, true, out);
}

Herror HProcStoreObjImageChannels(Hproc_handle proc_handle,
                                  Himage* const* images, int num,
                                  Hrlregion* domain, Hkey* out)
{
  Hkey region_key = NULL;
  Hkey image_ids[16];
  int  i;

  if (out == NULL || images == NULL || domain == NULL)
    return H_MSG_FAIL;
  if (num <= 0 || num > (int)(sizeof(image_ids) / sizeof(image_ids[0])))
    return H_MSG_FAIL;
  *out = NULL;
  if (DBStoreRegion(proc_handle, domain, &region_key) != H_MSG_OK)
    return H_MSG_FAIL;
  for (i = 0; i < num; i++)
    if (DBStoreImage(proc_handle, images[i], &image_ids[i]) != H_MSG_OK)
      return H_MSG_FAIL;
  return DBStoreObject(proc_handle, region_key, image_ids, num, true, out);
}

/* Publish `num` freshly created channel images plus their shared domain region
 * as one multichannel output object (what compose3 / dump_window_image answer).
 * DBStoreObject takes its own references on the image nodes; the caller keeps
 * ownership of the temporary arrays and of the pixel payloads. */
Herror HProcSetOutObjImageChannels(Hproc_handle proc_handle, int par,
                                   Himage* const* images, int num,
                                   Hrlregion* domain)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  HProcContext*  ctx;
  Hkey           region_key = NULL;
  Hkey           obj_key = NULL;
  Hkey           image_ids[16];
  int            i;

  if (p == NULL || p->ctx == NULL || images == NULL || domain == NULL)
    return H_MSG_FAIL;
  if (num <= 0 || num > (int)(sizeof(image_ids) / sizeof(image_ids[0])))
    return H_MSG_FAIL;
  if (par <= 0 || par >= HPROC_MAX_OBJ_PAR)
    return H_MSG_FAIL;
  ctx = p->ctx;

  if (DBStoreRegion(proc_handle, domain, &region_key) != H_MSG_OK)
    return H_MSG_FAIL;
  for (i = 0; i < num; i++)
    if (DBStoreImage(proc_handle, images[i], &image_ids[i]) != H_MSG_OK)
      return H_MSG_FAIL;

  if (DBStoreObject(proc_handle, region_key, image_ids, num, true, &obj_key) !=
      H_MSG_OK)
    return H_MSG_FAIL;

  return HProcPublishOutObj(ctx, par, obj_key);
}

/* Number of components of an input object parameter.
 *
 * CCountObj @0x2e70b80 reaches the count through the generic parameter reader
 * func_0x18083d680(proc, 7, 1, &n, ...) -- param id 7 with mode 1 is "component
 * count of object parameter <par>". HalconLite resolves the same number from
 * the stored handle, which is the DBObjectTuple length or 1 for a single node
 * (see DBObjectCount in db.c). */
INT4_8 HProcInObjComponentCount(Hproc_handle proc_handle, int par)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  INT4_8         n = 0;

  if (p == NULL || p->ctx == NULL)
    return 0;
  if (par <= 0 || par >= HPROC_MAX_OBJ_PAR)
    return 0;
  if (DBObjectCount(proc_handle, HProcInObjHandle(p->ctx, par), &n) != H_MSG_OK)
    return 0;
  return n;
}

Herror HProcInObjValidate(Hproc_handle proc_handle, int par)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Hkey           obj;
  INT4_8         n = 0;

  if (p == NULL || p->ctx == NULL)
    return H_MSG_FAIL;
  if (par <= 0 || par >= HPROC_MAX_OBJ_PAR)
    return H_MSG_FAIL;
  obj = HProcInObjHandle(p->ctx, par);
  if (obj == NULL)
    return H_MSG_OK; /* the parameter carries no object, nothing to check */
  return DBObjectCount(proc_handle, obj, &n);
}

Hrlregion* HProcInObjRegionAt(Hproc_handle proc_handle, int par, INT4_8 index)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Hkey           obj = NULL;
  Hkey           region_id = NULL;
  Hkey*          images = NULL;
  int            num = 0;
  Hrlregion*     region = NULL;

  if (p == NULL || p->ctx == NULL)
    return NULL;
  if (par <= 0 || par >= HPROC_MAX_OBJ_PAR || index < 0)
    return NULL;
  if (DBObjectElement(proc_handle, HProcInObjHandle(p->ctx, par), index, &obj) !=
      H_MSG_OK)
    return NULL;
  if (DBFetchObject(proc_handle, obj, &region_id, &images, &num) != H_MSG_OK)
    return NULL;
  if (region_id == NULL)
    return NULL;
  if (DBFetchRegion(proc_handle, region_id, &region) != H_MSG_OK)
    return NULL;
  return region;
}

HLibExport Herror HPGetObjNum(Hproc_handle proc_handle, int par_num, INT4_8* num)
{
  HProcInstance* p = (HProcInstance*)proc_handle;

  if (num == NULL)
    return H_MSG_FAIL;
  *num = 0;
  if (par_num <= 0 || par_num >= HPROC_MAX_OBJ_PAR)
    return 0x835;
  if (p == NULL || p->ctx == NULL)
    return H_MSG_FAIL;
  return DBObjectCount(proc_handle, HProcInObjHandle(p->ctx, par_num), num);
}

HLibExport Herror HPGetObj(Hproc_handle proc_handle, int par_num, INT4_8 obj_num,
                           Hkey* key)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Herror err;
  if (key == NULL)
    return H_MSG_FAIL;
  *key = NULL;
  if (par_num <= 0 || par_num >= HPROC_MAX_OBJ_PAR)
    return 0x835;
  if (obj_num <= 0)
    return 0x836;
  if (p == NULL || p->ctx == NULL)
    return H_MSG_FAIL;
  err = DBObjectElement(proc_handle, HProcInObjHandle(p->ctx, par_num),
                        obj_num - 1, key);
  return err == 0xfd4 ? 0x836 : err;
}

HLibExport Herror HPGetComp(Hproc_handle proc_handle, Hkey obj_key, int comp,
                            Hkey* key)
{
  Hkey region = NULL;
  Hkey* images = NULL;
  int num = 0;
  Herror err;
  if (key == NULL)
    return H_MSG_FAIL;
  *key = NULL;
  if (comp < 0)
    return H_MSG_OK;
  err = DBFetchObject(proc_handle, obj_key, &region, &images, &num);
  if (err != H_MSG_OK)
    return err;
  if (comp == 0)
    *key = region;
  else if (comp <= num)
    *key = images[comp - 1];
  return H_MSG_OK;
}

HLibExport Herror HPGetImage(Hproc_handle proc_handle, Hkey image_key,
                             Himage* image)
{
  Himage* stored = NULL;
  Herror err;

  if (image == NULL)
    return H_MSG_FAIL;
  err = DBFetchImage(proc_handle, image_key, &stored);
  if (err != H_MSG_OK)
    return err;
  if (stored == NULL)
    return H_MSG_FAIL;
  *image = *stored;
  return H_MSG_OK;
}

HLibExport Herror HPGetFRL(Hproc_handle proc_handle, Hkey rl_key,
                           Hrlregion** region)
{
  return DBFetchRegion(proc_handle, rl_key, region);
}

/* Store `count` regions as one output object parameter.
 *
 * The shipped code appends one object per component through CStoreOutpKeyPar
 * and halconc's HcStoreOO (@0x180001580) then reads element 0 of that array, so
 * a multi component result reaches the caller as a single handle. HalconLite
 * stores the same thing as one DBObjectTuple, which is what the object handle
 * operators already understand. */
Herror HProcSetOutObjRegions(Hproc_handle proc_handle, int par,
                             Hrlregion** regions, INT4_8 count)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Hkey*          objects = NULL;
  Hkey           tuple = NULL;
  INT4_8         i;
  Herror         err;

  if (p == NULL || p->ctx == NULL || regions == NULL || count < 0)
    return H_MSG_FAIL;
  if (par <= 0 || par >= HPROC_MAX_OBJ_PAR)
    return H_MSG_FAIL;

  if (count > 0)
  {
    objects = (Hkey*)calloc((size_t)count, sizeof(Hkey));
    if (objects == NULL)
      return H_MSG_FAIL;
  }
  for (i = 0; i < count; i++)
  {
    err = HProcSetOutObjRegionSingle(p, regions[i], &objects[i]);
    if (err != H_MSG_OK)
    {
      INT4_8 k;
      for (k = 0; k < i; k++)
        DBDelObject(proc_handle, objects[k]);
      free(objects);
      return err;
    }
  }
  err = DBStoreTuple(proc_handle, objects, count, &tuple);
  free(objects);
  if (err != H_MSG_OK)
    return err;
  return HProcSetOutObjHandle(proc_handle, par, tuple);
}

Herror HProcSetOutObjKeys(Hproc_handle proc_handle, int par,
                          Hkey const* objects, INT4_8 count)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Hkey           tuple = NULL;
  Herror         err;

  if (p == NULL || p->ctx == NULL || count < 0)
    return H_MSG_FAIL;
  if (par <= 0 || par >= HPROC_MAX_OBJ_PAR)
    return H_MSG_FAIL;
  if (count > 0 && objects == NULL)
    return H_MSG_FAIL;

  /* One key is published as itself, not wrapped in a one element tuple: the
     object accessors (DBFetchObject) only accept a DBObject, so a wrapped image
     would make the next operator answer 4052.  Only two or more keys become a
     DBObjectTuple, which is also the shape the shipped engine gives back. */
  if (count == 1)
    return HProcSetOutObjHandle(proc_handle, par, objects[0]);
  /* DBStoreTuple copies the raw keys and takes over the references they carry
     (see DBStoreTuple_Locked), so nothing is released here -- the same contract
     HProcSetOutObjRegions relies on. */
  err = DBStoreTuple(proc_handle, objects, count, &tuple);
  if (err != H_MSG_OK)
    return err;
  return HProcSetOutObjHandle(proc_handle, par, tuple);
}

static HProcParam* HtsOutCtrlSlot(HProcContext* ctx, int par)
{
  HProcParam** arr = (HProcParam**)*(void**)(void*)((unsigned char*)ctx +
                                                    HPROC_CTX_OUT_CTRL_BASE);
  return arr != NULL ? arr[par] : NULL;
}

/* Both helpers hand the publication to the tuple domain, which allocates the
   element block with the header the halconc tuple layer frees (HtsOutBlockAlloc
   in tuple_op.c). Writing a bare malloc block here would make
   F_destroy_tuple free a pointer that never had that header. */
Herror HProcSetOutCtrlLongs(Hproc_handle proc_handle, int par,
                            INT4_8 const* values, int num)
{
  return HtsOutLongs(proc_handle, par, values, (INT4_8)num);
}

Herror HProcSetOutCtrlStrings(Hproc_handle proc_handle, int par,
                              char const* const* values, int num)
{
  return HtsOutStrings(proc_handle, par, values, (INT4_8)num);
}

/* Store one freshly built XLD payload as output object `par`.
 *
 * DBStoreXLD hands the payload out with counter == 1 (unlike regions, which
 * start at 0), DBStoreObject then takes the reference the object node owns,
 * and this local reference is dropped again -- so the node holds the only one
 * and DBDelXLD runs exactly when the object dies. */
Herror HProcSetOutObjXld(Hproc_handle proc_handle, int par, void* xld, int type,
                         DBFreeProc free_proc)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Hkey           xld_key = NULL;
  Hkey           obj_key = NULL;
  int            kind = 0;

  if (p == NULL || p->ctx == NULL || xld == NULL)
    return H_MSG_FAIL;
  if (par <= 0 || par >= HPROC_MAX_OBJ_PAR)
    return H_MSG_FAIL;
  if (DBStoreXLD(proc_handle, xld, type, NULL, 0, free_proc, &xld_key) !=
      H_MSG_OK)
    return H_MSG_FAIL;
  if (DBStoreObject(proc_handle, xld_key, NULL, 0, true, &obj_key) != H_MSG_OK)
  {
    DBDelXLD(proc_handle, xld_key);
    return H_MSG_FAIL;
  }
  DBDelXLD(proc_handle, xld_key);
  (void)kind;
  return HProcSetOutObjHandle(proc_handle, par, obj_key);
}

void* HProcInObjXld(Hproc_handle proc_handle, int par, INT4_8 index, int* type,
                    Hkey** uses, int32_t* num)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Hkey           obj = NULL;
  Hkey           iconic = NULL;
  Hkey*          images = NULL;
  int            num_images = 0;
  void*          payload = NULL;
  int            kind = 0;

  if (p == NULL || p->ctx == NULL)
    return NULL;
  if (par <= 0 || par >= HPROC_MAX_OBJ_PAR || index < 0)
    return NULL;
  if (DBObjectElement(proc_handle, HProcInObjHandle(p->ctx, par), index, &obj) !=
      H_MSG_OK)
    return NULL;
  if (DBFetchObject(proc_handle, obj, &iconic, &images, &num_images) != H_MSG_OK)
    return NULL;
  if (iconic == NULL)
    return NULL;
  /* The payload rides in the region slot of the object node; for anything but
     an XLD key DBFetchXLD answers HDB_ERR_WRONG_XLD and we report "not an
     XLD" instead of a region. */
  if (DBFetchXLD(proc_handle, iconic, &kind, &payload, uses, num) != H_MSG_OK)
    return NULL;
  if (type != NULL)
    *type = kind;
  return payload;
}

/* ------------------------------------------------------------------------- */
/* HLI entry points used by extension package supply code                    */
/* ------------------------------------------------------------------------- */

extern HLibExport int32_t HLINumInpObjPar(int32_t opid);
Hrlregion* HtsRegionAlloc(size_t num_max);

/* Append `key` to the object list of output parameter `par`, the accumulation
   CStoreOutpKeyPar (halconc @0x75e840 family) performs in the shipped runtime.
   HalconLite publishes one handle per parameter (HProcPublishOutObj), so a
   second object re-publishes the parameter as a DBObjectTuple that contains
   the previous element(s) plus the new key. DBObjectCount/DBObjectElement
   accept a plain object as well as a tuple, so no kind check is needed. */
HLibExport Herror HtsAppendOutObjKey(Hproc_handle proc_handle, int par, Hkey key)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  Hkey*          cells;
  void**         data;
  INT4_8*        defined;
  Hkey           existing = NULL;
  Hkey*          merged   = NULL;
  Hkey           tuple    = NULL;
  INT4_8         n        = 0;
  INT4_8         i;
  Herror         err;

  if (p == NULL || p->ctx == NULL || key == NULL)
    return H_MSG_FAIL;
  if (par <= 0 || par >= HPROC_MAX_OBJ_PAR)
    return H_MSG_FAIL;

  cells   = (Hkey*)(void*)((unsigned char*)p->ctx + HPROC_CTX_OUT_OBJ_CELL);
  data    = (void**)(void*)((unsigned char*)p->ctx + HPROC_CTX_OUT_OBJ_DATA);
  defined = (INT4_8*)(void*)((unsigned char*)p->ctx + HPROC_CTX_OUT_OBJ_DEF);

  if (defined[par] == 0 || cells[par] == NULL)
  {
    cells[par]   = key;
    data[par]    = (void*)&cells[par];
    defined[par] = 1;
    return H_MSG_OK;
  }

  existing = cells[par];
  err = DBObjectCount(proc_handle, existing, &n);
  if (err != H_MSG_OK)
    return err;
  merged = (Hkey*)malloc((size_t)(n + 1) * sizeof(Hkey));
  if (merged == NULL)
    return H_MSG_FAIL;
  for (i = 0; i < n; i++)
  {
    err = DBObjectElement(proc_handle, existing, i, &merged[i]);
    if (err != H_MSG_OK)
    {
      free(merged);
      return err;
    }
  }
  merged[n] = key;
  err = DBStoreTuple(proc_handle, merged, n + 1, &tuple);
  free(merged);
  if (err != H_MSG_OK)
    return err;
  cells[par]   = tuple;
  data[par]    = (void*)&cells[par];
  defined[par] = 1;
  return H_MSG_OK;
}

/* HNoInpObj @0x754700: true when any input object parameter of the current
   operator holds an empty object tuple (the input handle slot stays NULL). */
HLibExport Herror HNoInpObj(Hproc_handle proc_handle, bool* b)
{
  HProcInstance* p = (HProcInstance*)proc_handle;
  int32_t        n;
  int32_t        i;

  if (p == NULL || p->ctx == NULL || b == NULL)
    return H_MSG_FAIL;
  n = HLINumInpObjPar((int32_t)p->creator);
  for (i = 1; i <= n; i++)
  {
    if (HProcInObjHandle(p->ctx, i) == NULL)
    {
      *b = true;
      return H_MSG_OK;
    }
  }
  *b = false;
  return H_MSG_OK;
}

/* HPCopyObj @0x75e840: duplicate a database object and append the copy to the
   object list of output parameter `par_num`. */
HLibExport Herror HPCopyObj(Hproc_handle proc_handle, Hkey obj_key, int par_num,
                            Hkey* key)
{
  Hkey   copy = NULL;
  Herror err;

  if (key == NULL)
    return H_MSG_FAIL;
  *key = NULL;
  err = DBCopyObject(proc_handle, obj_key, &copy);
  if (err != H_MSG_OK)
    return err;
  err = HtsAppendOutObjKey(proc_handle, par_num, copy);
  if (err != H_MSG_OK)
    return err;
  *key = copy;
  return H_MSG_OK;
}

/* HPNewRegion @0x75eb80: store a copy of `region` and append a fresh object
   carrying it (no images) to the object list of output parameter 1. The copy
   keeps the caller's num_max sizing untouched, matching HPPutRL/HRLCopy. */
HLibExport Herror HPNewRegion(Hproc_handle proc_handle, Hrlregion* region)
{
  Hrlregion* copy   = NULL;
  Hkey       region_key = NULL;
  Hkey       obj_key = NULL;
  Herror     err;

  if (region == NULL)
    return H_MSG_FAIL;
  copy = HtsRegionAlloc((size_t)region->num > 0u ? (size_t)region->num : 1u);
  if (copy == NULL)
    return H_MSG_FAIL;
  copy->num        = region->num;
  copy->is_compl   = region->is_compl;
  copy->feature    = region->feature;
  memcpy(copy->rl, region->rl, (size_t)region->num * sizeof(Hrun));
  err = DBStoreRegion(proc_handle, copy, &region_key);
  if (err != H_MSG_OK)
  {
    free(copy);
    return err;
  }
  err = DBStoreObject(proc_handle, region_key, NULL, 0, true, &obj_key);
  if (err != H_MSG_OK)
    return err;
  return HtsAppendOutObjKey(proc_handle, 1, obj_key);
}
