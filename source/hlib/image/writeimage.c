/*****************************************************************************
 * writeimage.c -- write_image(Image : : Format, FillColor, FileName : )
 *****************************************************************************
 *
 * Project:     HalconLite
 * Description: Save an image object to a file so a script run through hrun can
 *              actually be looked at.  The window layer of this tree keeps an
 *              RGB buffer and never creates an HWND (graphics/window.c), so
 *              dump_window_image is the only way a drawing reaches an image
 *              object -- and without this operator there was no way to get it
 *              out again.
 *
 * Supported: 'bmp' (uncompressed 24 bit, written here), 'png' (libpng when
 * the tree was configured with it) and 'tiff' (libtiff, byte/uint2/real --
 * the shipped runtime writes real images as uncompressed 32 bit IEEE float
 * strips, measured on the distortion magnitude dump: bits 32, sampleformat
 * 3, compression 1, photometric minisblack).  A colour image is the three
 * components HALCON uses (R, G, B); a single component is written as gray.
 *
 * BYTE pixels are produced for bmp/png, which is what read_image and
 * dump_window_image hand out; anything else answers 5217, the code the
 * shipped runtime describes as "Wrong type for pixel (e.g. byte)".  TIFF
 * additionally accepts uint2 and real.
 *
 *****************************************************************************/

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"
#include "hlib/DBNew.h"

#include "objparam.h"
#include "imgbase.h"
#include "tuple_op.h"

#if defined(HALCONLITE_HAVE_PNG)
#include <png.h>
#endif
#if defined(HALCONLITE_HAVE_TIFF)
#include <tiffio.h>
#endif

#define HTS_ERR_WRITE_DATA   5212 /* Error while writing to file          */
#define HTS_ERR_OPEN_FILE    5215 /* Error while opening the file         */
#define HTS_ERR_PIXEL_TYPE   5217 /* Wrong type for pixel (e.g. byte)     */
#define HTS_ERR_GRAPHIC_FMT  5235 /* Wrong graphic format                 */

static void HtsPutU16(unsigned char* p, unsigned v)
{
  p[0] = (unsigned char)(v & 0xffu);
  p[1] = (unsigned char)((v >> 8) & 0xffu);
}

static void HtsPutU32(unsigned char* p, unsigned long v)
{
  p[0] = (unsigned char)(v & 0xffu);
  p[1] = (unsigned char)((v >> 8) & 0xffu);
  p[2] = (unsigned char)((v >> 16) & 0xffu);
  p[3] = (unsigned char)((v >> 24) & 0xffu);
}

/* 24 bit uncompressed BMP, rows bottom up and padded to four bytes. */
static bool HtsWriteBmp(FILE* f, unsigned char const* r, unsigned char const* g,
                        unsigned char const* b, INT4_8 width, INT4_8 height)
{
  unsigned char  hdr[54];
  unsigned char* row;
  long           w      = (long)width;
  long           h      = (long)height;
  long           stride = (w * 3 + 3) & ~3L;
  long           datasz = stride * h;
  long           y;
  long           x;

  row = (unsigned char*)calloc((size_t)stride, 1);
  if (row == NULL)
    return false;

  memset(hdr, 0, sizeof hdr);
  hdr[0] = 'B';
  hdr[1] = 'M';
  HtsPutU32(hdr + 2, (unsigned long)(54 + datasz));
  HtsPutU32(hdr + 10, 54);
  HtsPutU32(hdr + 14, 40);
  HtsPutU32(hdr + 18, (unsigned long)w);
  HtsPutU32(hdr + 22, (unsigned long)h);
  HtsPutU16(hdr + 26, 1);
  HtsPutU16(hdr + 28, 24);
  HtsPutU32(hdr + 34, (unsigned long)datasz);

  if (fwrite(hdr, 1, sizeof hdr, f) != sizeof hdr)
  {
    free(row);
    return false;
  }
  for (y = h - 1; y >= 0; y--)
  {
    long base = y * w;

    for (x = 0; x < w; x++)
    {
      row[x * 3 + 0] = b[base + x];
      row[x * 3 + 1] = g[base + x];
      row[x * 3 + 2] = r[base + x];
    }
    if (fwrite(row, 1, (size_t)stride, f) != (size_t)stride)
    {
      free(row);
      return false;
    }
  }
  free(row);
  return true;
}

