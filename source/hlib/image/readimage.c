/*****************************************************************************
 * readimage.c -- read_image: decode an image file into an Himage
 *****************************************************************************
 *
 * Measured behaviour of the shipped read_image (hrun -d):
 *
 *   read_image (Im, 'clips_0.png')     -> 830 x 80, 1 channel, type "byte"
 *   a missing file                     -> #5200 "File not found"
 *
 * The shipped halcon.dll imports no image library at all (its import table only
 * names system DLLs), so libpng / libjpeg / libtiff / zlib are linked
 * statically into it. HalconLite does the same: the codecs come from
 * halcon_thirdparty_core as static libraries (see cmake/HalconThirdParty.cmake).
 * When the build has no codecs the operator answers #5200 instead of reading,
 * which is what the shipped runtime answers for a file it cannot decode.
 *
 *****************************************************************************/

#include <windows.h>
#include <setjmp.h>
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
#if defined(HALCONLITE_HAVE_JPEG)
#include <stdio.h>
#include <jpeglib.h>
#if defined(HALCONLITE_HAVE_TIFF)
#include <tiffio.h>
#endif
#endif

#define HTS_ERR_FILE_NOT_FOUND 5200 /* 0x1450 */

/* Read one string control parameter. */
static char const* HtsReadString(HProcParam const* p, char* buf, size_t size)
{
  buf[0] = 0;
  if (p == NULL || p->num < 1)
    return buf;
  if (HtsElemIsString(p, 0))
  {
    char const* s = HtsElemString(p, 0);

    snprintf(buf, size, "%s", s != NULL ? s : "");
    return buf;
  }
  return buf;
}

/* Store `chans` channel images (1 or 3) with a full-image domain as one object
   and hand back its key.  Publishing is left to the caller: read_image builds
   one object per file name and answers them as an object tuple. */
extern Herror HtsReadBmpFile(FILE* fp, Himage** chans, int* nch,
                             int* width, int* height);

static Herror HtsStoreImage(Hproc_handle proc_handle, Himage** chans, int nch,
                            int width, int height, Hkey* out)
{
  Hrlregion* domain = HtsRegionAlloc((size_t)height);
  int        r;
  int        k;

  if (out == NULL)
    return H_MSG_FAIL;
  *out = NULL;
  if (domain == NULL)
    return H_MSG_FAIL;
  for (r = 0; r < height; r++)
    if (HtsRegionAddRun(domain, r, 0, width - 1) != H_MSG_OK)
    {
      free(domain);
      return H_MSG_FAIL;
    }

  if (nch == 1)
  {
    if (HProcStoreObjImage(proc_handle, chans[0], domain, out) != H_MSG_OK)
    {
      HtsImageFree(chans[0]);
      free(domain);
      return H_MSG_FAIL;
    }
    return H_MSG_OK;
  }
  if (HProcStoreObjImageChannels(proc_handle, (Himage* const*)chans, nch,
                                 domain, out) != H_MSG_OK)
  {
    for (k = 0; k < nch; k++)
      HtsImageFree(chans[k]);
    free(domain);
    return H_MSG_FAIL;
  }
  return H_MSG_OK;
}

/* Decode target shared by every codec (PNG, JPEG, TIFF): up to three channel
   images plus the geometry, and the HALCON kind they were allocated with. */
typedef struct
{
  Himage* chans[3];
  int     nch;
  int     width;
  int     height;
  int     kind;
} HtsPngTarget;

#if defined(HALCONLITE_HAVE_PNG)

/* A palette is expanded to RGB; the shipped runtime then answers ONE channel
   when every palette entry is grey (keypad.png: 1 channel, value PLTE[idx].r)
   and THREE when the palette holds colours (explore_halcon_01.png: 3 channels,
   the real RGB triple). A grey or grey+alpha file is one channel to begin with.
   A 16 bit file stays 16 bit. */
/* Decode a PNG into freshly allocated channel images. Returns H_MSG_OK or an
   error; on failure nothing is left allocated. */
