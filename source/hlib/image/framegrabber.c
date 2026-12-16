
/*****************************************************************************
 * framegrabber.c -- the 'File' image acquisition interface
 *****************************************************************************
 *
 * The shipped runtime implements open_framegrabber as a dispatcher over
 * hAcq*.dll backends selected by the Name parameter.  Only the 'File' backend
 * is reproducible here: it reads image files (or a .seq sequence description)
 * from disk instead of talking to a camera, which is exactly what the shipped
 * examples/hdevengine procedures use:
 *
 *   open_framegrabber ('File', 1, 1, 0, 0, 0, 0, 'default', -1, 'default',
 *                      -1, 'default', 'fin.seq', 'default', -1, -1, AcqHandle)
 *   grab_image (Image, AcqHandle)
 *
 * Parameters, in the documented order:
 *   1 Name 2 HorResolution 3 VerResolution 4 ImageWidth 5 ImageHeight
 *   6 StartRow 7 StartCol 8 Field 9 BitsPerChannel 10 ColorSpace 11 Generic
 *   12 ExternalTrigger 13 CameraType 14 Device 15 Port 16 LineIn
 *
 * Only Name ('File') and CameraType are interpreted.  CameraType names the
 * image to acquire: with a ".seq" suffix it is a sequence description read one
 * base name per line, otherwise it is a single image.  Both are looked up in
 * the same directories read_image uses, and grab_image then decodes through
 * the read_image code so the pixel handling is identical.
 *
 * A sequence wraps around, so grab_image keeps answering images forever; that
 * matches the shipped examples, which grab in a loop over a short sequence.
 *
 *****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Halcon.h"

#include "objparam.h"
#include "imgbase.h"
#include "tuple_op.h"
#include "handle.h"

#define HTS_ERR_FILE_NOT_FOUND 5200 /* 0x1450 */

#define HTS_FG_MAX_NAMES 512
#define HTS_FG_NAME_SIZE 96

typedef struct
{
  int  count;
  int  current;
  char names[HTS_FG_MAX_NAMES][HTS_FG_NAME_SIZE];
} HtsFgFile;

/* ---- directory search, kept in step with read_image ---------------------- */

static void HtsFgAppendDir(char* out, size_t size, char const* dir)
{
  size_t      len;
  char const* p;

  if (dir == NULL || dir[0] == '\0')
    return;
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
    snprintf(out + len, size - len, "%s", dir);
}

static char const* HtsFgImageDirs(void)
{
  static char dirs[1024];
  static bool ready = false;
  char const* env;
  char const* root;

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
      HtsFgAppendDir(dirs, sizeof(dirs), at);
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
    HtsFgAppendDir(dirs, sizeof(dirs), buf);
  }
  HtsFgAppendDir(dirs, sizeof(dirs), ".");
  ready = true;
  return dirs;
}

/* Open a sequence description the way read_image opens an image: an explicit
   path is tried literally first, then every image directory. */
static FILE* HtsFgOpenFile(char const* name, char* resolved, size_t size)
{
  char const* dirs = HtsFgImageDirs();
  char        work[1024];
  char*       at;
  FILE*       fp;
  char const* p;
  bool        has_path = false;

  for (p = name; *p != '\0'; p++)
    if (*p == '\\' || *p == '/' || *p == ':')
      has_path = true;
  if (has_path)
  {
    fp = fopen(name, "rb");
    if (fp != NULL)
    {
      snprintf(resolved, size, "%s", name);
      return fp;
    }
  }
  snprintf(work, sizeof(work), "%s", dirs);
  at = work;
  while (at != NULL && *at != '\0')
  {
    char* end = strchr(at, ';');
    char  buf[1400];

    if (end != NULL)
      *end = '\0';
    snprintf(buf, sizeof(buf), "%s/%s", at, name);
    fp = fopen(buf, "rb");
    if (fp != NULL)
    {
      snprintf(resolved, size, "%s", buf);
      return fp;
    }
    if (end == NULL)
      break;
    *end = ';';
    at   = end + 1;
  }
  return NULL;
}

/* ---- sequence description ------------------------------------------------ */

static void HtsFgTrim(char* s)
{
  char* p = s;
  size_t n;

  while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
    p++;
  if (p != s)
    memmove(s, p, strlen(p) + 1);
  n = strlen(s);
  while (n > 0)
  {
    char c = s[n - 1];

    if (c != ' ' && c != '\t' && c != '\r' && c != '\n')
      break;
    s[--n] = '\0';
  }
}

static bool HtsFgHasSuffix(char const* s, char const* suffix)
{
  size_t a = strlen(s);
  size_t b = strlen(suffix);

  if (b > a)
    return false;
  return _stricmp(s + a - b, suffix) == 0;
}

/* Fill `fg` from the CameraType parameter. Returns false when the description
   cannot be read. */
