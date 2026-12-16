/*****************************************************************************
 * windowpro.c -- T_ interface binding: the window operators (halconc.dll)
 *****************************************************************************
 *
 * hdevelop.exe reaches the window layer ONLY through these T_ operators: its
 * imports from halcon.dll contain no IO* function at all (142 imports, none of
 * them IO*), while it imports 776 functions from halconc.dll including
 * T_open_window, T_disp_obj, T_set_window_param and T_dump_window_image.
 *
 * Until now every one of these was an empty stub in
 * source/interfaces/C/generated/stubs.c answering H_MSG_FAIL (5), so
 * dev_open_window failed and every later dev_display reported 5100 "Wrong
 * (logical) window number".  The binding below follows the shipped shape
 * already used by T_gen_image_const / T_threshold in regionpro.c and
 * algopro.c: HcPreCall -> HcStoreIO / HcStoreICT -> CCallHProc ->
 * HcStoreOO / HcStoreOCT -> HcPostCall.
 *
 *****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "HalconC.h"

#include "cproc_params.h"

/* Diagnostic hook for the CLI binding layer: set HTS_HCEXPORT_LOG to a file
 * path and every call into an Hc* entry point is appended.  This is what shows
 * which non-operator export hdevelop uses right before it gives up. */
void HtsExportHit(char const* name)
{
  static char const* lp;
  static int initialized;
  FILE*       f;

  if (!initialized)
  {
    lp = getenv("HTS_HCEXPORT_LOG");
    initialized = 1;
  }
  if (lp == NULL || lp[0] == 0)
    return;
  f = fopen(lp, "a");
  if (f == NULL)
    return;
  fprintf(f, "%s\n", name);
  fclose(f);
}

/* Diagnostic hook for the generated placeholders: set HTS_STUB_LOG to a file
 * path and every unimplemented operator that hdevelop touches is appended. */
void HtsStubHit(char const* name)
{
  char const* lp = getenv("HTS_STUB_LOG");
  FILE*       f;

  if (lp == NULL || lp[0] == 0)
    return;
  f = fopen(lp, "a");
  if (f == NULL)
    return;
  fprintf(f, "%s\n", name);
  fclose(f);
}

#define HTS_ICT(par, t) \
  if (err == H_MSG_OK)  \
    err = HcStoreICT(proc, par, t)
#define HTS_IO(par, o) \
  if (err == H_MSG_OK) \
    err = HcStoreIO(proc, par, o)
#define HTS_RUN() \
  if (err == H_MSG_OK) \
    err = CCallHProc(proc)
#define HTS_TAIL()                       \
  {                                      \
    HcPostCall(proc, err);               \
    return err;                          \
  }
#define HTS_TAIL_OCT(par, t)             \
  {                                      \
    err = HcStoreOCT(proc, par, t, err); \
    HcPostCall(proc, err);               \
    return err;                          \
  }
#define HTS_TAIL_OO(par, o)             \
  {                                     \
    err = HcStoreOO(proc, par, o, err); \
    HcPostCall(proc, err);              \
    return err;                         \
  }
#define HTS_HEAD(opid)                    \
  Hproc_handle proc = NULL;               \
  Herror       err;                       \
                                          \
  err = HcPreCall(opid, &proc);           \
  if (err != H_MSG_OK)                    \
    return err

/* CLIStoreOCT does not copy: it hands the caller the slot the operator wrote
 * into, so the caller tuple has to be bound to that slot BEFORE CCallHProc
 * (see CLIStoreOCT in source/hlib/base/clistore.c and the same dance in
 * T_get_operator_name).  Without this the operator writes into a context slot
 * of its own and the caller's tuple stays empty -- which is exactly what
 * happened first: T_open_window answered 2 but the handle tuple came back with
 * type 0 and num 0. */
static void HtsWinBindOut(Hproc_handle proc, int par, Htuple* tup)
{
  HProcContext* ctx = ((HProcInstance*)proc)->ctx;
  Hctuple*      slot;

  if (tup != NULL)
    slot = (Hctuple*)tup;
  else
    slot = HProcOutParamSlot(ctx, par);
  HProcOutCtrlPtrs(ctx)[par] = slot;
  slot->val.type = UNDEF_PAR;
  slot->num      = 0;
  slot->capacity = 0;
  slot->flags    = 0;
  slot->elem.cpar = &slot->val;
  *HProcInitOcBits(ctx) |= 1u << par;
}

#define HTS_OUT(par, t)                                          \
  if (err == H_MSG_OK)                                           \
  {                                                              \
    HtsWinBindOut(proc, par, (Htuple*)(t));          \
  }

/* Diagnostic: set HTS_WIN_LOG to a path to record every window open attempt
   with its result and the handle element count. */
static void HtsWinLog(char const* what, Herror err, Htuple const* t)
{
  char const* lp = getenv("HTS_WIN_LOG");
  FILE*       f;

  if (lp == NULL || lp[0] == 0)
    return;
  f = fopen(lp, "a");
  if (f == NULL)
    return;
  fprintf(f, "%s err=%d num=%lld type=%d\n", what, (int)err,
          t != NULL ? (long long)t->num : -1, t != NULL ? (int)t->val.type : -1);
  fclose(f);
}

/* ---- opening and closing ------------------------------------------------ */

Herror T_open_window(const Htuple Row, const Htuple Column, const Htuple Width,
                     const Htuple Height, const Htuple FatherWindow,
                     const Htuple Mode, const Htuple Machine,
                     Htuple* WindowHandle)
{
  HTS_HEAD(1178);
  HTS_ICT(0, &Row);
  HTS_ICT(1, &Column);
  HTS_ICT(2, &Width);
  HTS_ICT(3, &Height);
  HTS_ICT(4, &FatherWindow);
  HTS_ICT(5, &Mode);
  HTS_ICT(6, &Machine);
  HTS_OUT(0, WindowHandle);
  HTS_RUN();
  HtsWinLog("open_window", err, WindowHandle);
  HTS_TAIL_OCT(0, WindowHandle);
}