static Herror HtsReadPng(FILE* fp, HtsPngTarget* out)
{
  png_structp    png = NULL;
  png_infop      info = NULL;
  unsigned char* buffer = NULL;
  int            color_type;
  int            bit_depth;
  int            nch_in;
  bool           grey_palette = false;
  int            k;
  int            y;
  size_t         rowbytes;
  size_t         bytes_per_sample;

  memset(out, 0, sizeof *out);

  png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
  if (png == NULL)
    return H_MSG_FAIL;
  info = png_create_info_struct(png);
  if (info == NULL)
  {
    png_destroy_read_struct(&png, NULL, NULL);
    return H_MSG_FAIL;
  }
  if (setjmp(png_jmpbuf(png)))
  {
    png_destroy_read_struct(&png, &info, NULL);
    free(buffer);
    for (k = 0; k < 3; k++)
      if (out->chans[k] != NULL)
        HtsImageFree(out->chans[k]);
    memset(out, 0, sizeof *out);
    return H_MSG_FAIL;
  }

  png_init_io(png, fp);
  png_read_info(png, info);

  out->width  = (int)png_get_image_width(png, info);
  out->height = (int)png_get_image_height(png, info);
  color_type  = png_get_color_type(png, info);
  bit_depth   = png_get_bit_depth(png, info);

  if (color_type == PNG_COLOR_TYPE_PALETTE)
  {
    png_colorp pal = NULL;
    int        npal = 0;
    int        i;

    /* A palette whose entries are all grey is answered as ONE channel holding
       the grey value (keypad.png: 1 channel, PLTE[idx].r). A colour palette
       keeps three (explore_halcon_01.png). Deciding this from PLTE means the
       row loop stays single pass. */
    if (png_get_PLTE(png, info, &pal, &npal) == PNG_INFO_PLTE && npal > 0)
    {
      grey_palette = true;
      for (i = 0; i < npal; i++)
        if (pal[i].red != pal[i].green || pal[i].red != pal[i].blue)
        {
          grey_palette = false;
          break;
        }
    }
    png_set_palette_to_rgb(png);
  }
  if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8)
    png_set_expand_gray_1_2_4_to_8(png);
  if (png_get_valid(png, info, PNG_INFO_tRNS))
    png_set_tRNS_to_alpha(png);
  if ((color_type & PNG_COLOR_MASK_ALPHA) ||
      color_type == PNG_COLOR_TYPE_PALETTE)
    png_set_strip_alpha(png);
  png_read_update_info(png, info);

  color_type = png_get_color_type(png, info);
  if (color_type == PNG_COLOR_TYPE_RGB || color_type == PNG_COLOR_TYPE_RGB_ALPHA)
    nch_in = 3;
  else if (color_type == PNG_COLOR_TYPE_GRAY ||
           color_type == PNG_COLOR_TYPE_GRAY_ALPHA)
    nch_in = 1;
  else
  {
    png_destroy_read_struct(&png, &info, NULL);
    return H_MSG_FAIL;
  }
  if (out->width <= 0 || out->height <= 0)
  {
    png_destroy_read_struct(&png, &info, NULL);
    return H_MSG_FAIL;
  }

  out->kind       = (bit_depth == 16) ? UINT2_IMAGE : BYTE_IMAGE;
  bytes_per_sample = (bit_depth == 16) ? 2u : 1u;
  rowbytes        = png_get_rowbytes(png, info);
  if (rowbytes != (size_t)out->width * (size_t)nch_in * bytes_per_sample)
  {
    png_destroy_read_struct(&png, &info, NULL);
    return H_MSG_FAIL;
  }

  buffer = (unsigned char*)malloc(rowbytes);
  if (buffer == NULL)
  {
    png_destroy_read_struct(&png, &info, NULL);
    return H_MSG_FAIL;
  }

  out->nch = grey_palette ? 1 : nch_in;

  for (k = 0; k < out->nch; k++)
  {
    out->chans[k] = HtsImageAlloc(out->kind, out->width, out->height);
    if (out->chans[k] == NULL)
    {
      free(buffer);
      png_destroy_read_struct(&png, &info, NULL);
      while (k-- > 0)
        HtsImageFree(out->chans[k]);
      out->nch = 0;
      return H_MSG_FAIL;
    }
  }

  for (y = 0; y < out->height; y++)
  {
    int c;
    int k;

    png_read_row(png, buffer, NULL);
    /* direct plane writes: the per-pixel setter costs a call plus a kind
       switch per pixel per channel, which dominated read_image on RGB
       files (5.8M calls for 1600x1200x3) */
    if (out->kind == BYTE_IMAGE)
    {
      if (nch_in == 1 && out->nch == 1)
      {
        memcpy(out->chans[0]->pixel.b + (size_t)y * (size_t)out->width, buffer,
               (size_t)out->width);
      }
      else if (out->nch == 1)
      {
        /* grey palette: R, G and B are equal, the shipped runtime answers R */
        unsigned char* dst =
            out->chans[0]->pixel.b + (size_t)y * (size_t)out->width;

        for (c = 0; c < out->width; c++)
          dst[c] = buffer[c * 3];
      }
      else
      {
        for (k = 0; k < 3; k++)
        {
          unsigned char* dst =
              out->chans[k]->pixel.b + (size_t)y * (size_t)out->width;

          for (c = 0; c < out->width; c++)
            dst[c] = buffer[c * 3 + k];
        }
      }
    }
    else
    {
      /* 16 bit, PNG samples are big endian */
      if (nch_in == 1)
      {
        uint16_t* dst =
            out->chans[0]->pixel.u.p + (size_t)y * (size_t)out->width;

        for (c = 0; c < out->width; c++)
          dst[c] = (uint16_t)(((unsigned int)buffer[c * 2] << 8) |
                              buffer[c * 2 + 1]);
      }
      else
      {
        for (k = 0; k < 3; k++)
        {
          uint16_t* dst =
              out->chans[k]->pixel.u.p + (size_t)y * (size_t)out->width;

          for (c = 0; c < out->width; c++)
            dst[c] = (uint16_t)(((unsigned int)buffer[(c * 3 + k) * 2] << 8) |
                                buffer[(c * 3 + k) * 2 + 1]);
        }
      }
    }
  }

  free(buffer);
  png_destroy_read_struct(&png, &info, NULL);
  return H_MSG_OK;
}

#endif /* HALCONLITE_HAVE_PNG */

#if defined(HALCONLITE_HAVE_JPEG)
typedef struct
{
  struct jpeg_error_mgr pub;
  jmp_buf               jump;
} HtsJpegError;

static void HtsJpegErrorExit(j_common_ptr cinfo)
{
  HtsJpegError* err = (HtsJpegError*)cinfo->err;

  longjmp(err->jump, 1);
}

/* Decode a JPEG into byte channel images. Measured: brochure_01.jpg answers
   640x480 with three channels in RGB order (17/33/48 at (0,0)). */
