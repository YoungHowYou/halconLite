/* bmp.c -- uncompressed BMP decoding for read_image.
 *
 * HALCON's own write_image emits 24 bit BGR rows bottom up with 4 byte row
 * padding (see HtsWriteBmp in writeimage.c); read_image accepts the same
 * family:
 *
 *   8 bit indexed  -> 3 channels, except when every palette entry is grey,
 *                     which collapses to ONE channel holding that grey value
 *   24 bit BGR     -> 3 channels
 *  32 bit BGRA     -> 3 channels (the alpha plane is dropped)
 *
 * Rows are walked with fseek per row so a 90 MB source does not have to be
 * resident at once. A negative DIB height (top-down file) is accepted too.
 * Compressed variants (BI_RLE8/BI_RLE4/BI_BITFIELDS) are rejected with the
 * usual #5200 instead of being decoded wrongly.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"
#include "hproc_internal.h"

#define HTS_ERR_FILE_NOT_FOUND 5200

static unsigned HtsBmpU16(unsigned char const* p)
{
  return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

static unsigned long HtsBmpU32(unsigned char const* p)
{
  return (unsigned long)p[0] | ((unsigned long)p[1] << 8) |
         ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

Herror HtsReadBmpFile(FILE* fp, Himage** chans, int* nch_out, int* width_out,
                      int* height_out)
{
  unsigned char hdr[14];
  unsigned char dib[128];
  unsigned char palette[256][4];
  unsigned char* row = NULL;
  unsigned long  dataofs;
  unsigned       bpp, compression;
  long           width, height, stride, x, y;
  int            nch, k;
  bool           grey_palette = true;
  Herror         err = H_MSG_OK;

  if (chans == NULL || nch_out == NULL || width_out == NULL ||
      height_out == NULL)
    return H_MSG_FAIL;
  chans[0] = chans[1] = chans[2] = NULL;
  *nch_out = 0;
  *width_out = 0;
  *height_out = 0;

  if (fread(hdr, 1, sizeof hdr, fp) != sizeof hdr ||
      hdr[0] != 'B' || hdr[1] != 'M')
    return HTS_ERR_FILE_NOT_FOUND;
  dataofs = HtsBmpU32(hdr + 10);

  if (fread(dib, 1, 4, fp) != 4)
    return HTS_ERR_FILE_NOT_FOUND;
  {
    unsigned long size = HtsBmpU32(dib);

    if (size < 16 || size > sizeof dib)
      return HTS_ERR_FILE_NOT_FOUND;
    if (fread(dib + 4, 1, size - 4, fp) != size - 4)
      return HTS_ERR_FILE_NOT_FOUND;
  }

  width       = (long)HtsBmpU32(dib + 4);
  height      = (long)HtsBmpU32(dib + 8);
  bpp         = HtsBmpU16(dib + 14);
  compression = HtsBmpU32(dib + 16);
  if (width <= 0 || height == 0 || (bpp != 8 && bpp != 24 && bpp != 32) ||
      compression != 0)
    return HTS_ERR_FILE_NOT_FOUND;

  if (bpp == 8)
  {
    unsigned long used = HtsBmpU32(dib + 32);
    unsigned long num = used != 0 ? used : 256;

    if (num > 256)
      return HTS_ERR_FILE_NOT_FOUND;
    if (fread(palette, 1, num * 4, fp) != num * 4)
      return HTS_ERR_FILE_NOT_FOUND;
    for (k = 0; k < (int)num; k++)
      if (palette[k][0] != palette[k][1] || palette[k][0] != palette[k][2])
        grey_palette = false;
    nch = grey_palette ? 1 : 3;
  }
  else
    nch = 3;

  for (k = 0; k < nch; k++)
  {
    chans[k] = HtsImageAlloc(BYTE_IMAGE, (int)width,
                             (int)(height < 0 ? -height : height));
    if (chans[k] == NULL)
    {
      for (k = 0; k < nch; k++)
        if (chans[k] != NULL)
          HtsImageFree(chans[k]);
      return H_MSG_FAIL;
    }
  }

  stride = ((width * (long)(bpp / 8)) + 3) & ~3L;
  row    = (unsigned char*)malloc((size_t)stride);
  if (row == NULL)
  {
    for (k = 0; k < nch; k++)
      HtsImageFree(chans[k]);
    return H_MSG_FAIL;
  }

  for (y = 0; y < (height < 0 ? -height : height) && err == H_MSG_OK; y++)
  {
    long srcy = height > 0 ? height - 1 - y : y;

    if (fseek(fp, (long)dataofs + srcy * stride, SEEK_SET) != 0 ||
        fread(row, 1, (size_t)stride, fp) != (size_t)stride)
    {
      err = HTS_ERR_FILE_NOT_FOUND;
      break;
    }
    if (bpp == 8)
    {
      for (x = 0; x < width; x++)
      {
        unsigned char v = row[x];

        if (nch == 1)
          chans[0]->pixel.b[y * width + x] =
              grey_palette ? palette[v][0] : v;
        else
        {
          chans[0]->pixel.b[y * width + x] = palette[v][2];
          chans[1]->pixel.b[y * width + x] = palette[v][1];
          chans[2]->pixel.b[y * width + x] = palette[v][0];
        }
      }
    }
    else
    {
      int bytes = bpp / 8;

      for (x = 0; x < width; x++)
      {
        chans[2]->pixel.b[y * width + x] = row[x * bytes + 0];
        chans[1]->pixel.b[y * width + x] = row[x * bytes + 1];
        chans[0]->pixel.b[y * width + x] = row[x * bytes + 2];
      }
    }
  }

  free(row);
  if (err != H_MSG_OK)
  {
    for (k = 0; k < nch; k++)
      HtsImageFree(chans[k]);
    return err;
  }
  *nch_out = nch;
  *width_out = (int)width;
  *height_out = (int)(height < 0 ? -height : height);
  return H_MSG_OK;
}