Herror T_open_textwindow(const Htuple Row, const Htuple Column,
                         const Htuple Width, const Htuple Height,
                         const Htuple BorderWidth, const Htuple BorderColor,
                         const Htuple BackgroundColor,
                         const Htuple FatherWindow, const Htuple Mode,
                         const Htuple Machine, Htuple* WindowHandle)
{
  HTS_HEAD(1179);
  HTS_ICT(0, &Row);
  HTS_ICT(1, &Column);
  HTS_ICT(2, &Width);
  HTS_ICT(3, &Height);
  HTS_ICT(4, &BorderWidth);
  HTS_ICT(5, &BorderColor);
  HTS_ICT(6, &BackgroundColor);
  HTS_ICT(7, &FatherWindow);
  HTS_ICT(8, &Mode);
  HTS_ICT(9, &Machine);
  HTS_OUT(0, WindowHandle);
  HTS_RUN();
  HTS_TAIL_OCT(0, WindowHandle);
}

Herror T_clear_window(const Htuple WindowHandle)
{
  HTS_HEAD(1188);
  HTS_ICT(0, &WindowHandle);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_close_window(const Htuple WindowHandle)
{
  HTS_HEAD(1187);
  HTS_ICT(0, &WindowHandle);
  HTS_RUN();
  HTS_TAIL();
}

/* ---- geometry ----------------------------------------------------------- */

Herror T_set_window_extents(const Htuple WindowHandle, const Htuple Row,
                            const Htuple Column, const Htuple Width,
                            const Htuple Height)
{
  HTS_HEAD(1174);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &Row);
  HTS_ICT(2, &Column);
  HTS_ICT(3, &Width);
  HTS_ICT(4, &Height);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_get_window_extents(const Htuple WindowHandle, Htuple* Row,
                            Htuple* Column, Htuple* Width, Htuple* Height)
{
  HTS_HEAD(1183);
  HTS_ICT(0, &WindowHandle);
  HTS_OUT(0, Row);
  HTS_OUT(1, Column);
  HTS_OUT(2, Width);
  HTS_OUT(3, Height);
  HTS_RUN();
  err = HcStoreOCT(proc, 0, Row, err);
  err = HcStoreOCT(proc, 1, Column, err);
  err = HcStoreOCT(proc, 2, Width, err);
  err = HcStoreOCT(proc, 3, Height, err);
  HTS_TAIL();
}

Herror T_set_part(const Htuple WindowHandle, const Htuple Row1,
                  const Htuple Column1, const Htuple Row2, const Htuple Column2)
{
  HTS_HEAD(1227);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &Row1);
  HTS_ICT(2, &Column1);
  HTS_ICT(3, &Row2);
  HTS_ICT(4, &Column2);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_get_part(const Htuple WindowHandle, Htuple* Row1, Htuple* Column1,
                  Htuple* Row2, Htuple* Column2)
{
  HTS_HEAD(1243);
  HTS_ICT(0, &WindowHandle);
  HTS_OUT(0, Row1);
  HTS_OUT(1, Column1);
  HTS_OUT(2, Row2);
  HTS_OUT(3, Column2);
  HTS_RUN();
  err = HcStoreOCT(proc, 0, Row1, err);
  err = HcStoreOCT(proc, 1, Column1, err);
  err = HcStoreOCT(proc, 2, Row2, err);
  err = HcStoreOCT(proc, 3, Column2, err);
  HTS_TAIL();
}

Herror T_get_window_pointer3(const Htuple WindowHandle, Htuple* ImageRed,
                             Htuple* ImageGreen, Htuple* ImageBlue,
                             Htuple* Width, Htuple* Height)
{
  HTS_HEAD(1182);
  HTS_ICT(0, &WindowHandle);
  HTS_OUT(0, ImageRed);
  HTS_OUT(1, ImageGreen);
  HTS_OUT(2, ImageBlue);
  HTS_OUT(3, Width);
  HTS_OUT(4, Height);
  HTS_RUN();
  err = HcStoreOCT(proc, 0, ImageRed, err);
  err = HcStoreOCT(proc, 1, ImageGreen, err);
  err = HcStoreOCT(proc, 2, ImageBlue, err);
  err = HcStoreOCT(proc, 3, Width, err);
  err = HcStoreOCT(proc, 4, Height, err);
  HTS_TAIL();
}

Herror T_convert_coordinates_window_to_image(const Htuple WindowHandle,
                                             const Htuple RowWindow,
                                             const Htuple ColumnWindow,
                                             Htuple* RowImage,
                                             Htuple* ColumnImage)
{
  HTS_HEAD(2044);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &RowWindow);
  HTS_ICT(2, &ColumnWindow);
  HTS_OUT(0, RowImage);
  HTS_OUT(1, ColumnImage);
  HTS_RUN();
  err = HcStoreOCT(proc, 0, RowImage, err);
  err = HcStoreOCT(proc, 1, ColumnImage, err);
  HTS_TAIL();
}

/* ---- parameters --------------------------------------------------------- */

Herror T_set_window_param(const Htuple WindowHandle, const Htuple Param,
                          const Htuple Value)
{
  HTS_HEAD(1222);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &Param);
  HTS_ICT(2, &Value);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_get_window_param(const Htuple WindowHandle, const Htuple Param,
                          Htuple* Value)
{
  HTS_HEAD(1221);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &Param);
  HTS_OUT(0, Value);
  HTS_RUN();
  HTS_TAIL_OCT(0, Value);
}

Herror T_get_window_type(const Htuple WindowHandle, Htuple* WindowType)
{
  HTS_HEAD(1181);
  HTS_ICT(0, &WindowHandle);
  HTS_OUT(0, WindowType);
  HTS_RUN();
  HTS_TAIL_OCT(0, WindowType);
}