static Herror HtsReadJpeg(FILE* fp, HtsPngTarget* out)
{
  struct jpeg_decompress_struct cinfo;
  HtsJpegError                    jerr;
  unsigned char*                  row = NULL;
  int                             k;
  int                             y;

  memset(out, 0, sizeof *out);

  cinfo.err = jpeg_std_error(&jerr.pub);
  jerr.pub.error_exit = HtsJpegErrorExit;
  if (setjmp(jerr.jump))
  {
    jpeg_destroy_decompress(&cinfo);
    free(row);
    for (k = 0; k < 3; k++)
      if (out->chans[k] != NULL)
        HtsImageFree(out->chans[k]);
    memset(out, 0, sizeof *out);
    return H_MSG_FAIL;
  }

  jpeg_create_decompress(&cinfo);
  jpeg_stdio_src(&cinfo, fp);
  jpeg_read_header(&cinfo, TRUE);
  cinfo.out_color_space = (cinfo.num_components == 1) ? JCS_GRAYSCALE : JCS_RGB;
  jpeg_start_decompress(&cinfo);

  out->width  = (int)cinfo.output_width;
  out->height = (int)cinfo.output_height;
  out->kind   = BYTE_IMAGE;
  out->nch    = (cinfo.output_components == 1) ? 1 : 3;
  if (out->width <= 0 || out->height <= 0)
  {
    jpeg_destroy_decompress(&cinfo);
    return H_MSG_FAIL;
  }

  for (k = 0; k < out->nch; k++)
  {
    out->chans[k] = HtsImageAlloc(BYTE_IMAGE, out->width, out->height);
    if (out->chans[k] == NULL)
    {
      jpeg_destroy_decompress(&cinfo);
      while (k-- > 0)
        HtsImageFree(out->chans[k]);
      out->nch = 0;
      return H_MSG_FAIL;
    }
  }

  row = (unsigned char*)malloc((size_t)out->width * (size_t)out->nch);
  if (row == NULL)
  {
    jpeg_destroy_decompress(&cinfo);
    for (k = 0; k < out->nch; k++)
      HtsImageFree(out->chans[k]);
    out->nch = 0;
    return H_MSG_FAIL;
  }

  y = 0;
  while (cinfo.output_scanline < cinfo.output_height)
  {
    int c;

    if (jpeg_read_scanlines(&cinfo, &row, 1) != 1)
      break;
    if (out->nch == 1)
    {
      for (c = 0; c < out->width; c++)
        HtsImageSetPixel(out->chans[0], y, c, (double)row[c]);
    }
    else
    {
      for (c = 0; c < out->width; c++)
        for (k = 0; k < 3; k++)
          HtsImageSetPixel(out->chans[k], y, c, (double)row[c * 3 + k]);
    }
    y++;
  }

  free(row);
  jpeg_finish_decompress(&cinfo);
  jpeg_destroy_decompress(&cinfo);
  return (y > 0) ? H_MSG_OK : H_MSG_FAIL;
}
#endif /* HALCONLITE_HAVE_JPEG */

static void HtsTiffPageFree(HtsPngTarget* t)
{
  int k;

  for (k = 0; k < t->nch && k < 3; k++)
    if (t->chans[k] != NULL)
      HtsImageFree(t->chans[k]);
  memset(t, 0, sizeof *t);
}

#if defined(HALCONLITE_HAVE_TIFF)
/* Measured with bin/hrun.exe over the whole example corpus: 2314 TIFF files in
   eight flavours, each mapping onto exactly one HALCON image kind.

     bits  sampleformat  samples  ->  HALCON
       1        -            1         byte,  bit 0 -> 0 and bit 1 -> 255
       8     unsigned        1         byte,  verbatim
      16     unsigned        1         uint2, verbatim
      32     IEEE float      1         real,  verbatim
      32     IEEE float      3         real,  three channels (photometric RGB)
       8     unsigned        3         byte,  three channels

   Values: bitrot.tif (1 bit) reads 255 at every sampled point and min_max_gray
   answers 0..255; metal_part_1_disparity_line_000.tif (16 bit) reads 77 and 407
   verbatim; mreut_dgm_2.0.tif (32 bit float) reads 418.61.

   A multi page file answers ONE OBJECT PER PAGE instead of one image:
   gears_01.tif answers count_obj 2 where page 1 is 801x671 byte/1ch and page 2
   is 801x671 real/3ch.  That is why the decoder exposes a page loop. */
static int HtsTiffKind(uint16 bps, uint16 sfmt)
{
  if (bps == 1)
    return BYTE_IMAGE;               /* packed bits are widened by the reader */
  if (bps == 8)
    return (sfmt == SAMPLEFORMAT_INT) ? INT1_IMAGE : BYTE_IMAGE;
  if (bps == 16)
    return (sfmt == SAMPLEFORMAT_INT) ? INT2_IMAGE : UINT2_IMAGE;
  if (bps == 32)
    return (sfmt == SAMPLEFORMAT_IEEEFP) ? FLOAT_IMAGE : INT4_IMAGE;
  return 0;
}

/* Decode the directory libtiff is currently positioned on.  H_MSG_OK with
   `out` filled, or H_MSG_FAIL with nothing allocated. */
