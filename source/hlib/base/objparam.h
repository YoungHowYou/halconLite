/*****************************************************************************
 * objparam.h
 *****************************************************************************
 *
 * Project:     HalconLite
 * Description: Access to the object parameters of a call context.
 *
 * Object parameters are numbered from 1 (HALCON convention, matching the
 * `par` values halconc passes to HcStoreIO / HcGetObjectOutput), so index 0 of
 * every array below is unused.
 *
 *****************************************************************************/

#ifndef HALCONLITE_OBJPARAM_H
#define HALCONLITE_OBJPARAM_H

#include "Halcon.h"
#include "hlib/DBNew.h"

#include "hproc_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Resolved input object (DBFetchObject result) of parameter `par`. */
static __inline void* HProcInObjData(HProcContext* ctx, int par)
{
  return ((void**)(void*)((unsigned char*)ctx + HPROC_CTX_IN_OBJ_DATA))[par];
}

static __inline INT4_8 HProcInObjCount(HProcContext* ctx, int par)
{
  return ((INT4_8*)(void*)((unsigned char*)ctx + HPROC_CTX_IN_OBJ_COUNT))[par];
}

static __inline Hkey HProcInObjHandle(HProcContext* ctx, int par)
{
  return ((Hkey*)(void*)((unsigned char*)ctx + HPROC_CTX_IN_OBJ_SLOT))[par];
}

/* First image of an input object, or NULL when the object has none. */
HLibExport Himage* HProcInObjImage(Hproc_handle proc_handle, int par);

/* Region of an input object (the domain of an image object, or the region
   itself), or NULL when the object has none. */
Hrlregion* HProcInObjRegion(Hproc_handle proc_handle, int par);

/* Publish a freshly created region as output object `par`. */
Herror HProcSetOutObjRegion(Hproc_handle proc_handle, int par, Hrlregion* region);

/* Append `key` to the object list of output parameter `par` (the accumulation
   CStoreOutpKeyPar performs in the shipped runtime). Used by HPCrObj,
   HPCopyObj and HPNewRegion so repeated calls build an object tuple. */
HLibExport Herror HtsAppendOutObjKey(Hproc_handle proc_handle, int par, Hkey key);

/* Number of image channels of input object parameter `par` (0 when the object
   carries no image). */
int HProcInObjChannelCount(Hproc_handle proc_handle, int par);

/* Image of channel `ch` (0-based) of input object parameter `par`. */
Himage* HProcInObjImageChannel(Hproc_handle proc_handle, int par, int ch);

/* Store an object that shares the input region and selected image relation. */
Herror HProcStoreObjImageChannel(Hproc_handle proc_handle, int par, int ch,
                                 Hkey* out);

/* Store an object sharing every input image relation with a supplied domain. */
Herror HProcStoreObjImageDomain(Hproc_handle proc_handle, int par,
                                Hkey region_id, Hkey* out);

/* Publish a freshly created image (with its domain region) as output object
   `par`. Ownership of both pointers moves into the database. */
HLibExport Herror HProcSetOutObjImage(Hproc_handle proc_handle, int par, Himage* image,
                           Hrlregion* domain);

/* Publish `num` freshly created channel images with their shared domain as one
   multichannel output object parameter. */
Herror HProcSetOutObjImageChannels(Hproc_handle proc_handle, int par,
                                   Himage* const* images, int num,
                                   Hrlregion* domain);

/* Store one single channel image (with its domain region) into the database
   and hand back the object key.  Nothing is published to a parameter yet, so a
   caller that builds an object tuple can collect keys first and publish them
   all at once with HProcSetOutObjKeys.  Ownership of `image` and `domain`
   moves into the database on success. */
HLibExport Herror HProcStoreObjImage(Hproc_handle proc_handle, Himage* image,
                          Hrlregion* domain, Hkey* out);

/* The same for `num` channel images sharing one domain region. */
Herror HProcStoreObjImageChannels(Hproc_handle proc_handle,
                                  Himage* const* images, int num,
                                  Hrlregion* domain, Hkey* out);