Herror T_set_window_type(const Htuple WindowType)
{
  HTS_HEAD(1173);
  HTS_ICT(0, &WindowType);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_set_window_attr(const Htuple AttributeName, const Htuple AttributeValue)
{
  HTS_HEAD(1176);
  HTS_ICT(0, &AttributeName);
  HTS_ICT(1, &AttributeValue);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_get_window_attr(const Htuple AttributeName, Htuple* AttributeValue)
{
  HTS_HEAD(1175);
  HTS_ICT(0, &AttributeName);
  HTS_OUT(0, AttributeValue);
  HTS_RUN();
  HTS_TAIL_OCT(0, AttributeValue);
}

/* ---- display parameters ------------------------------------------------- */

/* flush_buffer(WindowHandle : : ) -- halconc @0x1800ae9c0.
 *
 *   HcPreCall(2064) -> HcStoreICT(0,WindowHandle) -> CCallHProc -> HcPostCall
 *
 * A buffer window has nothing to flush; the operator only has to accept the
 * handle.  The generated stub answered H_MSG_FAIL, which HDevelop reported for
 * the operator that happened to precede it. */
Herror T_flush_buffer(const Htuple WindowHandle)
{
  HTS_HEAD(2064);
  HTS_ICT(0, &WindowHandle);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_set_color(const Htuple WindowHandle, const Htuple Color)
{
  HTS_HEAD(1238);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &Color);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_set_colored(const Htuple WindowHandle, const Htuple NumberOfColors)
{
  HTS_HEAD(1237);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &NumberOfColors);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_set_draw(const Htuple WindowHandle, const Htuple Mode)
{
  HTS_HEAD(1235);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &Mode);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_set_line_width(const Htuple WindowHandle, const Htuple Width)
{
  HTS_HEAD(1229);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &Width);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_set_paint(const Htuple WindowHandle, const Htuple Mode)
{
  HTS_HEAD(1228);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &Mode);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_set_shape(const Htuple WindowHandle, const Htuple Shape)
{
  HTS_HEAD(1223);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &Shape);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_set_lut(const Htuple WindowHandle, const Htuple LookUpTable)
{
  HTS_HEAD(1290);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &LookUpTable);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_set_tposition(const Htuple WindowHandle, const Htuple Row,
                       const Htuple Column)
{
  HTS_HEAD(1192);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &Row);
  HTS_ICT(2, &Column);
  HTS_RUN();
  HTS_TAIL();
}

/* ---- drawing ------------------------------------------------------------ */

Herror T_disp_obj(const Hobject Object, const Htuple WindowHandle)
{
  HTS_HEAD(1276);
  HTS_IO(1, Object);
  HTS_ICT(0, &WindowHandle);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_disp_region(const Hobject DispRegions, const Htuple WindowHandle)
{
  HTS_HEAD(1262);
  HTS_IO(1, DispRegions);
  HTS_ICT(0, &WindowHandle);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_disp_image(const Hobject Image, const Htuple WindowHandle)
{
  HTS_HEAD(1268);
  HTS_IO(1, Image);
  HTS_ICT(0, &WindowHandle);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_disp_xld(const Hobject XLDObject, const Htuple WindowHandle)
{
  HTS_HEAD(74);
  HTS_IO(1, XLDObject);
  HTS_ICT(0, &WindowHandle);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_disp_text(const Htuple WindowHandle, const Htuple String,
                   const Htuple CoordSystem, const Htuple Row,
                   const Htuple Column, const Htuple Color,
                   const Htuple GenParamName, const Htuple GenParamValue)
{
  HTS_HEAD(2049);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &String);
  HTS_ICT(2, &CoordSystem);
  HTS_ICT(3, &Row);
  HTS_ICT(4, &Column);
  HTS_ICT(5, &Color);
  HTS_ICT(6, &GenParamName);
  HTS_ICT(7, &GenParamValue);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_disp_rectangle1(const Htuple WindowHandle, const Htuple Row1,
                         const Htuple Column1, const Htuple Row2,
                         const Htuple Column2)
{
  HTS_HEAD(1264);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &Row1);
  HTS_ICT(2, &Column1);
  HTS_ICT(3, &Row2);
  HTS_ICT(4, &Column2);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_disp_line(const Htuple WindowHandle, const Htuple Row1,
                   const Htuple Column1, const Htuple Row2,
                   const Htuple Column2)
{
  HTS_HEAD(1266);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &Row1);
  HTS_ICT(2, &Column1);
  HTS_ICT(3, &Row2);
  HTS_ICT(4, &Column2);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_disp_circle(const Htuple WindowHandle, const Htuple Row,
                     const Htuple Column, const Htuple Radius)
{
  HTS_HEAD(1273);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &Row);
  HTS_ICT(2, &Column);
  HTS_ICT(3, &Radius);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_disp_cross(const Htuple WindowHandle, const Htuple Row,
                    const Htuple Column, const Htuple Size, const Htuple Angle)
{
  HTS_HEAD(1267);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &Row);
  HTS_ICT(2, &Column);
  HTS_ICT(3, &Size);
  HTS_ICT(4, &Angle);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_disp_arrow(const Htuple WindowHandle, const Htuple Row1,
                    const Htuple Column1, const Htuple Row2,
                    const Htuple Column2, const Htuple Size)
{
  HTS_HEAD(1274);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &Row1);
  HTS_ICT(2, &Column1);
  HTS_ICT(3, &Row2);
  HTS_ICT(4, &Column2);
  HTS_ICT(5, &Size);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_write_string(const Htuple WindowHandle, const Htuple String)
{
  HTS_HEAD(1190);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &String);
  HTS_RUN();
  HTS_TAIL();
}

/* ---- dumping ------------------------------------------------------------ */

Herror T_dump_window_image(Hobject* Image, const Htuple WindowHandle)
{
  HTS_HEAD(1184);
  HTS_ICT(0, &WindowHandle);
  HTS_RUN();
  HTS_TAIL_OO(1, Image);
}

Herror T_dump_window(const Htuple WindowHandle, const Htuple Device,
                     const Htuple FileName)
{
  HTS_HEAD(1185);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &Device);
  HTS_ICT(2, &FileName);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_update_window_pose(const Htuple WindowHandle, const Htuple LastRow,
                            const Htuple LastCol, const Htuple CurrentRow,
                            const Htuple CurrentCol, const Htuple Mode)
{
  HTS_HEAD(1167);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &LastRow);
  HTS_ICT(2, &LastCol);
  HTS_ICT(3, &CurrentRow);
  HTS_ICT(4, &CurrentCol);
  HTS_ICT(5, &Mode);
  HTS_RUN();
  HTS_TAIL();
}

/* Diagnostic: HTS_CBI_LOG records every T_call_halcon_by_id stage that does
   not answer 2, together with the operator id. */
static void HtsCbiLog(int id, char const* stage, Herror err)
{
  char const* lp = getenv("HTS_CBI_LOG");
  FILE*       f;

  if (lp == NULL || lp[0] == 0)
    return;
  if (err == H_MSG_OK && strcmp(stage, "pre") != 0)
    return;
  f = fopen(lp, "a");
  if (f == NULL)
    return;
  fprintf(f, "cbi id=%d stage=%s err=%d\n", id, stage, (int)err);
  fclose(f);
}

/* Diagnostic: HTS_CBI_RET also records the early outs of T_call_halcon_by_id. */
static void HtsCbiRet(int id, int err, int ret, char const* stage)
{
  char const* lp = getenv("HTS_CBI_RET");
  FILE*       f;

  if (lp == NULL || lp[0] == 0)
    return;
  f = fopen(lp, "a");
  if (f == NULL)
    return;
  fprintf(f, "by_id id=%d err=%d ret=%d stage=%s\n", id, err, ret, stage);
  fclose(f);
}

/* T_call_halcon_by_id -- halconc @0x1800064c0.  The generic entry HDevelop uses to
   run any operator: the id plus flat arrays of the object and control parameters.
   The parameter counts come from the same metadata get_param_num answers, so no
   signature is duplicated here.  Slots are 1-based on the object side, matching
   the shipped body.  Returning H_MSG_FAIL from a stub here made every operator
   HDevelop ran report HALCON 5 (measured with read_image in
   dump_window_data.hdev). */
Herror T_call_halcon_by_id(int id, Hobject const in_objs[], Hobject out_objs[],
                           Htuple const in_ctrls[], Htuple out_ctrls[])
{
  Hproc_handle  proc = NULL;
  HProcContext* ctx;
  Herror        err;
  int           n;
  int           i;

  if (!HOpIdIsValid(id))
  {
    HtsCbiRet(id, 0, 7007, "bad-id");
    return 7007; /* wrong operator id, as the shipped body answers */
  }
  err = HcPreCall(id, &proc);
  if (err != H_MSG_OK)
  {
    HtsCbiLog(id, "pre", err);
    return err;
  }

  n = HOIGet_NumInpObjPar(id);
  for (i = 0; i < n && err == H_MSG_OK; i++)
    {
      err = HcStoreIO(proc, i + 1, in_objs != NULL ? in_objs[i] : NULL);
      HtsCbiLog(id, "storeio", err);
    }

  n = HOIGet_NumInpCtrlPar(id);
  for (i = 0; i < n && err == H_MSG_OK; i++)
    {
      err = HcStoreICTEnc(proc, i, in_ctrls != NULL ? &in_ctrls[i] : NULL);
      HtsCbiLog(id, "storeict", err);
    }

  if (err == H_MSG_OK)
  {
    ctx = ((HProcInstance*)proc)->ctx;
    n = HOIGet_NumOutpCtrlPar(id);
    for (i = 0; i < n; i++)
    {
      Hctuple* slot = (out_ctrls != NULL) ? (Hctuple*)&out_ctrls[i]
                                         : HProcOutParamSlot(ctx, i);

      HProcOutCtrlPtrs(ctx)[i] = slot;
      slot->val.type = UNDEF_PAR;
      slot->num = 0;
      slot->capacity = 0;
      slot->flags = 0;
      slot->elem.cpar = &slot->val;
      *HProcInitOcBits(ctx) |= 1u << i;
    }
    err = CCallHProc(proc);
    HtsCbiLog(id, "exec", err);
  }

  n = HOIGet_NumOutpObjPar(id);
  for (i = 0; i < n; i++)
  {
    Hobject o = NULL;

    err = HcStoreOO(proc, i + 1, &o, err);
    HtsCbiLog(id, "storeoo", err);
    if (out_objs != NULL)
      out_objs[i] = o;
  }

  n = HOIGet_NumOutpCtrlPar(id);
  for (i = 0; i < n; i++)
  {
    /* Control output slots are 0-based (unlike the 1-based object slots):
       the shipped body stores output i with par=i, and the init bit cleared
       inside CLIStoreOCTEnc is 1<<i.  A 1-based par here leaves bit 0 set
       and the first control output never reaches the caller (measured with
       hdevenginecpp running get_image_size: shipped stores par=0,1). */
    err = HcStoreOCTEnc(proc, i,
                        out_ctrls != NULL ? &out_ctrls[i] : NULL, err);
    HtsCbiLog(id, "storeoct", err);
  }

  /* The shipped body returns what HcPostCall answers, not err: HcPostCall folds
     the HDeleteHProc result into its answer, and HDevelop takes that value as
     the operator result. */
  {
    Herror fin = HcPostCall(proc, err);
    (void)HtsCbiRet;
    char const* lp = getenv("HTS_CBI_RET");

    if (lp != NULL && lp[0] != 0)
    {
      FILE* f = fopen(lp, "a");

      if (f != NULL)
      {
        fprintf(f, "by_id id=%d err=%d ret=%d\n", id, (int)err, (int)fin);
        fclose(f);
      }
    }
    return fin;
  }
}

/* read_image @halconc -- the plain C entry HDevelop uses when it runs a program.
   Same three steps T_call_halcon_by_id performs for one operator: store the
   control input (0-based), run, then fetch the output object (1-based).
   Object slots are 1-based and control slots 0-based, which is how the shipped
   bodies are written. */
Herror read_image(Hobject *Image, const char *FileName)
{
  Hproc_handle proc = NULL;
  Htuple       name = HCTUPLE_INITIALIZER;
  Herror       err;

  if (Image == NULL || FileName == NULL)
    return H_MSG_FAIL;
  *Image = NULL;
  {
    char const* lp = getenv("HTS_PLAIN_LOG");

    if (lp != NULL && lp[0] != 0)
    {
      FILE* f = fopen(lp, "a");

      if (f != NULL)
      {
        fprintf(f, "plain read_image [%s]\n", FileName);
        fclose(f);
      }
    }
  }
  F_create_tuple_s(&name, FileName);
  err = HcPreCall(1652, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &name);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  if (err == H_MSG_OK)
    err = HcStoreOO(proc, 1, Image, err);
  {
    char const* lp = getenv("HTS_PLAIN_LOG");

    if (lp != NULL && lp[0] != 0)
    {
      FILE* f = fopen(lp, "a");

      if (f != NULL)
      {
        fprintf(f, "plain read_image rc=%d obj=%p\n", (int)err, (void*)*Image);
        fclose(f);
      }
    }
  }
  HcPostCall(proc, err);
  F_destroy_tuple(&name);
  return err;
}

/* Bind one output control slot so an operator body can write into the
   caller's Htuple.  The same three steps T_call_halcon_by_id performs. */
static void HtsBindOutCtrl(Hproc_handle proc, int par, Htuple* out)
{
  HProcContext* ctx = ((HProcInstance*)proc)->ctx;
  Hctuple*      slot = (out != NULL) ? (Hctuple*)(void*)out
                                     : HProcOutParamSlot(ctx, par);

  HProcOutCtrlPtrs(ctx)[par] = slot;
  slot->val.type = UNDEF_PAR;
  slot->num = 0;
  slot->capacity = 0;
  slot->flags = 0;
  slot->elem.cpar = &slot->val;
  *HProcInitOcBits(ctx) |= 1u << par;
}

/* count_obj @halconc -- objects in, one control out.  HDevelop calls it right
   after read_image to check how many objects came back, so the generated
   placeholder made read_image look like it had failed with HALCON 5. */
Herror count_obj(const Hobject Objects, Hlong *Number)
{
  Hproc_handle proc = NULL;
  Herror       err;

  if (Number == NULL)
    return H_MSG_FAIL;
  *Number = 0;
  err = HcPreCall(592, &proc);
  if (err == H_MSG_OK)
    err = HcStoreIO(proc, 1, Objects);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, NULL);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCL(proc, 0, Number, err);
  {
    char const* lp = getenv("HTS_CBI_RET");

    if (lp != NULL && lp[0] != 0)
    {
      FILE* f = fopen(lp, "a");

      if (f != NULL)
      {
        fprintf(f, "count_obj ret=%d num=%lld\n", (int)err,
                Number != NULL ? (long long)*Number : -1LL);
        fclose(f);
      }
    }
  }
  HcPostCall(proc, err);
  return err;
}

/* gen_empty_obj @halconc -- no input, one object out. */
Herror gen_empty_obj(Hobject *EmptyObject)
{
  Hproc_handle proc = NULL;
  Herror       err;

  if (EmptyObject == NULL)
    return H_MSG_FAIL;
  *EmptyObject = NULL;
  err = HcPreCall(617, &proc);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  if (err == H_MSG_OK)
    err = HcStoreOO(proc, 1, EmptyObject, err);
  HcPostCall(proc, err);
  return err;
}

/* T_get_extended_error_info -- halconc.  Three control outputs and no input.
   HDevelop asks for it after running an operator, so the generated stub made
   the previous operator look like it had answered 5. */
Herror T_get_extended_error_info(Htuple *OperatorName, Htuple *ErrorCode,
                                 Htuple *ErrorMessage)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(344, &proc);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, OperatorName);
    HtsBindOutCtrl(proc, 1, ErrorCode);
    HtsBindOutCtrl(proc, 2, ErrorMessage);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, OperatorName, err);
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 1, ErrorCode, err);
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 2, ErrorMessage, err);
  return HcPostCall(proc, err);
}