static Herror HtsReadTiffPage(TIFF* tif, HtsPngTarget* out)
{
  uint32    w = 0, h = 0;
  uint16    bps = 8, spp = 1, sfmt = SAMPLEFORMAT_UINT;
  uint16    photo = PHOTOMETRIC_MINISBLACK;
  uint16    planar = PLANARCONFIG_CONTIG;
  int       kind;
  int       nch;
  int       k;
  tmsize_t  scan;
  uint8_t*  buf = NULL;
  int       swapped;
  uint32    row;
  Herror    err = H_MSG_OK;

  memset(out, 0, sizeof *out);
  if (!TIFFGetField(tif, TIFFTAG_IMAGEWIDTH, &w) ||
      !TIFFGetField(tif, TIFFTAG_IMAGELENGTH, &h))
    return H_MSG_FAIL;
  TIFFGetFieldDefaulted(tif, TIFFTAG_BITSPERSAMPLE, &bps);
  TIFFGetFieldDefaulted(tif, TIFFTAG_SAMPLESPERPIXEL, &spp);
  TIFFGetFieldDefaulted(tif, TIFFTAG_SAMPLEFORMAT, &sfmt);
  TIFFGetFieldDefaulted(tif, TIFFTAG_PHOTOMETRIC, &photo);
  TIFFGetFieldDefaulted(tif, TIFFTAG_PLANARCONFIG, &planar);

  if (w == 0 || h == 0)
    return H_MSG_FAIL;
  /* Separate planes and palettes are not in the corpus; refusing beats
     decoding them wrongly, which would silently corrupt every pixel. */
  if (planar != PLANARCONFIG_CONTIG || spp > 3)
    return H_MSG_FAIL;
  if (spp == 3 && photo != PHOTOMETRIC_RGB)
    return H_MSG_FAIL;
  kind = HtsTiffKind(bps, sfmt);
  if (kind == 0)
    return H_MSG_FAIL;
  nch = (spp == 3) ? 3 : 1;

  out->width  = (int)w;
  out->height = (int)h;
  out->kind   = kind;
  out->nch    = nch;

  for (k = 0; k < nch; k++)
  {
    out->chans[k] = HtsImageAlloc(kind, (int)w, (int)h);
    if (out->chans[k] == NULL)
    {
      HtsTiffPageFree(out);
      return H_MSG_FAIL;
    }
  }
  scan = TIFFScanlineSize(tif);
  if (scan <= 0)
  {
    HtsTiffPageFree(out);
    return H_MSG_FAIL;
  }
  buf = (uint8_t*)_TIFFmalloc(scan);
  if (buf == NULL)
  {
    HtsTiffPageFree(out);
    return H_MSG_FAIL;
  }
  swapped = TIFFIsByteSwapped(tif);

  for (row = 0; row < h && err == H_MSG_OK; row++)
  {
    uint8_t const* src;
    uint32         col;

    if (TIFFReadScanline(tif, buf, row, 0) < 0)
    {
      err = H_MSG_FAIL;
      break;
    }
    src = buf;
    if (bps == 1)
    {
      for (col = 0; col < w; col++)
      {
        int bit = (src[col >> 3] >> (7 - (col & 7))) & 1;

        HtsImageSetPixel(out->chans[0], (int)row, (int)col,
                         bit ? 255.0 : 0.0);
      }
      continue;
    }
    for (col = 0; col < w; col++)
    {
      size_t unit = (size_t)(bps / 8u);

      for (k = 0; k < nch; k++)
      {
        size_t off = (nch == 1) ? (size_t)col * unit
                                : ((size_t)col * 3u + (size_t)k) * unit;
        double v;

        if (bps == 8)
          v = (double)src[off];
        else if (bps == 16)
        {
          uint16 u;

          if (swapped)
            u = (uint16)(((uint16)src[off] << 8) | (uint16)src[off + 1]);
          else
            memcpy(&u, src + off, 2);
          v = (double)(int16)u;
        }
        else
        {
          uint32 u;

          if (swapped)
            u = ((uint32)src[off] << 24) | ((uint32)src[off + 1] << 16) |
                ((uint32)src[off + 2] << 8) | (uint32)src[off + 3];
          else
            memcpy(&u, src + off, 4);
          if (kind == FLOAT_IMAGE)
          {
            float f;

            memcpy(&f, &u, 4);
            v = (double)f;
          }
          else
            v = (double)(int32)u;
        }
        HtsImageSetPixel(out->chans[k], (int)row, (int)col, v);
      }
    }
  }
  _TIFFfree(buf);
  if (err != H_MSG_OK)
    HtsTiffPageFree(out);
  return err;
}

/* libtiff wants a file handle of its own, but the name has already been
   resolved through the image directories, so the open FILE* is handed over
   through the client callbacks instead of opening the file a second time. */
static tmsize_t HtsTiffCbRead(thandle_t h, void* buf, tmsize_t n)
{
  return (tmsize_t)fread(buf, 1u, (size_t)n, (FILE*)h);
}

static tmsize_t HtsTiffCbWrite(thandle_t h, void* buf, tmsize_t n)
{
  (void)h; (void)buf; (void)n;
  return 0;
}

static toff_t HtsTiffCbSeek(thandle_t h, toff_t off, int whence)
{
  if (fseek((FILE*)h, (long)off, whence) != 0)
    return (toff_t)-1;
  return (toff_t)ftell((FILE*)h);
}

static int HtsTiffCbClose(thandle_t h)
{
  (void)h;
  return 0;                          /* the caller owns the FILE* */
}

static toff_t HtsTiffCbSize(thandle_t h)
{
  FILE* f = (FILE*)h;
  long  cur = ftell(f);
  long  end;

  fseek(f, 0, SEEK_END);
  end = ftell(f);
  fseek(f, cur, SEEK_SET);
  return (toff_t)end;
}

static int HtsTiffCbMap(thandle_t h, void** base, toff_t* size)
{
  (void)h; (void)base; (void)size;
  return 0;
}

static void HtsTiffCbUnmap(thandle_t h, void* base, toff_t size)
{
  (void)h; (void)base; (void)size;
}

/* Decode every directory of the file.  `outs` must hold at least `max`
   entries; `*count` receives how many were produced.  Nothing is left
   allocated on failure. */
