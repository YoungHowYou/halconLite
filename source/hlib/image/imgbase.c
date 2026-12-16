/*****************************************************************************
 * imgbase.c -- image and region primitives (halcon.dll image domain)
 *****************************************************************************
 *
 * Allocation follows the published layouts:
 *
 *   HRLSize(N)    = N * sizeof(Hrun) + sizeof(Hrlregion)     include/HMacro.h
 *   HRLReset(RL)  = rl points right behind the rl member itself
 *
 * so a region and its run array are one allocation, exactly like the shipped
 * runtime does it (DBStoreRegion takes the pointer over unchanged).
 *
 *****************************************************************************/

#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#  include <windows.h>
#endif

#include "imgbase.h"
#include "objparam.h"
#include "tuple_op.h"

#define HTS_CANVAS_DEFAULT 512

static long g_canvas_w = HTS_CANVAS_DEFAULT;
static long g_canvas_h = HTS_CANVAS_DEFAULT;

void HtsCanvasSize(int* width, int* height)
{
  if (width != NULL)
    *width = (int)g_canvas_w;
  if (height != NULL)
    *height = (int)g_canvas_h;
}

void HtsCanvasGrow(int width, int height)
{
  /* the canvas only grows; a plain max is enough because the writers are image
     creation calls, and a lost race still leaves a value one of them wrote */
  if ((long)width > g_canvas_w)
    g_canvas_w = (long)width;
  if ((long)height > g_canvas_h)
    g_canvas_h = (long)height;
}

Hrlregion* HtsRegionAlloc(size_t num_max)
{
  Hrlregion* region = (Hrlregion*)malloc(HRLSize(num_max));

  if (region == NULL)
    return NULL;
  /* Only the header needs zeroing: the feature cache, complement flag and
     the rl pointer.  The run array is written from rl[0] upward before any
     read, so clearing it (up to 11 MB for a worst case HRLNumMaxImage
     block) was pure cost -- threshold paid it on every call. */
  memset(region, 0, sizeof(*region));
  region->rl = (Hrun*)((uint8_t*)(void*)&region->rl + sizeof(region->rl));
  region->num_max = (HITEMCNT)num_max;
  HRLReset(region);
  /* HRLReset clears the feature cache and the complement flag; num_max has to
     be restored because the macro zeroes nothing else. */
  region->num_max = (HITEMCNT)num_max;
  return region;
}

Herror HtsRegionAddRun(Hrlregion* region, int l, int cb, int ce)
{
  int w = (int)g_canvas_w;
  int h = (int)g_canvas_h;

  if (region == NULL)
    return H_MSG_FAIL;
  /* clip to the canvas: the shipped region builders all do (HRLClipImsize) */
  if (l < 0 || l >= h)
    return H_MSG_OK; /* entirely outside, nothing to add */
  if (cb < 0)
    cb = 0;
  if (ce >= w)
    ce = w - 1;
  if (cb > ce)
    return H_MSG_OK;
  if (region->num >= region->num_max)
    return H_MSG_FAIL; /* callers size the region up front with HRLNumMaxImage */

  region->rl[region->num].l  = (HIMGCOOR)l;
  region->rl[region->num].cb = (HIMGCOOR)cb;
  region->rl[region->num].ce = (HIMGCOOR)ce;
  region->num++;
  return H_MSG_OK;
}

size_t HtsImagePixelSize(int kind)
{
  switch (kind)
  {
    case BYTE_IMAGE:   return 1;
    case INT1_IMAGE:   return 1;
    case DIR_IMAGE:    return 1;
    case CYCLIC_IMAGE: return 1;
    case INT4_IMAGE:   return sizeof(int32_t);
    case FLOAT_IMAGE:  return sizeof(float);
    case INT2_IMAGE:   return sizeof(int16_t);
    case UINT2_IMAGE:  return sizeof(uint16_t);
    case INT8_IMAGE:   return sizeof(int64_t);
    default:           return 0;
  }
}