/* T_get_param_names -- halconc.  One control input, four control outputs.
   HDevelop calls it for every line while it analyses a program; the generated
   stub answered H_MSG_FAIL and that 5 stayed in HDevelop's error state, which
   is what it later reported against read_image. */
Herror T_get_param_names(const Htuple OperatorName, Htuple *InpObjPar,
                         Htuple *OutpObjPar, Htuple *InpCtrlPar,
                         Htuple *OutpCtrlPar)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(1113, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &OperatorName);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, InpObjPar);
    HtsBindOutCtrl(proc, 1, OutpObjPar);
    HtsBindOutCtrl(proc, 2, InpCtrlPar);
    HtsBindOutCtrl(proc, 3, OutpCtrlPar);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, InpObjPar, err);
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 1, OutpObjPar, err);
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 2, InpCtrlPar, err);
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 3, OutpCtrlPar, err);
  return HcPostCall(proc, err);
}

/* set_window_type / set_window_attr -- plain C entries with no output.  Their
   placeholders also contributed the stale 5. */
Herror set_window_type(const char *WindowType)
{
  Hproc_handle proc = NULL;
  Herror       err;
  Htuple       t = HCTUPLE_INITIALIZER;

  if (WindowType == NULL)
    return H_MSG_FAIL;
  F_create_tuple_s(&t, WindowType);
  err = HcPreCall(1173, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &t);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  F_destroy_tuple(&t);
  return HcPostCall(proc, err);
}