static Herror HtsReadTiffPages(FILE* fp, HtsPngTarget* outs, int max, int* count)
{
  TIFF*  tif;
  int    n = 0;
  Herror err = H_MSG_OK;

  *count = 0;
  tif = TIFFClientOpen("halconlite", "r", (thandle_t)fp, HtsTiffCbRead,
                       HtsTiffCbWrite, HtsTiffCbSeek, HtsTiffCbClose,
                       HtsTiffCbSize, HtsTiffCbMap, HtsTiffCbUnmap);
  if (tif == NULL)
    return H_MSG_FAIL;
  do
  {
    if (n >= max)
    {
      err = H_MSG_FAIL;
      break;
    }
    if (HtsReadTiffPage(tif, &outs[n]) != H_MSG_OK)
    {
      err = H_MSG_FAIL;
      break;
    }
    n++;
  } while (TIFFReadDirectory(tif) == 1);
  TIFFClose(tif);
  if (err != H_MSG_OK)
  {
    int k;

    for (k = 0; k < n; k++)
      HtsTiffPageFree(&outs[k]);
    return err;
  }
  *count = n;
  return (n > 0) ? H_MSG_OK : H_MSG_FAIL;
}
#endif /* HALCONLITE_HAVE_TIFF */


/* get_image_type(Image : : : Type) -- the HALCON type name of the first channel
   of every object in the tuple.
   Measured: read_image on clips_0.png answers "byte", glasses_polarized.png
   answers "uint2"; a tuple of three images answers a tuple of three names, and a
   region inside the tuple answers #9003. */
static Herror HtsGetImageType(Hproc_handle ph)
{
  INT4_8       count = HProcInObjComponentCount(ph, 1);
  char const** names = NULL;
  INT4_8       i;
  Herror       err = H_MSG_OK;

  if (count <= 0)
  {
    HtsOutStrings(ph, 0, NULL, 0);
    return H_MSG_OK;
  }
  names = (char const**)calloc((size_t)count, sizeof(*names));
  if (names == NULL)
    return H_MSG_FAIL;
  for (i = 0; err == H_MSG_OK && i < count; i++)
  {
    Himage* image = NULL;

    err = HtsObjFirstImage(ph, 1, i, &image);
    if (err == H_MSG_OK)
      names[i] = HtsImageKindName(image->kind);
  }
  if (err == H_MSG_OK)
    HtsOutStrings(ph, 0, names, count);
  free(names);
  return err;
}

void HtsOpGetImageType(Hproc_handle ph) { HProcFail(ph, HtsGetImageType(ph)); }

/* read_image(Image : : FileName : ) */

/* The extensions the shipped runtime appends to a name that carries none, in
   the order it tries them.  Measured with tools/probe_image_search*.py: each
   one is tried -- a stem that only exists as .tif answers "File not a TIFF
   file" rather than "File not found" -- and the order shows up when a stem
   exists in more than one format, where .tif beats .jp2 beats .jpg beats .png
   beats .bmp. */
static char const* const k_image_exts[] = {
    "tif", "tiff", "jp2", "jpg", "jpeg", "png", "bmp", "pgm", "ppm", "pbm",
    "pcx", "gif",  "ras", "xwd", "ima", NULL};

/* True when the last path component ends in one of the extensions a codec
   here understands.  Measured with the shipped runtime:

     read_image ('mreut_dgm_2.0')               -> 520x560, mreut_dgm_2.0.tif
     read_image ('calib/grid_space.cal.k.000')  -> 768x576, the .000.png file
     read_image ('clip.jpg')                    -> #5200 although clip.png exists

   so a trailing segment that is NOT a known image extension is ignored and the
   image extensions are appended after the literal name fails, while a name
   that already ends in one is taken literally and never substituted. */
static bool HtsHasImageExtension(char const* name)
{
  char const* base = name;
  char const* p;
  char const* dot = NULL;
  int         i;

  for (p = name; *p != '\0'; p++)
    if (*p == '\\' || *p == '/' || *p == ':')
      base = p + 1;
  for (p = base; *p != '\0'; p++)
    if (*p == '.')
      dot = p;
  if (dot == NULL)
    return false;
  for (i = 0; k_image_exts[i] != NULL; i++)
  {
    char const* a = dot + 1;
    char const* b = k_image_exts[i];

    for (;;)
    {
      char ca = *a;

      if (ca >= 'A' && ca <= 'Z')
        ca = (char)(ca + 32);
      if (ca != *b)
        break;
      a++;
      b++;
      if (*a == '\0' || *b == '\0')
        return (*a == '\0' && *b == '\0');
    }
  }
  return false;
}

/* The directories an image name is looked up in, ';' separated, built the way
   get_system ('image_dir') reports them: the HALCONIMAGES entries first, then
   HALCONROOT\examples\images, then the current directory.  Measured: an entry
   that repeats an earlier one is dropped, which is why HALCONIMAGES holding
   exactly HALCONROOT\examples\images still reports it once. */
static void HtsAppendDir(char* out, size_t size, char const* dir)
{
  char const* p;
  size_t      len;

  if (dir == NULL || dir[0] == '\0')
    return;
  /* already there? */
  p = out;
  while (*p != '\0')
  {
    char const* end = p;
    size_t      n;

    while (*end != '\0' && *end != ';')
      end++;
    n = (size_t)(end - p);
    if (n == strlen(dir) && _strnicmp(p, dir, n) == 0)
      return;
    if (*end == ';')
      end++;
    p = end;
  }
  len = strlen(out);
  if (len > 0 && len + 1 < size)
    out[len++] = ';';
  if (len < size)
  {
    snprintf(out + len, size - len, "%s", dir);
  }
}