Himage* HtsImageAlloc(int kind, int width, int height)
{
  Himage* image;
  size_t  pixels;
  size_t  bytes;

  if (width <= 0 || height <= 0)
    return NULL;
  bytes = HtsImagePixelSize(kind);
  if (bytes == 0)
    return NULL;

  pixels = (size_t)width * (size_t)height;
  image = (Himage*)calloc(1, sizeof(Himage));
  if (image == NULL)
    return NULL;
  image->pixel.b = (uint8_t*)calloc(pixels, bytes);
  if (image->pixel.b == NULL)
  {
    free(image);
    return NULL;
  }
  image->kind   = kind;
  image->width  = (HIMGDIM)width;
  image->height = (HIMGDIM)height;
  image->free   = true;
  /* every image widens the region canvas (see HtsCanvasSize) */
  HtsCanvasGrow(width, height);
  return image;
}

void HtsImageFree(Himage* image)
{
  if (image == NULL)
    return;
  if (image->free && image->pixel.b != NULL)
  {
    if (image->free_proc != NULL)
      image->free_proc(image->pixel.b);
    else
      free(image->pixel.b);
  }
  free(image);
}

Herror HFreeImage(Hproc_handle proc_handle, Himage* image)
{
  (void)proc_handle;
  if (image == NULL)
    return H_MSG_FAIL;
  if (image->free && image->pixel.b != NULL)
  {
    if (image->free_proc != NULL)
      image->free_proc(image->pixel.b);
    else
      free(image->pixel.b);
    image->pixel.b = NULL;
  }
  return H_MSG_OK;
}

double HtsImageGetPixel(Himage const* image, int row, int col)
{
  size_t idx = (size_t)row * (size_t)image->width + (size_t)col;

  switch (image->kind)
  {
    case BYTE_IMAGE:   return (double)image->pixel.b[idx];
    case CYCLIC_IMAGE: return (double)image->pixel.z[idx];
    case DIR_IMAGE:    return (double)image->pixel.d[idx];
    case INT1_IMAGE:   return (double)image->pixel.i[idx];
    case INT4_IMAGE:   return (double)image->pixel.l[idx];
    case INT8_IMAGE:   return (double)image->pixel.i8[idx];
    case FLOAT_IMAGE:  return (double)image->pixel.f[idx];
    case INT2_IMAGE:   return (double)image->pixel.s.p[idx];
    case UINT2_IMAGE:  return (double)image->pixel.u.p[idx];
    default:           return 0.0;
  }
}

void HtsImageSetPixel(Himage* image, int row, int col, double value)
{
  size_t idx = (size_t)row * (size_t)image->width + (size_t)col;

  switch (image->kind)
  {
    case BYTE_IMAGE:   image->pixel.b[idx] = (uint8_t)value; break;
    case CYCLIC_IMAGE: image->pixel.z[idx] = (uint8_t)value; break;
    case DIR_IMAGE:    image->pixel.d[idx] = (uint8_t)value; break;
    case INT1_IMAGE:   image->pixel.i[idx] = (int8_t)value; break;
    case INT4_IMAGE:   image->pixel.l[idx] = (int32_t)value; break;
    case INT8_IMAGE:   image->pixel.i8[idx] = (int64_t)value; break;
    case FLOAT_IMAGE:  image->pixel.f[idx] = (float)value; break;
    case INT2_IMAGE:   image->pixel.s.p[idx] = (int16_t)value; break;
    case UINT2_IMAGE:  image->pixel.u.p[idx] = (uint16_t)value; break;
    default: break;
  }
}

/* The pixel range of an image kind, so a result can be clamped the way the
   shipped runtime clamps it. */
void HtsKindRange(int kind, double* lo, double* hi)
{
  switch (kind)
  {
    case BYTE_IMAGE:  *lo = 0.0;    *hi = 255.0;   break;
    case INT1_IMAGE:  *lo = -128.0; *hi = 127.0;   break;
    case UINT2_IMAGE: *lo = 0.0;    *hi = 65535.0; break;
    case INT2_IMAGE:  *lo = -32768.0; *hi = 32767.0; break;
    case INT4_IMAGE:  *lo = -2147483648.0; *hi = 2147483647.0; break;
    default:          *lo = -1e300; *hi = 1e300;   break;
  }
}