/* clear_obj @halconc -- one object in, nothing out.  HDevelop uses it while
   running a program; the placeholder contributed another stale H_MSG_FAIL. */
Herror clear_obj(const Hobject Objects)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(585, &proc);
  if (err == H_MSG_OK)
    err = HcStoreIO(proc, 1, Objects);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  return HcPostCall(proc, err);
}


/* ---- plain C bridging for the remaining T_ entries HDevelop calls ------ */

/* T_get_param_info -- halconc opid 1115: 3 control in, 1 control out. */
Herror T_get_param_info(const Htuple OperatorName, const Htuple ParamName, const Htuple Slot, Htuple *Information)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(1115, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &OperatorName);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &ParamName);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Slot);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Information);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Information, err);
  return HcPostCall(proc, err);
}

/* T_query_color -- halconc opid 1259: 1 control in, 1 control out. */
Herror T_query_color(const Htuple WindowHandle, Htuple *Colors)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(1259, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &WindowHandle);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Colors);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Colors, err);
  return HcPostCall(proc, err);
}

/* T_get_rgb -- halconc opid 1240: 1 control in, 3 control out. */
Herror T_get_rgb(const Htuple WindowHandle, Htuple *Red, Htuple *Green, Htuple *Blue)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(1240, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &WindowHandle);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Red);
    HtsBindOutCtrl(proc, 1, Green);
    HtsBindOutCtrl(proc, 2, Blue);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Red, err);
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 1, Green, err);
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 2, Blue, err);
  return HcPostCall(proc, err);
}