/* Publish `count` already stored object keys as ONE output object parameter.
   With one key the caller sees a single object, with several an object tuple
   (the shape read_image answers for a tuple of file names).  Every key is
   released here, so the caller must not use them afterwards. */
Herror HProcSetOutObjKeys(Hproc_handle proc_handle, int par,
                          Hkey const* objects, INT4_8 count);

/* Publish an object that already lives in the database (get_dict_object and
   get_message_obj hand out entries that are stored as handles). Nothing is
   created; the caller is responsible for having taken its own reference. */
Herror HProcSetOutObjHandle(Hproc_handle proc_handle, int par, Hkey obj_key);

/* Publish `count` freshly created regions as ONE output object parameter.
 *
 * This is what the shipped CStoreOutpKeyPar (halconc @0x18075e840) accumulates
 * into: connection and select_shape walk their components and store one object
 * per component. With one component the caller sees a single object; with
 * several it sees an object tuple, which count_obj reports as `count`.
 *
 * Ownership of every region pointer moves into the database on success. On
 * failure nothing is stored and the caller keeps them. */
Herror HProcSetOutObjRegions(Hproc_handle proc_handle, int par,
                             Hrlregion** regions, INT4_8 count);

/* Publish a freshly created XLD as output object `par`.
 *
 * The shipped runtime keeps an XLD key in the region slot of the object node
 * (that is why count_obj / select_obj accept gen_*_xld results), so the
 * payload is stored through DBStoreXLD and then wrapped by DBStoreObject.
 * Ownership of `xld` moves into the database on success; `type` is one of the
 * XLD_*_ID constants of HConst.h and `free_proc` is the destructor DBDelXLD
 * runs when the last reference goes away. */
Herror HProcSetOutObjXld(Hproc_handle proc_handle, int par, void* xld, int type,
                         DBFreeProc free_proc);

/* Payload of component `index` of input object parameter `par`, when that
 * component holds an XLD.  *type receives the XLD kind (XLD_CONTOUR_ID ...),
 * *uses / *num the XLDs the payload refers to (NULL / 0 for the generators).
 * Returns NULL when the component is missing or is not an XLD, so a caller
 * can answer the type error the shipped runtime answers. */
void* HProcInObjXld(Hproc_handle proc_handle, int par, INT4_8 index, int* type,
                    Hkey** uses, int32_t* num);

/* Number of components of input object parameter `par` (1 for a single object,
   0 for an empty object, 0 when the parameter is absent). Distinct from the
   local slot accessor HProcInObjCount(ctx, par), which only reads the count the
   binding layer stored for the resolved object data. */
INT4_8 HProcInObjComponentCount(Hproc_handle proc_handle, int par);

/* Validate an input object parameter the way DBObjectCount does, so a caller
   can tell an empty object (0 components, H_MSG_OK) from a cleared handle
   (#4051). Measured: area_center on a clear_obj'd object answers 4051 while
   area_center on gen_empty_obj answers three empty tuples. */
Herror HProcInObjValidate(Hproc_handle proc_handle, int par);

/* Region of component `index` (0-based) of input object parameter `par`. */
Hrlregion* HProcInObjRegionAt(Hproc_handle proc_handle, int par, INT4_8 index);

/* Write num longs (or num strings) into output control parameter `par`.
 * The element block is allocated here and tagged with HPROC_PARAM_FLAG_HTS_BLOCK
 * so CLIStoreOCT releases it once halconc has read the values; the two DLLs of
 * HalconLite have separate CRT heaps, so an untagged block could not be freed
 * on the other side. */
Herror HProcSetOutCtrlLongs(Hproc_handle proc_handle, int par,
                            INT4_8 const* values, int num);
Herror HProcSetOutCtrlStrings(Hproc_handle proc_handle, int par,
                              char const* const* values, int num);

#ifdef __cplusplus
}
#endif

#endif /* HALCONLITE_OBJPARAM_H */