/* Copy the domain of an input image so an output object can carry it. */
Hrlregion* HtsDomainCopy(Hrlregion const* domain)
{
  Hrlregion* out;
  INT4_8     i;

  if (domain == NULL)
    return NULL;
  out = HtsRegionAlloc((size_t)domain->num > 0u ? (size_t)domain->num : 1u);
  if (out == NULL)
    return NULL;
  for (i = 0; i < (INT4_8)domain->num; i++)
    if (HtsRegionAddRun(out, domain->rl[i].l, domain->rl[i].cb,
                        domain->rl[i].ce) != H_MSG_OK)
    {
      free(out);
      return NULL;
    }
  return out;
}

/* HALCON image type names, from the documented gen_image_const / get_image_type
   vocabulary. */
static struct
{
  char const* name;
  int         kind;
} const g_image_kinds[] = {
    {"byte", BYTE_IMAGE},      {"int1", INT1_IMAGE},
    {"int2", INT2_IMAGE},      {"uint2", UINT2_IMAGE},
    {"int4", INT4_IMAGE},      {"int8", INT8_IMAGE},
    {"real", FLOAT_IMAGE},     {"direction", DIR_IMAGE},
    {"cyclic", CYCLIC_IMAGE},  {"complex", COMPLEX_IMAGE},
};

char const* HtsImageKindName(int kind)
{
  size_t i;

  for (i = 0; i < sizeof(g_image_kinds) / sizeof(g_image_kinds[0]); i++)
    if (g_image_kinds[i].kind == kind)
      return g_image_kinds[i].name;
  return "";
}

int HtsImageKindFromName(char const* name)
{
  size_t i;

  if (name == NULL)
    return 0;
  for (i = 0; i < sizeof(g_image_kinds) / sizeof(g_image_kinds[0]); i++)
    if (_stricmp(g_image_kinds[i].name, name) == 0)
      return g_image_kinds[i].kind;
  return 0;
}

/* fopen for a name that arrives in the HALCON string encoding.
 *
 * read_image / write_image hand the name through as HALCON text (UTF-8 unless
 * HALCON_ENCODING selects the locale), but MSVC's fopen reads the bytes in the
 * ANSI code page, so a data folder under a non-ASCII path (中文目录) could not
 * be opened at all -- the console ELTiming tool hit exactly that when the whole
 * deploy folder was copied to ".../新电脑测试/ELTiming".  Transcode to UTF-16 the
 * way HAccess / HStat do and open it wide; keep the plain fopen as the fallback
 * for callers that still pass ANSI bytes. */
FILE* HtsFopenHlib(Hproc_handle proc_handle, char const* path, char const* mode)
{
#ifdef _WIN32
  wchar_t* wide = NULL;
  bool     allocated = false;
  FILE*    f = NULL;

  if (path != NULL && mode != NULL &&
      HTranscodeHlibToSystemLongPath(proc_handle, 1, &wide, path, NULL,
                                     &allocated) == H_MSG_OK &&
      wide != NULL)
  {
    wchar_t wmode[8];
    int     n = MultiByteToWideChar(CP_ACP, 0, mode, -1, wmode, 8);

    if (n > 0)
      f = _wfopen(wide, wmode);
    if (allocated)
      HXFreeGeneral(proc_handle, wide);
    if (f != NULL)
      return f;
  }
#endif
  return fopen(path, mode);
}

/* First channel image of object `index` (0-based) of input object parameter
   `par`.
 *
 * The per object access operators (get_image_size, get_image_type) walk the
 * object tuple and answer one value per object, so they need the image of a
 * given element, not of the first one.  An object that carries no image -- a
 * region inside the tuple -- answers #9003 "Undefined gray values", which is
 * what the shipped runtime reports for concat_obj (image, region). */
#define HTS_ERR_UNDEFINED_GRAY 9003

/* Channel images of object `index` (0-based) of input object parameter `par`.
   The DB node's own image array is handed back borrowed in `images` together
   with its length in `num`; `num = 0` means the object carries no image at all
   (a region or an XLD). */