/* T_query_shape -- halconc opid 1252: 0 control in, 1 control out. */
Herror T_query_shape(Htuple *DisplayShape)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(1252, &proc);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, DisplayShape);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, DisplayShape, err);
  return HcPostCall(proc, err);
}

/* T_query_lut -- halconc opid 1286: 1 control in, 1 control out. */
Herror T_query_lut(const Htuple WindowHandle, Htuple *LookUpTable)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(1286, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &WindowHandle);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, LookUpTable);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, LookUpTable, err);
  return HcPostCall(proc, err);
}

/* T_get_chapter_info -- halconc opid 1118: 1 control in, 1 control out. */
Herror T_get_chapter_info(const Htuple Chapter, Htuple *Info)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(1118, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Chapter);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Info);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Info, err);
  return HcPostCall(proc, err);
}

/* T_get_operator_info -- halconc opid 1114: 2 control in, 1 control out. */
Herror T_get_operator_info(const Htuple OperatorName, const Htuple Slot, Htuple *Information)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(1114, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &OperatorName);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Slot);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Information);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Information, err);
  return HcPostCall(proc, err);
}

/* get_operator_info -- classic char* form of opid 1114, same body the shipped
   halconc wraps around HcPreCall(0x45a): string inputs, string output buffer.
   HDevelop's codemodel calls this directly (HenProcedure.cpp) and treats any
   return other than H_MSG_OK as a broken operator db, so a stub returning
   H_MSG_FAIL surfaces as an "unexpected exception" dialog at shutdown. */
Herror get_operator_info(const char *OperatorName, const char *Slot, char *Information)
{
  Hproc_handle proc = NULL;
  Htuple       info;
  Herror       err;

  memset(&info, 0, sizeof(info));
  err = HcPreCall(1114, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICS(proc, 0, OperatorName);
  if (err == H_MSG_OK)
    err = HcStoreICS(proc, 1, Slot);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, &info);
    err = CCallHProc(proc);
  }
  err = HcStoreOCSEnc(proc, 0, Information, err);
  return HcPostCall(proc, err);
}

/* T_tuple_regexp_test -- halconc opid 111: 2 control in, 1 control out. */
Herror T_tuple_regexp_test(const Htuple Data, const Htuple Expression, Htuple *NumMatches)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(111, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Data);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Expression);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, NumMatches);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, NumMatches, err);
  return HcPostCall(proc, err);
}

/* T_list_files -- halconc opid 1637: 2 control in, 1 control out. */
Herror T_list_files(const Htuple Directory, const Htuple Options, Htuple *Files)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(1637, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Directory);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Options);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Files);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Files, err);
  return HcPostCall(proc, err);
}

/* T_tuple_sort -- halconc opid 132: 1 control in, 1 control out. */
Herror T_tuple_sort(const Htuple Tuple, Htuple *Sorted)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(132, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Sorted);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Sorted, err);
  return HcPostCall(proc, err);
}

/* set_window_attr -- plain C: two strings in, nothing out. */
Herror set_window_attr(const char *AttributeName, const char *AttributeValue)
{
  Hproc_handle proc = NULL;
  Herror       err;
  Htuple       a = HCTUPLE_INITIALIZER;
  Htuple       v = HCTUPLE_INITIALIZER;

  if (AttributeName == NULL || AttributeValue == NULL)
    return H_MSG_FAIL;
  F_create_tuple_s(&a, AttributeName);
  F_create_tuple_s(&v, AttributeValue);
  err = HcPreCall(1176, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &a);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &v);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  F_destroy_tuple(&a);
  F_destroy_tuple(&v);
  return HcPostCall(proc, err);
}