static char const* HtsImageDirs(void)
{
  static char  dirs[1024];
  static bool  ready = false;
  char const*  env;
  char const*  root;

  if (ready)
    return dirs;
  dirs[0] = '\0';
  env = getenv("HALCONIMAGES");
  if (env != NULL && env[0] != '\0')
  {
    char  work[768];
    char* at;

    snprintf(work, sizeof(work), "%s", env);
    at = work;
    while (at != NULL && *at != '\0')
    {
      char* end = strchr(at, ';');

      if (end != NULL)
        *end = '\0';
      HtsAppendDir(dirs, sizeof(dirs), at);
      if (end == NULL)
        break;
      at = end + 1;
    }
  }
  root = getenv("HALCONROOT");
  if (root == NULL)
    root = getenv("HALCONROOT24");
  if (root != NULL && root[0] != '\0')
  {
    char buf[768];

    snprintf(buf, sizeof(buf), "%s\\examples\\images", root);
    HtsAppendDir(dirs, sizeof(dirs), buf);
  }
  HtsAppendDir(dirs, sizeof(dirs), ".");
  ready = true;
  return dirs;
}

/* Open an image the way the shipped engine does.
   A name with a path separator is tried as a path first, then looked up in the
   image directories.  A bare name goes straight to the directories, which
   get_system ('image_dir') lists as HALCONIMAGES, then
   HALCONROOT\examples\images, then '.'.  When the name carries no extension
   the extension is the outer loop: measured, a png in the first directory
   loses to a jpg in the second, because every directory is searched for .jpg
   before .png is tried anywhere.  An explicit extension is not substituted
   (read_image ('x.jpg') does not fall back to x.png) but it is still looked
   for in the image directories. */
static FILE* HtsTryDir(Hproc_handle proc_handle, char const* dirs,
                       char const* name, char const* ext)
{
  char  buf[1400];
  char  work[1024];
  FILE* fp;

  snprintf(work, sizeof(work), "%s", dirs);
  {
    char* at = work;

    while (at != NULL && *at != '\0')
    {
      char* end = strchr(at, ';');

      if (end != NULL)
        *end = '\0';
      if (ext != NULL && *ext != '\0')
        snprintf(buf, sizeof(buf), "%s/%s.%s", at, name, ext);
      else
        snprintf(buf, sizeof(buf), "%s/%s", at, name);
      fp = HtsFopenHlib(proc_handle, buf, "rb");
      if (fp != NULL)
        return fp;
      if (end == NULL)
        break;
      *end = ';';
      at   = end + 1;
    }
  }
  return NULL;
}

static FILE* HtsOpenImage(Hproc_handle proc_handle, char const* name)
{
  char const* dirs = HtsImageDirs();
  FILE*       fp;
  bool        has_path = false;
  char const* p;

  for (p = name; *p != '\0'; p++)
    if (*p == '\\' || *p == '/' || *p == ':')
      has_path = true;
  if (has_path)
  {
    fp = HtsFopenHlib(proc_handle, name, "rb");
    if (fp != NULL)
      return fp;
  }
  /* the literal name first (it may be relative to the current directory, and
     '.' is the last entry of the list, so this also covers the bare case) */
  fp = HtsTryDir(proc_handle, dirs, name, NULL);
  if (fp != NULL)
    return fp;
  if (HtsHasImageExtension(name))
    return NULL;
  {
    char const* const* ext;

    for (ext = k_image_exts; *ext != NULL; ext++)
    {
      fp = HtsTryDir(proc_handle, dirs, name, *ext);
      if (fp != NULL)
        return fp;
    }
  }
  return NULL;
}
/* Decode one file into an object key.  Any failure leaves nothing stored. */
/* Decode every image in one file.  Almost every format holds exactly one, but
   a multi page TIFF answers one object per page -- measured: gears_01.tif
   gives count_obj 2 (801x671 byte/1ch, then 801x671 real/3ch).  On success the
   caller owns `*out` (an array of `*count` freshly stored keys); on failure
   nothing is published. */