static Herror HtsObjChannelImages(Hproc_handle proc_handle, int par,
                                 INT4_8 index, Hkey** images, int* num)
{
  Hkey  obj = NULL;
  Hkey  region_id = NULL;
  Hkey* found = NULL;
  int   count = 0;

  if (images == NULL || num == NULL)
    return H_MSG_FAIL;
  *images = NULL;
  *num = 0;
  if (par <= 0 || index < 0)
    return H_MSG_FAIL;
  if (HPGetObj(proc_handle, par, index + 1, &obj) != H_MSG_OK || obj == NULL)
    return H_MSG_FAIL;
  if (DBFetchObject(proc_handle, obj, &region_id, &found, &count) != H_MSG_OK)
    return H_MSG_FAIL;
  *images = found;
  *num = (found != NULL) ? count : 0;
  return H_MSG_OK;
}

Herror HtsObjFirstImage(Hproc_handle proc_handle, int par, INT4_8 index,
                        Himage** image)
{
  Hkey*  images = NULL;
  int    num = 0;
  Herror err;

  if (image == NULL)
    return H_MSG_FAIL;
  *image = NULL;
  err = HtsObjChannelImages(proc_handle, par, index, &images, &num);
  if (err != H_MSG_OK)
    return err;
  if (num <= 0)
    return HTS_ERR_UNDEFINED_GRAY;
  *image = &((DBImage*)images[0])->image;
  return H_MSG_OK;
}

int HtsObjChannelCount(Hproc_handle proc_handle, int par, INT4_8 index)
{
  Hkey*  images = NULL;
  int    num = 0;
  Herror err = HtsObjChannelImages(proc_handle, par, index, &images, &num);

  return (err == H_MSG_OK) ? num : 0;
}

Himage* HtsObjChannelImage(Hproc_handle proc_handle, int par, INT4_8 index,
                           int ch)
{
  Hkey*  images = NULL;
  int    num = 0;
  Herror err;

  if (ch < 0)
    return NULL;
  err = HtsObjChannelImages(proc_handle, par, index, &images, &num);
  if (err != H_MSG_OK || ch >= num)
    return NULL;
  return &((DBImage*)images[ch])->image;
}

/* get_image_pointer1 (opid 625) -------------------------------------------- */

/* Answers one pixel buffer address, type name and size per object.
 *
 * Measured with bin/hrun.exe: gen_image_const (8, 6) answers Pointer <address>,
 * Type 'byte', Width 8, Height 6; a two object tuple answers four tuples of
 * length two (docs/HDEVELOP-HLI-CONTRACT.md §145.6).  HDevelop calls this while
 * it creates its image window, and answering 9055 made the IDE report
 * "creating the image window failed".
 *
 * A multi channel object answers an interleaved ARGB buffer together with the
 * line size width*4: HDevelop wraps the answer into QImage (Format_ARGB32) and
 * takes the WIDTH entry divided by four as the pixel width (hdevelop.exe 24.11,
 * 0x1403fde75 does the /4 and 0x1403fde8f passes format 5 = ARGB32).  Answering
 * the first plane with the pixel width makes the front end read gray bytes as
 * ARGB, which shows up as diagonal colour noise instead of the picture.  Single
 * channel objects keep the plain plane pointer.  Note the deviation from the
 * shipped runtime this implies: bin/hrun.exe answers Width 737 (the pixel width)
 * and the first plane for a 737x482 three channel image, while we answer 2948
 * and the packed buffer, because the IDE is the only consumer that needs it.
 *
 * Every ARGB buffer of one answer lives in one static block, so the pointers of
 * a multi object answer stay valid until the next call (the IDE re-calls this on
 * every redraw of its own, panning and zooming do not re-run the script). */