static bool HtsFgLoad(HtsFgFile* fg, char const* camera)
{
  fg->count   = 0;
  fg->current = 0;
  if (camera == NULL || camera[0] == '\0')
    return false;

  if (!HtsFgHasSuffix(camera, ".seq"))
  {
    /* A name carrying no extension may still name a sequence: the shipped
       backend tries "<name>.seq" first and only then treats the name as a
       single image. exec_extproc passes "fin" while the file is fin.seq, and
       answering 5200 there aborted the example. */
    const char* dot = strrchr(camera, '.');

    if (dot == NULL || strchr(dot, '\\') != NULL || strchr(dot, '/') != NULL)
    {
      char  probe[1200];
      char  resolved[1400];
      FILE* fp;

      snprintf(probe, sizeof(probe), "%s.seq", camera);
      fp = HtsFgOpenFile(probe, resolved, sizeof(resolved));
      if (fp != NULL)
      {
        fclose(fp);
        return HtsFgLoad(fg, probe);
      }
    }
    snprintf(fg->names[0], HTS_FG_NAME_SIZE, "%s", camera);
    fg->count = 1;
    return true;
  }
  {
    char  resolved[1400];
    FILE* fp = HtsFgOpenFile(camera, resolved, sizeof(resolved));
    char  line[512];

    if (fp == NULL)
      return false;
    while (fg->count < HTS_FG_MAX_NAMES && fgets(line, sizeof(line), fp) != NULL)
    {
      HtsFgTrim(line);
      if (line[0] == '\0' || line[0] == '#')
        continue;
      snprintf(fg->names[fg->count], HTS_FG_NAME_SIZE, "%s", line);
      fg->count++;
    }
    fclose(fp);
  }
  return fg->count > 0;
}

/* ---- operators ----------------------------------------------------------- */

/* open_framegrabber (2031) */
void HtsOpOpenFramegrabber(Hproc_handle proc_handle)
{
  HProcParam* name_slot   = HtsInCtrl(proc_handle, 0);
  HProcParam* camera_slot = HtsInCtrl(proc_handle, 12);
  char        name[128];
  char        camera[1024];
  HtsFgFile*  fg;
  HtsHandle*  handle;

  name[0]   = '\0';
  camera[0] = '\0';
  if (name_slot != NULL && name_slot->num > 0 && HtsElemIsString(name_slot, 0))
  {
    char const* s = HtsElemString(name_slot, 0);

    if (s != NULL)
      snprintf(name, sizeof(name), "%s", s);
  }
  if (camera_slot != NULL && camera_slot->num > 0 &&
      HtsElemIsString(camera_slot, 0))
  {
    char const* s = HtsElemString(camera_slot, 0);

    if (s != NULL)
      snprintf(camera, sizeof(camera), "%s", s);
  }
  /* Only the file backend exists here; any other name is refused the way the
     shipped runtime refuses a backend it cannot load. */
  if (_stricmp(name, "File") != 0)
  {
    HProcFail(proc_handle, 5201 /* cannot open the image acquisition device */);
    return;
  }
  fg = (HtsFgFile*)calloc(1, sizeof(HtsFgFile));
  if (fg == NULL)
  {
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  if (!HtsFgLoad(fg, camera))
  {
    free(fg);
    HProcFail(proc_handle, HTS_ERR_FILE_NOT_FOUND);
    return;
  }
  handle = HtsHandleNew(HTS_HANDLE_FRAMEGRABBER, "framegrabber", "framegrabber",
                        fg);
  if (handle == NULL)
  {
    free(fg);
    HProcFail(proc_handle, H_MSG_FAIL);
    return;
  }
  {
    void* value = handle;

    HtsOutOwnedHandles(proc_handle, 0, &value, 1);
  }
}

/* grab_image (2027): Image : : AcqHandle */
void HtsOpGrabImage(Hproc_handle proc_handle)
{
  HProcParam* slot   = HtsInCtrl(proc_handle, 0);
  HtsOutElem* elems  = NULL;
  INT4_8      n      = 0;
  HtsHandle*  handle = NULL;
  HtsFgFile*  fg;
  char        name[1400];
  Hkey        key = NULL;

  if (slot != NULL)
  {
    elems = HtsInElems(slot, &n);
    if (elems != NULL && n > 0 && elems[0].kind == 3)
      handle = HtsHandleLookup(elems[0].h);
  }
  if (elems != NULL)
    free(elems);
  fg = (HtsFgFile*)(handle != NULL ? HtsHandleData(handle, HTS_HANDLE_FRAMEGRABBER)
                                   : NULL);
  if (fg == NULL || fg->count <= 0)
  {
    HProcFail(proc_handle, 5202 /* invalid image acquisition handle */);
    return;
  }
  /* A sequence entry names an image relative to the image directories, not to
     the directory holding the .seq file: fin.seq says "fin1" and ecc200.seq
     says "datacode/ecc200/ecc200_disturbed_001". Handing the entry over
     unchanged lets the read_image lookup add the extension and search the
     directories, which is exactly how the shipped backend resolves it. */
  snprintf(name, sizeof(name), "%s", fg->names[fg->current]);
  fg->current = (fg->current + 1) % fg->count;

  if (HtsDecodeImageFile(proc_handle, name, &key) != H_MSG_OK || key == NULL)
  {
    HProcFail(proc_handle, HTS_ERR_FILE_NOT_FOUND);
    return;
  }
  if (HProcSetOutObjKeys(proc_handle, 1, &key, 1) != H_MSG_OK)
    HProcFail(proc_handle, H_MSG_FAIL);
}

/* close_framegrabber (2030): : : AcqHandle */
void HtsOpCloseFramegrabber(Hproc_handle proc_handle)
{
  HProcParam* slot  = HtsInCtrl(proc_handle, 0);
  HtsOutElem* elems = NULL;
  INT4_8      n     = 0;

  if (slot == NULL)
    return;
  elems = HtsInElems(slot, &n);
  if (elems != NULL)
  {
    INT4_8 i;

    for (i = 0; i < n; i++)
      if (elems[i].kind == 3)
      {
        HtsHandle* handle = HtsHandleLookup(elems[i].h);

        if (handle != NULL)
          HtsHandleReleaseHandle(handle);
      }
    free(elems);
  }
}
