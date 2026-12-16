/*****************************************************************************
 * imgbase.h
 *****************************************************************************
 *
 * Project:     HalconLite
 * Description: Image and region primitives shared by the image domain.
 *
 * The layouts come straight from include/IPType.h (published, not recovered):
 *
 *   Himage     0x40 bytes, pixel@0x08, width@0x20, height@0x24
 *   Hrlregion  0x120 bytes + num_max * sizeof(Hrun), rl@0x118
 *   Hrun       6 bytes: l, cb, ce
 *
 * HRLReset / HRLSize from include/HMacro.h describe how the run array is laid
 * out directly behind the rl member, so a region is a single allocation.
 *
 *****************************************************************************/

#ifndef HALCONLITE_IMGBASE_H
#define HALCONLITE_IMGBASE_H

#include "Halcon.h"
#include "hlib/DBNew.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The region canvas.
 *
 * A region lives inside an image sized rectangle and every coordinate outside
 * it is dropped, not wrapped: gen_rectangle1 (0,0,512,512) answers 512x512,
 * gen_rectangle1 (600,600,600,600) answers an empty region and a dilation that
 * runs off the right edge is cut there.  Recovered from the shipped
 * HRLClipImsize @0x2c37b00, which reads the two global variables 0x27 and 0x26
 * (image height and width) and intersects the region with the rectangle
 * (0,0)..(height-1, width-1).
 *
 * The canvas starts at 512x512 and only ever grows, to the largest width and
 * the largest height of any image created so far -- measured: after
 * gen_image_const(100, 700) a rectangle (0,0,600,600) is 601x512 (the width is
 * still 512), and after a second image 900x40 it is 601x601. */
void   HtsCanvasSize(int* width, int* height);
void   HtsCanvasGrow(int width, int height);

/* Allocate a region able to hold num_max runs; the run cursor is reset. */
HLibExport Hrlregion* HtsRegionAlloc(size_t num_max);

/* Append one horizontal run (row l, columns cb..ce inclusive). */
HLibExport Herror HtsRegionAddRun(Hrlregion* region, int l, int cb, int ce);

/* Allocate and fill a single channel image of the given pixel kind. */
HLibExport Himage* HtsImageAlloc(int kind, int width, int height);

/* Release an image allocated by HtsImageAlloc (honours image.free). */
HLibExport void HtsImageFree(Himage* image);

/* Number of bytes per pixel for a HALCON image kind, 0 when unsupported. */
size_t HtsImagePixelSize(int kind);

/* Map a HALCON image type name ("byte", "int4", "real", ...) to its kind, or 0.
   The names are the ones HALCON documents for gen_image_const and prints again
   from get_image_type. */
int HtsImageKindFromName(char const* name);

/* HALCON type name of an image kind ("byte", "uint2", ...), or "" when the kind
   is not one HtsImageKindFromName knows. get_image_type answers this string. */
char const* HtsImageKindName(int kind);

/* The pixel range of an image kind, so a result can be clamped the way the
   shipped runtime clamps it. Kinds without a documented range answer a very
   wide interval. */
void HtsKindRange(int kind, double* lo, double* hi);

/* Intersection of two run regions (shared by compare_obj). */
Hrlregion* HtsRegionIntersect(Hrlregion const* a, Hrlregion const* b);

/* Copy the domain of an input image so an output object can carry it. */
Hrlregion* HtsDomainCopy(Hrlregion const* domain);

/* Access one pixel as a double, honouring the image kind. */
double HtsImageGetPixel(Himage const* image, int row, int col);

void HtsOpGetImagePointer1(Hproc_handle proc_handle);
void HtsOpGetImagePointer3(Hproc_handle proc_handle);

/* Decode one image file into a freshly stored object key. The name may omit the
   extension and is then looked up through the image directories, exactly like
   read_image. Shared with the 'File' frame grabber backend. */
Herror HtsDecodeImageFile(Hproc_handle proc_handle, char const* name,
                          Hkey* out);

/* Shared histogram-threshold machinery (implemented in imgops.c): the
   official quantized-gaussian mirror-reflection smoothing rounded to int,
   the valley/boundary extraction ([0, midpoints..., n-1]), the 256-bin
   histogram fill, and one region built from a gray value range. */
void HtsSmoothHisto(const double* histo, int n, double sigma, int* out);
int  HtsHistoMinima(const int* sh, int nbins, int* bnd);
void HtsFillHisto256(Himage const* img, double* histo);
Hrlregion* HtsRegionFromGrayRange(Himage const* img, int g0, int g1);

/* Write one pixel (the value is converted to the pixel kind first). */
void HtsImageSetPixel(Himage* image, int row, int col, double value);

/* fopen for a HALCON-encoded (UTF-8 by default) file name: transcoded to UTF-16
   and opened wide on Windows, so non-ASCII paths work. */
FILE* HtsFopenHlib(Hproc_handle proc_handle, char const* path, char const* mode);

/* First channel image of object `index` (0-based) of input object parameter
   `par`; #9003 when that object carries no image. */
Herror HtsObjFirstImage(Hproc_handle proc_handle, int par, INT4_8 index,
                        Himage** image);

/* Number of channel images of that object (0 for a region / XLD object). */
int HtsObjChannelCount(Hproc_handle proc_handle, int par, INT4_8 index);

/* Channel image `ch` of that object, borrowed from the database. */
Himage* HtsObjChannelImage(Hproc_handle proc_handle, int par, INT4_8 index,
                           int ch);

#ifdef __cplusplus
}
#endif

#endif /* HALCONLITE_IMGBASE_H */