static Herror HtsGetImagePointer1(Hproc_handle ph)
{
  static uint8_t* argb = NULL;
  static size_t   argb_cap = 0;

  INT4_8   count = 0;
  INT4_8*  pointers = NULL;
  INT4_8*  widths = NULL;
  INT4_8*  heights = NULL;
  char const** types = NULL;
  size_t   need = 0;
  INT4_8   i;
  Herror   err = H_MSG_OK;

  HCkP(HPGetObjNum(ph, 1, &count));
  if (count == 0)
  {
    HtsOutLongs(ph, 0, NULL, 0);
    HtsOutStrings(ph, 1, NULL, 0);
    HtsOutLongs(ph, 2, NULL, 0);
    HtsOutLongs(ph, 3, NULL, 0);
    return H_MSG_OK;
  }
  pointers = (INT4_8*)calloc((size_t)count, sizeof(*pointers));
  widths   = (INT4_8*)calloc((size_t)count, sizeof(*widths));
  heights  = (INT4_8*)calloc((size_t)count, sizeof(*heights));
  types    = (char const**)calloc((size_t)count, sizeof(*types));
  if (pointers == NULL || widths == NULL || heights == NULL || types == NULL)
    err = H_MSG_FAIL;

  /* every object that needs a packed ARGB buffer contributes npix*4 bytes */
  for (i = 0; err == H_MSG_OK && i < count; i++)
  {
    Himage* image = NULL;

    err = HtsObjFirstImage(ph, 1, i, &image);
    if (err != H_MSG_OK)
      break;
    if (HtsObjChannelCount(ph, 1, i) > 1)
      need += (size_t)image->width * (size_t)image->height * 4u;
  }
  if (err == H_MSG_OK && need > argb_cap)
  {
    uint8_t* nb = (uint8_t*)realloc(argb, need);

    if (nb == NULL)
      err = H_MSG_FAIL;
    else
    {
      argb = nb;
      argb_cap = need;
    }
  }

  {
    size_t offset = 0;

    for (i = 0; err == H_MSG_OK && i < count; i++)
    {
      Himage* image = NULL;
      int     nch;

      err = HtsObjFirstImage(ph, 1, i, &image);
      if (err != H_MSG_OK)
        break;
      pointers[i] = (INT4_8)(uintptr_t)image->pixel.b;
      types[i]    = HtsImageKindName(image->kind);
      widths[i]   = (INT4_8)image->width;
      heights[i]  = (INT4_8)image->height;

      nch = HtsObjChannelCount(ph, 1, i);
      if (nch > 1 && nch <= 4)
      {
        Himage* ch[4];
        int     k;
        bool    ok = true;

        for (k = 0; k < nch; k++)
        {
          ch[k] = HtsObjChannelImage(ph, 1, i, k);
          if (ch[k] == NULL || ch[k]->kind != image->kind ||
              ch[k]->width != image->width || ch[k]->height != image->height)
            ok = false;
        }
        if (ok)
        {
          size_t     npix = (size_t)image->width * (size_t)image->height;
          uint32_t*  out = (uint32_t*)(void*)(argb + offset);
          uint8_t const* pr = ch[0]->pixel.b;
          uint8_t const* pg = (nch > 1) ? ch[1]->pixel.b : pr;
          uint8_t const* pb = (nch > 2) ? ch[2]->pixel.b : pr;
          size_t     p;

          /* one packed 32 bit store per pixel: a plain byte loop cost 130 ms
             for a 4096x3072 colour image */
          for (p = 0; p < npix; p++)
            out[p] = 0xff000000u | ((uint32_t)pr[p] << 16) |
                     ((uint32_t)pg[p] << 8) | (uint32_t)pb[p];
          pointers[i] = (INT4_8)(uintptr_t)out;
          widths[i]   = (INT4_8)image->width * 4;
          offset += npix * 4u;
        }
      }
    }
  }

  if (err == H_MSG_OK)
  {
    HtsOutLongs(ph, 0, pointers, count);
    HtsOutStrings(ph, 1, types, count);
    HtsOutLongs(ph, 2, widths, count);
    HtsOutLongs(ph, 3, heights, count);
  }
  free(pointers);
  free(widths);
  free(heights);
  free(types);
  return err;
}

void HtsOpGetImagePointer1(Hproc_handle ph) { HProcFail(ph, HtsGetImagePointer1(ph)); }