#if defined(HALCONLITE_HAVE_PNG)
static bool HtsWritePng(FILE* f, unsigned char const* r, unsigned char const* g,
                        unsigned char const* b, INT4_8 width, INT4_8 height)
{
  png_structp png_ptr;
  png_infop   info_ptr;
  png_bytep*  rows;
  long        h = (long)height;
  long        y;

  png_ptr = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
  if (png_ptr == NULL)
    return false;
  info_ptr = png_create_info_struct(png_ptr);
  if (info_ptr == NULL)
  {
    png_destroy_write_struct(&png_ptr, NULL);
    return false;
  }
  if (setjmp(png_jmpbuf(png_ptr)))
  {
    png_destroy_write_struct(&png_ptr, &info_ptr);
    return false;
  }
  png_init_io(png_ptr, f);
  png_set_IHDR(png_ptr, info_ptr, (png_uint_32)width, (png_uint_32)height, 8,
               PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE,
               PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
  png_write_info(png_ptr, info_ptr);

  rows = (png_bytep*)malloc(sizeof(png_bytep) * (size_t)h);
  if (rows == NULL)
  {
    png_destroy_write_struct(&png_ptr, &info_ptr);
    return false;
  }
  for (y = 0; y < h; y++)
  {
    long           base = y * (long)width;
    long           x;
    unsigned char* row  = (unsigned char*)malloc((size_t)width * 3u);

    if (row == NULL)
    {
      while (y-- > 0)
        free(rows[y]);
      free(rows);
      png_destroy_write_struct(&png_ptr, &info_ptr);
      return false;
    }
    for (x = 0; x < (long)width; x++)
    {
      row[x * 3 + 0] = r[base + x];
      row[x * 3 + 1] = g[base + x];
      row[x * 3 + 2] = b[base + x];
    }
    rows[y] = row;
  }
  png_write_image(png_ptr, rows);
  png_write_end(png_ptr, info_ptr);
  for (y = 0; y < h; y++)
    free(rows[y]);
  free(rows);
  png_destroy_write_struct(&png_ptr, &info_ptr);
  return true;
}
#endif /* HALCONLITE_HAVE_PNG */

#if defined(HALCONLITE_HAVE_TIFF)
/* libtiff over the FILE* HtsFopenHlib handed out, so non-ASCII output paths
   keep working (TIFFOpen would go through the ANSI fopen). */
static tmsize_t HtsTiffReadProc(thandle_t h, void* buf, tmsize_t size)
{
  return (tmsize_t)fread(buf, 1, (size_t)size, (FILE*)h);
}

static tmsize_t HtsTiffWriteProc(thandle_t h, void* buf, tmsize_t size)
{
  return (tmsize_t)fwrite(buf, 1, (size_t)size, (FILE*)h);
}

static toff_t HtsTiffSeekProc(thandle_t h, toff_t off, int whence)
{
  if (fseek((FILE*)h, (long)off, whence) != 0)
    return (toff_t)-1;
  return (toff_t)ftell((FILE*)h);
}

static int HtsTiffCloseProc(thandle_t h)
{
  (void)h; /* the caller owns the FILE* and fcloses it */
  return 0;
}

static toff_t HtsTiffSizeProc(thandle_t h)
{
  FILE* f   = (FILE*)h;
  long  cur = ftell(f);
  long  end;

  fseek(f, 0, SEEK_END);
  end = ftell(f);
  fseek(f, cur, SEEK_SET);
  return (toff_t)end;
}

static int HtsTiffMapProc(thandle_t h, void** base, toff_t* size)
{
  (void)h;
  (void)base;
  (void)size;
  return 0;
}

static void HtsTiffUnmapProc(thandle_t h, void* base, toff_t size)
{
  (void)h;
  (void)base;
  (void)size;
}

static bool HtsWriteTiff(FILE* f, Himage* const* ch, INT4_8 nch, INT4_8 width,
                         INT4_8 height)
{
  TIFF*          tif;
  int            kind   = ch[0]->kind;
  uint16         bits   = kind == FLOAT_IMAGE ? 32 : kind == UINT2_IMAGE ? 16 : 8;
  uint16         sfmt   = kind == FLOAT_IMAGE ? SAMPLEFORMAT_IEEEFP : SAMPLEFORMAT_UINT;
  size_t         esz    = (size_t)bits / 8u;
  size_t         stride = (size_t)width * (size_t)nch * esz;
  unsigned char* row;
  INT4_8         y;
  bool           ok = true;

  tif = TIFFClientOpen("write_image", "w", (thandle_t)f, HtsTiffReadProc,
                       HtsTiffWriteProc, HtsTiffSeekProc, HtsTiffCloseProc,
                       HtsTiffSizeProc, HtsTiffMapProc, HtsTiffUnmapProc);
  if (tif == NULL)
    return false;
  TIFFSetField(tif, TIFFTAG_IMAGEWIDTH, (uint32)width);
  TIFFSetField(tif, TIFFTAG_IMAGELENGTH, (uint32)height);
  TIFFSetField(tif, TIFFTAG_BITSPERSAMPLE, bits);
  TIFFSetField(tif, TIFFTAG_SAMPLESPERPIXEL, (uint16)nch);
  TIFFSetField(tif, TIFFTAG_COMPRESSION, COMPRESSION_NONE);
  TIFFSetField(tif, TIFFTAG_PHOTOMETRIC,
               nch == 3 ? PHOTOMETRIC_RGB : PHOTOMETRIC_MINISBLACK);
  TIFFSetField(tif, TIFFTAG_SAMPLEFORMAT, sfmt);
  TIFFSetField(tif, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG);
  TIFFSetField(tif, TIFFTAG_ROWSPERSTRIP, TIFFDefaultStripSize(tif, 0));
  row = (unsigned char*)malloc(stride);
  if (row == NULL)
  {
    TIFFClose(tif);
    return false;
  }
  for (y = 0; y < height && ok; y++)
  {
    INT4_8 x;

    for (x = 0; x < width; x++)
    {
      INT4_8 k;

      for (k = 0; k < nch; k++)
      {
        /* the pixel union starts at the plane for every kind */
        void const* plane = (void const*)ch[k]->pixel.b;

        memcpy(row + ((size_t)x * (size_t)nch + (size_t)k) * esz,
               (unsigned char const*)plane +
                   ((size_t)y * (size_t)width + (size_t)x) * esz,
               esz);
      }
    }
    ok = TIFFWriteScanline(tif, row, (uint32)y, 0) >= 0;
  }
  free(row);
  TIFFClose(tif);
  return ok;
}
#endif /* HALCONLITE_HAVE_TIFF */

/* write_image(Image : : Format, FillColor, FileName : )
 *
 * Object parameters are 1 based in this tree (HProcInObjImage rejects par <= 0
 * and dump_window_image publishes through HProcSetOutObjImageChannels(..., 1,
 * ...)), so the image is read from slot 1.  The channels are probed one by one
 * instead of asking HProcInObjComponentCount: that helper answers the number of
 * DB objects, which is 1 even for an RGB image, and using it silently turned
 * every colour dump into a gray one.
 *
 * FillColor is accepted and ignored; the whole raster is written, which is what
 * a buffered window already contains. */
void HtsOpWriteImage(Hproc_handle proc_handle)
{
  Himage*        img = HProcInObjImage(proc_handle, 1);
  HProcParam*    fmt = HtsInCtrl(proc_handle, 0);
  HProcParam*    fnp = HtsInCtrl(proc_handle, 2);
  char const*    format;
  char const*    filename;
  Himage*        ch[3];
  unsigned char* px[3];
  INT4_8         nch = 0;
  INT4_8         width;
  INT4_8         height;
  FILE*          f;
  bool           ok = false;
  int            k;

  {
    char const* dbg = getenv("HTS_WRITEIMAGE_DBG");

    if (dbg != NULL && dbg[0] != '\0')
    {
      FILE* d = fopen(dbg, "a");

      if (d != NULL)
      {
        fprintf(d, "wi img=%p fmt=%p fnp=%p\n", (void*)img, (void*)fmt,
                (void*)fnp);
        if (img != NULL)
        {
          fprintf(d, "   img kind=%d w=%lld h=%lld\n", img->kind,
                  (long long)img->width, (long long)img->height);
        }
        if (fmt != NULL)
        {
          fprintf(d, "   fmt num=%lld cap=%lld type=%d text=[%s]\n",
                  (long long)fmt->num, (long long)fmt->capacity, fmt->type,
                  (fmt->value.s != NULL) ? fmt->value.s : "(null)");
        }
        if (fnp != NULL)
        {
          fprintf(d, "   fnp num=%lld cap=%lld type=%d text=[%s]\n",
                  (long long)fnp->num, (long long)fnp->capacity, fnp->type,
                  (fnp->value.s != NULL) ? fnp->value.s : "(null)");
        }
        fclose(d);
      }
    }
  }

  if (img == NULL || fmt == NULL || fnp == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_GRAPHIC_FMT);
    return;
  }
  format   = HtsElemString(fmt, 0);
  filename = HtsElemString(fnp, 0);
  if (format == NULL || filename == NULL || filename[0] == '\0')
  {
    HProcFail(proc_handle, HTS_ERR_OPEN_FILE);
    return;
  }
#if defined(HALCONLITE_HAVE_TIFF)
  if (img->kind != BYTE_IMAGE &&
      !((img->kind == UINT2_IMAGE || img->kind == FLOAT_IMAGE) &&
        strcmp(format, "tiff") == 0))
#else
  if (img->kind != BYTE_IMAGE)
#endif
  {
    HProcFail(proc_handle, HTS_ERR_PIXEL_TYPE);
    return;
  }

  width  = (INT4_8)img->width;
  height = (INT4_8)img->height;
  for (k = 0; k < 3; k++)
  {
    ch[k] = HProcInObjImageChannel(proc_handle, 1, k);
    if (ch[k] == NULL)
      break;
    if (ch[k]->kind != img->kind || ch[k]->pixel.b == NULL ||
        ch[k]->width != img->width || ch[k]->height != img->height)
    {
      HProcFail(proc_handle, HTS_ERR_PIXEL_TYPE);
      return;
    }
    px[k] = ch[k]->pixel.b;
    nch++;
  }
  if (nch != 1 && nch != 3)
  {
    HProcFail(proc_handle, HTS_ERR_GRAPHIC_FMT);
    return;
  }
  if (nch == 1)
  {
    px[1] = px[0];
    px[2] = px[0];
  }

  f = HtsFopenHlib(proc_handle, filename, "wb");
  if (f == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_OPEN_FILE);
    return;
  }
  if (strcmp(format, "bmp") == 0)
  {
    ok = HtsWriteBmp(f, px[0], px[1], px[2], width, height);
  }
#if defined(HALCONLITE_HAVE_PNG)
  else if (strcmp(format, "png") == 0)
  {
    ok = HtsWritePng(f, px[0], px[1], px[2], width, height);
  }
#endif
#if defined(HALCONLITE_HAVE_TIFF)
  else if (strcmp(format, "tiff") == 0)
  {
    ok = HtsWriteTiff(f, ch, nch, width, height);
  }
#endif
  else
  {
    fclose(f);
    remove(filename);
    HProcFail(proc_handle, HTS_ERR_GRAPHIC_FMT);
    return;
  }
  if (fclose(f) != 0)
    ok = false;
  if (!ok)
  {
    remove(filename);
    HProcFail(proc_handle, HTS_ERR_WRITE_DATA);
    return;
  }
}