/* get_param_info -- plain C: three strings in, one string out. */
Herror get_param_info(const char *OperatorName, const char *ParamName,
                      const char *Slot, char *Information)
{
  Hproc_handle proc = NULL;
  Herror       err;
  Htuple       a = HCTUPLE_INITIALIZER;
  Htuple       b = HCTUPLE_INITIALIZER;
  Htuple       c = HCTUPLE_INITIALIZER;
  Htuple       out = HCTUPLE_INITIALIZER;

  if (OperatorName == NULL || ParamName == NULL || Slot == NULL || Information == NULL)
    return H_MSG_FAIL;
  Information[0] = 0;
  F_create_tuple_s(&a, OperatorName);
  F_create_tuple_s(&b, ParamName);
  F_create_tuple_s(&c, Slot);
  err = HcPreCall(1115, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &a);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &b);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &c);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, &out);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
  {
    char const* s = NULL;

    err = HcStoreOCTEnc(proc, 0, &out, err);
    if (err == H_MSG_OK && out.num > 0 && out.elem.s != NULL && out.elem.s[0] != NULL)
    {
      s = out.elem.s[0];
      strncpy(Information, s, 255);
      Information[255] = 0;
    }
  }
  F_destroy_tuple(&a);
  F_destroy_tuple(&b);
  F_destroy_tuple(&c);
  return HcPostCall(proc, err);
}

/* T_file_exists -- halconc opid 1639. */
Herror T_file_exists(const Htuple FileName, Htuple *FileExists)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(1639, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &FileName);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, FileExists);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, FileExists, err);
  return HcPostCall(proc, err);
}

/* T_set_rgb -- halconc opid 1224. */
Herror T_set_rgb(const Htuple WindowHandle, const Htuple Red, const Htuple Green, const Htuple Blue)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(1224, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &WindowHandle);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Red);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &Green);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 3, &Blue);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  return HcPostCall(proc, err);
}

/* T_tuple_sqrt -- halconc opid 210. */
Herror T_tuple_sqrt(const Htuple T, Htuple *Sqrt)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(210, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Sqrt);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Sqrt, err);
  return HcPostCall(proc, err);
}

/* T_tuple_rad -- halconc opid 200. */
Herror T_tuple_rad(const Htuple Deg, Htuple *Rad)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(200, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Deg);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Rad);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Rad, err);
  return HcPostCall(proc, err);
}

/* T_set_content_update_callback -- halconc opid 2089. */
Herror T_set_content_update_callback(const Htuple WindowHandle, const Htuple CallbackFunction, const Htuple CallbackContext)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2089, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &WindowHandle);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &CallbackFunction);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &CallbackContext);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  return HcPostCall(proc, err);
}

/* T_tuple_add -- halconc opid 216.  HDevelop evaluates program expressions through
   these, so a placeholder here aborts any script with arithmetic. */
/* tuple_select(Tuple, Index : : : Selected) -- opid 142.
 *
 * HDevelop builds `Row[i]` as a tuple_select, so a placeholder here makes the
 * loop in dump_window_data.hdev die on the second set_tposition with
 * "internal operation error 22000 ... in operation 'select'". */
/* tuple_sem_type(T : : : SemType) -- opid 2138.  The body lives in
 * hlib/tuple/tuple_str.c; only the binding was missing, which made HDevelop
 * answer 'Operator failed (FAIL)' while it inspected the results. */
Herror T_tuple_sem_type(const Htuple T, Htuple *SemType)
{
  HTS_HEAD(2138);
  HTS_ICT(0, &T);
  HTS_OUT(0, SemType);
  HTS_RUN();
  HTS_TAIL_OCT(0, SemType);
}

Herror T_tuple_select(const Htuple Tuple, const Htuple Index, Htuple *Selected)
{
  HTS_HEAD(142);
  HTS_ICT(0, &Tuple);
  HTS_ICT(1, &Index);
  HTS_OUT(0, Selected);
  HTS_RUN();
  HTS_TAIL_OCT(0, Selected);
}

Herror T_tuple_add(const Htuple S1, const Htuple S2, Htuple *Sum)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(216, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &S1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &S2);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Sum);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Sum, err);
  return HcPostCall(proc, err);
}

/* T_tuple_sub -- halconc opid 215.  HDevelop evaluates program expressions through
   these, so a placeholder here aborts any script with arithmetic. */
Herror T_tuple_sub(const Htuple D1, const Htuple D2, Htuple *Diff)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(215, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &D1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &D2);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Diff);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Diff, err);
  return HcPostCall(proc, err);
}

/* T_tuple_mult -- halconc opid 214.  HDevelop evaluates program expressions through
   these, so a placeholder here aborts any script with arithmetic. */
Herror T_tuple_mult(const Htuple P1, const Htuple P2, Htuple *Prod)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(214, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &P1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &P2);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Prod);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Prod, err);
  return HcPostCall(proc, err);
}

/* T_tuple_div -- halconc opid 213.  HDevelop evaluates program expressions through
   these, so a placeholder here aborts any script with arithmetic. */
Herror T_tuple_div(const Htuple Q1, const Htuple Q2, Htuple *Quot)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(213, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Q1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Q2);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Quot);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Quot, err);
  return HcPostCall(proc, err);
}

/* T_tuple_pow -- halconc opid 193.  HDevelop evaluates program expressions through
   these, so a placeholder here aborts any script with arithmetic. */
Herror T_tuple_pow(const Htuple T1, const Htuple T2, Htuple *Pow)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(193, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Pow);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Pow, err);
  return HcPostCall(proc, err);
}

/* T_tuple_int -- halconc opid 186.  HDevelop evaluates program expressions through
   these, so a placeholder here aborts any script with arithmetic. */
Herror T_tuple_int(const Htuple T, Htuple *Int)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(186, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Int);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Int, err);
  return HcPostCall(proc, err);
}

/* T_tuple_type -- halconc opid 108.  HDevelop evaluates program expressions through
   these, so a placeholder here aborts any script with arithmetic. */
Herror T_tuple_type(const Htuple T, Htuple *Type)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(108, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Type);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Type, err);
  return HcPostCall(proc, err);
}

/* T_tuple_log -- halconc opid 195.  HDevelop evaluates program expressions through
   these, so a placeholder here aborts any script with arithmetic. */
Herror T_tuple_log(const Htuple T, Htuple *Log)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(195, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Log);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Log, err);
  return HcPostCall(proc, err);
}