/* get_image_pointer3(ImageRGB : : : PointerRed, PointerGreen, PointerBlue,
 *                    Type, Width, Height)
 *
 * Recovered from CSIPGetRGBImagePointer (va 0x182285300, source
 * ../../source/hlib/image/CIPImaAcc.c around line 0x6a6).  The body takes
 * components 1, 2 and 3 and answers their data pointers, so:
 *
 *   - fewer than three components          -> 9003 Undefined gray values
 *     (measured: a single channel image is rejected exactly that way)
 *   - the three components differ in kind  -> 9001 Image has wrong type
 *   - the three components differ in size  -> 3117 Images with different size
 *
 * Measured with bin/hrun.exe on brycecanyon1.png: PointerRed equals what
 * get_image_pointer1 answers, the three pointers are distinct, Type is "byte"
 * and Width/Height are the pixel dimensions.
 *
 * Like get_image_pointer1 this answers one entry per object: two three channel
 * objects answer PointerRed/PointerGreen/PointerBlue, Type, Width and Height
 * tuples of length two (measured, concat_obj of two compose3 results). */
void HtsOpGetImagePointer3(Hproc_handle proc_handle)
{
  INT4_8       count;
  INT4_8*      red = NULL;
  INT4_8*      green = NULL;
  INT4_8*      blue = NULL;
  INT4_8*      width = NULL;
  INT4_8*      height = NULL;
  char const** type = NULL;
  INT4_8       i;
  Herror       err = H_MSG_OK;

  count = HProcInObjComponentCount(proc_handle, 1);
  if (count <= 0)
    return;
  red    = (INT4_8*)calloc((size_t)count, sizeof(*red));
  green  = (INT4_8*)calloc((size_t)count, sizeof(*green));
  blue   = (INT4_8*)calloc((size_t)count, sizeof(*blue));
  width  = (INT4_8*)calloc((size_t)count, sizeof(*width));
  height = (INT4_8*)calloc((size_t)count, sizeof(*height));
  type   = (char const**)calloc((size_t)count, sizeof(*type));
  if (red == NULL || green == NULL || blue == NULL || width == NULL ||
      height == NULL || type == NULL)
    err = H_MSG_FAIL;

  for (i = 0; err == H_MSG_OK && i < count; i++)
  {
    Himage* ch[3];
    int     k;

    for (k = 0; k < 3; k++)
      ch[k] = HtsObjChannelImage(proc_handle, 1, i, k);
    if (ch[0] == NULL || ch[1] == NULL || ch[2] == NULL)
    {
      err = H_ERR_UNDI;
      break;
    }
    if (ch[0]->kind != ch[1]->kind || ch[1]->kind != ch[2]->kind)
    {
      err = H_ERR_WIT;
      break;
    }
    if (ch[0]->width != ch[1]->width || ch[0]->width != ch[2]->width ||
        ch[0]->height != ch[1]->height || ch[0]->height != ch[2]->height)
    {
      err = H_ERR_IWDS;
      break;
    }
    red[i]    = (INT4_8)(uintptr_t)ch[0]->pixel.b;
    green[i]  = (INT4_8)(uintptr_t)ch[1]->pixel.b;
    blue[i]   = (INT4_8)(uintptr_t)ch[2]->pixel.b;
    type[i]   = HtsImageKindName(ch[0]->kind);
    width[i]  = (INT4_8)ch[0]->width;
    height[i] = (INT4_8)ch[0]->height;
  }

  if (err == H_MSG_OK)
  {
    HtsOutLongs(proc_handle, 0, red, count);
    HtsOutLongs(proc_handle, 1, green, count);
    HtsOutLongs(proc_handle, 2, blue, count);
    HtsOutStrings(proc_handle, 3, type, count);
    HtsOutLongs(proc_handle, 4, width, count);
    HtsOutLongs(proc_handle, 5, height, count);
  }
  else
    HProcFail(proc_handle, err);
  free(red);
  free(green);
  free(blue);
  free(width);
  free(height);
  free(type);
}