static Herror HtsDecodeImageFilePages(Hproc_handle proc_handle, char const* name,
                                      Hkey** out, int* count)
{
  FILE*         fp;
  unsigned char sig[8];
  int           k;

  *out = NULL;
  *count = 0;
  fp = HtsOpenImage(proc_handle, name);
  if (fp == NULL)
    return HTS_ERR_FILE_NOT_FOUND;
  if (fread(sig, 1, sizeof sig, fp) != sizeof sig)
  {
    fclose(fp);
    return HTS_ERR_FILE_NOT_FOUND;
  }
  rewind(fp);

#if defined(HALCONLITE_HAVE_TIFF)
  /* II*\0 (little endian) or MM\0* (big endian).  BigTIFF's 43 marker is not
     in the corpus and is left to fail rather than decoded wrongly. */
  if ((sig[0] == 'I' && sig[1] == 'I' && sig[2] == 0x2a && sig[3] == 0x00) ||
      (sig[0] == 'M' && sig[1] == 'M' && sig[2] == 0x00 && sig[3] == 0x2a))
  {
    HtsPngTarget pages[16];
    Hkey*        keys;
    int          np = 0;

    if (HtsReadTiffPages(fp, pages, 16, &np) != H_MSG_OK)
    {
      fclose(fp);
      return HTS_ERR_FILE_NOT_FOUND;
    }
    fclose(fp);
    keys = (Hkey*)calloc((size_t)np, sizeof(Hkey));
    if (keys == NULL)
    {
      for (k = 0; k < np; k++)
        HtsTiffPageFree(&pages[k]);
      return H_MSG_FAIL;
    }
    for (k = 0; k < np; k++)
    {
      if (HtsStoreImage(proc_handle, pages[k].chans, pages[k].nch,
                        pages[k].width, pages[k].height, &keys[k]) != H_MSG_OK)
      {
        int j;

        for (j = 0; j < k; j++)
          if (keys[j] != NULL)
            DBDelObject(proc_handle, keys[j]);
        for (j = k; j < np; j++)
          HtsTiffPageFree(&pages[j]);
        free(keys);
        return HTS_ERR_FILE_NOT_FOUND;
      }
    }
    *out = keys;
    *count = np;
    return H_MSG_OK;
  }
#endif

  if (sig[0] == 'B' && sig[1] == 'M')
  {
    HtsPngTarget t;
    Hkey*        keys;

    memset(&t, 0, sizeof t);
    if (HtsReadBmpFile(fp, t.chans, &t.nch, &t.width, &t.height) != H_MSG_OK)
    {
      fclose(fp);
      return HTS_ERR_FILE_NOT_FOUND;
    }
    t.kind = BYTE_IMAGE;
    fclose(fp);
    keys = (Hkey*)calloc(1, sizeof(Hkey));
    if (keys == NULL)
    {
      HtsTiffPageFree(&t);
      return H_MSG_FAIL;
    }
    if (HtsStoreImage(proc_handle, t.chans, t.nch, t.width, t.height,
                      &keys[0]) != H_MSG_OK)
    {
      free(keys);
      return HTS_ERR_FILE_NOT_FOUND;
    }
    *out = keys;
    *count = 1;
    return H_MSG_OK;
  }

#if defined(HALCONLITE_HAVE_JPEG)
  if (sig[0] == 0xff && sig[1] == 0xd8 && sig[2] == 0xff)
  {
    HtsPngTarget t;
    Hkey*        keys;

    if (HtsReadJpeg(fp, &t) != H_MSG_OK)
    {
      fclose(fp);
      return HTS_ERR_FILE_NOT_FOUND;
    }
    fclose(fp);
    keys = (Hkey*)calloc(1, sizeof(Hkey));
    if (keys == NULL)
    {
      HtsTiffPageFree(&t);
      return H_MSG_FAIL;
    }
    if (HtsStoreImage(proc_handle, t.chans, t.nch, t.width, t.height,
                      &keys[0]) != H_MSG_OK)
    {
      free(keys);
      return HTS_ERR_FILE_NOT_FOUND;
    }
    *out = keys;
    *count = 1;
    return H_MSG_OK;
  }
#endif

#if defined(HALCONLITE_HAVE_PNG)
  if (png_sig_cmp(sig, 0, sizeof sig) == 0)
  {
    HtsPngTarget t;
    Hkey*        keys;

    if (HtsReadPng(fp, &t) != H_MSG_OK)
    {
      fclose(fp);
      return HTS_ERR_FILE_NOT_FOUND;
    }
    fclose(fp);
    keys = (Hkey*)calloc(1, sizeof(Hkey));
    if (keys == NULL)
    {
      HtsTiffPageFree(&t);
      return H_MSG_FAIL;
    }
    if (HtsStoreImage(proc_handle, t.chans, t.nch, t.width, t.height,
                      &keys[0]) != H_MSG_OK)
    {
      free(keys);
      return HTS_ERR_FILE_NOT_FOUND;
    }
    *out = keys;
    *count = 1;
    return H_MSG_OK;
  }
#endif

  fclose(fp);
  return HTS_ERR_FILE_NOT_FOUND;
}

/* Single image form, used by the 'File' frame grabber: a multi page file
   yields its first page and the rest are released. */
Herror HtsDecodeImageFile(Hproc_handle proc_handle, char const* name,
                          Hkey* out)
{
  Hkey* keys = NULL;
  int   n    = 0;
  int   k;

  if (out == NULL)
    return H_MSG_FAIL;
  *out = NULL;
  if (HtsDecodeImageFilePages(proc_handle, name, &keys, &n) != H_MSG_OK)
    return HTS_ERR_FILE_NOT_FOUND;
  if (n <= 0)
  {
    free(keys);
    return HTS_ERR_FILE_NOT_FOUND;
  }
  *out = keys[0];
  for (k = 1; k < n; k++)
    if (keys[k] != NULL)
      DBDelObject(proc_handle, keys[k]);
  free(keys);
  return H_MSG_OK;
}

/* read_image(Image : : FileName : )
 *
 * FileName may be a tuple, and the result is then one object per name, in
 * order.  Measured on the shipped hrun: four names give count_obj = 4, two
 * identical names give 2, an empty tuple gives 0 components and no error, and
 * one missing name fails the whole call with #5200 without publishing anything.
 */