/* T_tuple_constant -- halconc opid 2285.  HDevelop evaluates program expressions through
   these, so a placeholder here aborts any script with arithmetic. */
Herror T_tuple_constant(const Htuple Name, Htuple *Value)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2285, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Name);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Value);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Value, err);
  return HcPostCall(proc, err);
}

/* T_set_contour_style -- halconc opid 2173.  HDevelop evaluates program expressions through
   these, so a placeholder here aborts any script with arithmetic. */
Herror T_set_contour_style(const Htuple WindowHandle, const Htuple Style)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(2173, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &WindowHandle);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Style);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  return HcPostCall(proc, err);
}

/* T_get_image_pointer1 -- halconc opid 625: one object in, four control out.
   This was the last placeholder HDevelop still hit while running a script. */
Herror T_get_image_pointer1(const Hobject Image, Htuple *Pointer, Htuple *Type,
                            Htuple *Width, Htuple *Height)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(625, &proc);
  if (err == H_MSG_OK)
    err = HcStoreIO(proc, 1, Image);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Pointer);
    HtsBindOutCtrl(proc, 1, Type);
    HtsBindOutCtrl(proc, 2, Width);
    HtsBindOutCtrl(proc, 3, Height);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Pointer, err);
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 1, Type, err);
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 2, Width, err);
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 3, Height, err);
  return HcPostCall(proc, err);
}

/* T_get_image_pointer3 -- halconc opid 624: the three component planes plus
   type and size, one value per object.
 *
 * HDevelop calls the *plain* prototype while it wraps an image into its own
 * widget, and that prototype was still a generated placeholder answering
 * H_MSG_FAIL -- which the IDE reported as "Operator failed (FAIL) 5 / error
 * while displaying graphical objects" as soon as the object parameter held
 * more than one object (a single object goes through get_image_pointer1). */
Herror T_get_image_pointer3(const Hobject ImageRGB, Htuple* PointerRed,
                            Htuple* PointerGreen, Htuple* PointerBlue,
                            Htuple* Type, Htuple* Width, Htuple* Height)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(624, &proc);
  if (err == H_MSG_OK)
    err = HcStoreIO(proc, 1, ImageRGB);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, PointerRed);
    HtsBindOutCtrl(proc, 1, PointerGreen);
    HtsBindOutCtrl(proc, 2, PointerBlue);
    HtsBindOutCtrl(proc, 3, Type);
    HtsBindOutCtrl(proc, 4, Width);
    HtsBindOutCtrl(proc, 5, Height);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, PointerRed, err);
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 1, PointerGreen, err);
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 2, PointerBlue, err);
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 3, Type, err);
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 4, Width, err);
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 5, Height, err);
  return HcPostCall(proc, err);
}

/* send_mouse_down_event / drag / up / double_click (2082..2085)
 *
 * HDevelop feeds every mouse event of its graphics widget through these.  The
 * operator bodies already push the event onto the window queue (that is what
 * get_mbutton consumes); what was missing was this C wrapper layer, so hdevelop
 * called the generated placeholder and the select tool never saw a click. */
Herror T_send_mouse_double_click_event(const Htuple WindowHandle, const Htuple Row,
                                       const Htuple Column, const Htuple Button,
                                       Htuple* Processed)
{
  HTS_HEAD(2082);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &Row);
  HTS_ICT(2, &Column);
  HTS_ICT(3, &Button);
  HTS_OUT(0, Processed);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_send_mouse_down_event(const Htuple WindowHandle, const Htuple Row,
                               const Htuple Column, const Htuple Button,
                               Htuple* Processed)
{
  HTS_HEAD(2083);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &Row);
  HTS_ICT(2, &Column);
  HTS_ICT(3, &Button);
  HTS_OUT(0, Processed);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_send_mouse_drag_event(const Htuple WindowHandle, const Htuple Row,
                               const Htuple Column, const Htuple Button,
                               Htuple* Processed)
{
  HTS_HEAD(2084);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &Row);
  HTS_ICT(2, &Column);
  HTS_ICT(3, &Button);
  HTS_OUT(0, Processed);
  HTS_RUN();
  HTS_TAIL();
}

Herror T_send_mouse_up_event(const Htuple WindowHandle, const Htuple Row,
                             const Htuple Column, const Htuple Button,
                             Htuple* Processed)
{
  HTS_HEAD(2085);
  HTS_ICT(0, &WindowHandle);
  HTS_ICT(1, &Row);
  HTS_ICT(2, &Column);
  HTS_ICT(3, &Button);
  HTS_OUT(0, Processed);
  HTS_RUN();
  HTS_TAIL();
}

/* T_tuple_concat (halconc opid 134) and T_tuple_insert (138).
 *
 * HDevelop builds every literal tuple such as [60,200,340,60] out of these two
 * while it compiles a program line.  Both were still generated placeholders,
 * so the concatenation failed and the call reached the operator with a one
 * element tuple: gen_contour_polygon_xld then produced a single point contour
 * and the graphics window showed nothing.  Note this is invisible from the
 * script engine, which builds tuples itself, so only the IDE was affected. */
Herror T_tuple_concat(const Htuple T1, const Htuple T2, Htuple *Concat)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(134, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &T1);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &T2);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Concat);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Concat, err);
  return HcPostCall(proc, err);
}

Herror T_tuple_insert(const Htuple Tuple, const Htuple Index,
                      const Htuple InsertTuple, Htuple *Extended)
{
  Hproc_handle proc = NULL;
  Herror       err;

  err = HcPreCall(138, &proc);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 0, &Tuple);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 1, &Index);
  if (err == H_MSG_OK)
    err = HcStoreICT(proc, 2, &InsertTuple);
  if (err == H_MSG_OK)
  {
    HtsBindOutCtrl(proc, 0, Extended);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
    err = HcStoreOCTEnc(proc, 0, Extended, err);
  return HcPostCall(proc, err);
}