void HtsOpReadImage(Hproc_handle proc_handle)
{
  HProcInstance* p        = (HProcInstance*)proc_handle;
  HProcParam*    nameslot = NULL;
  Hkey*          keys     = NULL;
  INT4_8         nkeys    = 0;
  INT4_8         cap      = 0;
  INT4_8         n        = 0;
  INT4_8         i;

  {
    HProcParam** arr =
        (HProcParam**)*(void**)((void*)((unsigned char*)p->ctx +
                                        HPROC_CTX_IN_CTRL_BASE));

    if (arr != NULL)
      nameslot = arr[0];
  }
  n = (nameslot != NULL) ? nameslot->num : 0;
  {
    char const* dbg = getenv("HTS_READIMAGE_ENTRY_DBG");

    if (dbg != NULL && dbg[0] != '\0')
    {
      FILE* f = fopen(dbg, "a");

      if (f != NULL)
      {
        fprintf(f, "ri enter slot=%p n=%lld cap=%lld type=%d flags=0x%x value.p=%p elem.p=%p\n",
                (void*)nameslot, (long long)n,
                nameslot != NULL ? (long long)nameslot->capacity : -1LL,
                nameslot != NULL ? nameslot->type : -1,
                nameslot != NULL ? (unsigned)nameslot->flags : 0,
                nameslot != NULL ? nameslot->value.p : NULL,
                nameslot != NULL ? nameslot->elem.p : NULL);
        fclose(f);
      }
    }
  }

  /* One name can hold several images (a multi page TIFF), so the published
     array grows as files are decoded instead of being sized from the name
     count. */
  keys = NULL;
  nkeys = 0;
  cap = 0;
  for (i = 0; i < n; i++)
  {
    char name[1024];
    char const* raw = HtsElemString(nameslot, i);

    name[0] = 0;
    if (raw != NULL)
      snprintf(name, sizeof name, "%s", raw);
    {
      char const* dbg = getenv("HTS_READIMAGE_DBG");

      if (dbg != NULL && dbg[0] != '\0')
      {
        FILE* f = fopen(dbg, "a");

        if (f != NULL)
        {
          fprintf(f, "ri n=%lld cap=%lld type=%d flags=0x%x value.p=%p elem.p=%p raw=[%s]\n",
                  (long long)nameslot->num, (long long)nameslot->capacity,
                  (int)nameslot->type, (unsigned)nameslot->flags,
                  nameslot->value.p, nameslot->elem.p,
                  raw != NULL ? raw : "(null)");
          if (nameslot->capacity == 0)
          {
            fprintf(f, "   value.p text=[");
            __try
            {
              fprintf(f, "%.80s", (char const*)nameslot->value.p);
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
              fprintf(f, "<unreadable>");
            }
            fprintf(f, "]\n");
          }
          fclose(f);
        }
      }
    }
    {
      Hkey* pages = NULL;
      int   np = 0;
      int   q;

      if (name[0] == 0 ||
          HtsDecodeImageFilePages(proc_handle, name, &pages, &np) != H_MSG_OK)
      {
        INT4_8 m;

        for (m = 0; m < nkeys; m++)
          if (keys[m] != NULL)
            DBDelObject(proc_handle, keys[m]);
        free(keys);
        HProcFail(proc_handle, HTS_ERR_FILE_NOT_FOUND);
        return;
      }
      if (nkeys + (INT4_8)np > cap)
      {
        INT4_8 ncap = (cap == 0) ? 8 : cap * 2;
        Hkey*  nb;

        while (ncap < nkeys + (INT4_8)np)
          ncap *= 2;
        nb = (Hkey*)realloc(keys, (size_t)ncap * sizeof(Hkey));
        if (nb == NULL)
        {
          for (q = 0; q < np; q++)
            if (pages[q] != NULL)
              DBDelObject(proc_handle, pages[q]);
          free(pages);
          for (q = 0; q < nkeys; q++)
            if (keys[q] != NULL)
              DBDelObject(proc_handle, keys[q]);
          free(keys);
          HProcFail(proc_handle, H_MSG_FAIL);
          return;
        }
        keys = nb;
        cap = ncap;
      }
      for (q = 0; q < np; q++)
        keys[nkeys++] = pages[q];
      free(pages);
    }
  }
  {
    Herror pub = HProcSetOutObjKeys(proc_handle, 1, keys, nkeys);
    char const* dbg = getenv("HTS_READIMAGE_DBG");

    if (dbg != NULL && dbg[0] != '\0')
    {
      FILE* f = fopen(dbg, "a");

      if (f != NULL)
      {
        fprintf(f, "ri publish n=%lld rc=%d key0=%p\n", (long long)nkeys,
                (int)pub, (void*)(n > 0 ? keys[0] : NULL));
        fclose(f);
      }
    }
    if (pub != H_MSG_OK)
      HProcFail(proc_handle, H_MSG_FAIL);
  }
  free(keys);
}

/* ---- access_channel(MultiChannelImage : Image : Channel : ) @1135 ------- */

/* HalconLite stores one channel per image object, so the only valid request is
   channel 1, which hands back a reference to the same object.  HDevelop asks
   for it while it decides how to display a region of interest. */
/* access_channel(Image : Image : Channel : )
 *
 * Answers channel `Channel` (1 based) of the input image as a single channel
 * object with the same domain.  Measured with bin/hrun.exe on brycecanyon1.png:
 * the three channels answer 114 / 197 / 241 at (0,0) where the multi channel
 * get_grayval answers [114,197,241], and channel 4 answers 9003 Undefined gray
 * values rather than a wrong-type error.  The variable window of the front end
 * walks the channels this way to build its previews, so answering only channel
 * 1 made every colour preview show a question mark. */
void HtsOpAccessChannel(Hproc_handle proc_handle)
{
  HProcInstance* p      = (HProcInstance*)proc_handle;
  HProcParam*    ch_par = HtsInCtrl(proc_handle, 0);
  Hkey           src;
  Hkey           out = NULL;
  INT4_8         ch;
  INT4_8         nch;

  if (ch_par == NULL || ch_par->num < 1)
  {
    HProcFail(proc_handle, H_ERR_WIT);
    return;
  }
  src = HProcInObjHandle(p->ctx, 1);
  if (src == NULL)
  {
    HProcFail(proc_handle, 4051);
    return;
  }
  ch = HtsElemLong(ch_par, 0);
  nch = HProcInObjChannelCount(proc_handle, 1);
  if (ch < 1 || ch > nch)
  {
    HProcFail(proc_handle, H_ERR_UNDI);
    return;
  }
  if (HProcStoreObjImageChannel(proc_handle, 1, (int)ch - 1, &out) != H_MSG_OK)
  {
    HProcFail(proc_handle, H_ERR_UNDI);
    return;
  }
  if (HProcSetOutObjHandle(proc_handle, 1, out) != H_MSG_OK)
    DBObjectRelease(proc_handle, out);
}
