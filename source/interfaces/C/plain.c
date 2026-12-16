/*****************************************************************************
 * plain.c -- the scalar parameter C entry points HDevelop runs a program with
 *****************************************************************************
 *
 * hdevelop does not use the T_* (HTuple) layer while it executes a program: it
 * calls the plain C prototypes, e.g.
 *
 *   Herror count_obj(const Hobject Objects, Hlong* Number);
 *   Herror get_obj_class(const Hobject Object, char* Class);
 *
 * The generated placeholders for those answered H_MSG_FAIL, and HDevelop
 * attributed that failure to the operator that happened to precede the check --
 * which is why read_image reported "Operator failed (FAIL) 5" while the
 * operator itself had already published its image successfully.
 *
 * Every body here is a thin scalar-to-HTtuple shim over the T_* implementation.
 * Where the T_* body is still a placeholder the shim talks to the dispatch
 * entry directly; the opid comes from operator_cname.c.
 *
 * read_image / count_obj / clear_obj already have their plain bodies in
 * windowpro.c.
 *
 *****************************************************************************/

#include <string.h>

#include "Halcon.h"
#include "HalconC.h"
#include "HProto.h"

#include "hproc_internal.h"
#include "objparam.h"
#include "cproc_params.h"

extern Herror CCallHProc(Hproc_handle proc_handle);

/* ---- Htuple element access ---------------------------------------------- */

static Hcpar const* HtsPlainElem(Htuple const* t, INT4_8 i)
{
  if (t == NULL || i < 0 || i >= t->num)
    return NULL;
  if (t->val.type == MIXED_PAR)
    return (t->elem.cpar != NULL) ? &t->elem.cpar[i] : NULL;
  return &t->val;
}

static double HtsPlainD(Htuple const* t, INT4_8 i)
{
  Hcpar const* e = HtsPlainElem(t, i);

  if (e == NULL)
    return 0.0;
  return (e->type == LONG_PAR) ? (double)e->par.l : e->par.d;
}

static Hlong HtsPlainL(Htuple const* t, INT4_8 i)
{
  Hcpar const* e = HtsPlainElem(t, i);

  if (e == NULL)
    return 0;
  return (e->type == DOUBLE_PAR) ? (Hlong)e->par.d : e->par.l;
}

static char const* HtsPlainS(Htuple const* t, INT4_8 i)
{
  Hcpar const* e = HtsPlainElem(t, i);

  return (e != NULL && e->type == STRING_PAR && e->par.s != NULL) ? e->par.s
                                                                  : "";
}

static void HtsPlainSetS(char* out, Htuple const* t)
{
  if (out != NULL)
    strcpy(out, HtsPlainS(t, 0));
}

/* Bind output control slot `par` to a caller supplied tuple, exactly like
   HcInitOCT does for the T_* layer. */
static void HtsPlainBind(Hproc_handle proc, int par, Htuple* out)
{
  HProcContext* ctx  = ((HProcInstance*)proc)->ctx;
  Hctuple*      slot = (out != NULL) ? (Hctuple*)(void*)out
                                     : HProcOutParamSlot(ctx, par);

  HProcOutCtrlPtrs(ctx)[par] = slot;
  slot->val.type = UNDEF_PAR;
  slot->num      = 0;
  slot->capacity = 0;
  slot->flags    = 0;
  slot->elem.cpar = &slot->val;
  *HProcInitOcBits(ctx) |= 1u << par;
}

/* ---- object producing operators ----------------------------------------- */

Herror get_image_size(const Hobject Image, Hlong* Width, Hlong* Height)
{
  Htuple w = HCTUPLE_INITIALIZER;
  Htuple h = HCTUPLE_INITIALIZER;
  Herror err;

  if (Width == NULL || Height == NULL)
    return H_MSG_FAIL;
  *Width  = 0;
  *Height = 0;
  err = T_get_image_size(Image, &w, &h);
  if (err == H_MSG_OK)
  {
    *Width  = HtsPlainL(&w, 0);
    *Height = HtsPlainL(&h, 0);
  }
  F_destroy_tuple(&w);
  F_destroy_tuple(&h);
  return err;
}

Herror threshold(const Hobject Image, Hobject* Region, double MinGray,
                 double MaxGray)
{
  Htuple mn = HCTUPLE_INITIALIZER;
  Htuple mx = HCTUPLE_INITIALIZER;
  Herror err;

  F_create_tuple_d(&mn, MinGray);
  F_create_tuple_d(&mx, MaxGray);
  err = T_threshold(Image, Region, mn, mx);
  F_destroy_tuple(&mn);
  F_destroy_tuple(&mx);
  return err;
}

Herror connection(const Hobject Region, Hobject* ConnectedRegions)
{
  return T_connection(Region, ConnectedRegions);
}

Herror select_shape(const Hobject Regions, Hobject* SelectedRegions,
                    const char* Features, const char* Operation, double Min,
                    double Max)
{
  Htuple f  = HCTUPLE_INITIALIZER;
  Htuple o  = HCTUPLE_INITIALIZER;
  Htuple mn = HCTUPLE_INITIALIZER;
  Htuple mx = HCTUPLE_INITIALIZER;
  Herror err;

  if (Features == NULL || Operation == NULL)
    return H_MSG_FAIL;
  F_create_tuple_s(&f, Features);
  F_create_tuple_s(&o, Operation);
  F_create_tuple_d(&mn, Min);
  F_create_tuple_d(&mx, Max);
  err = T_select_shape(Regions, SelectedRegions, f, o, mn, mx);
  F_destroy_tuple(&f);
  F_destroy_tuple(&o);
  F_destroy_tuple(&mn);
  F_destroy_tuple(&mx);
  return err;
}

/* gen_contour_region_xld(Regions : Contours : Mode : ) -- opid 70.
   T_gen_contour_region_xld is still a generated placeholder, so this binds the
   call itself; the operator body HtsOpGenContourRegionXld is registered for
   opid 70. */
Herror gen_contour_region_xld(const Hobject Regions, Hobject* Contours,
                              const char* Mode)
{
  Hproc_handle proc = NULL;
  Htuple       mode = HCTUPLE_INITIALIZER;
  Herror       err;

  if (Contours == NULL || Mode == NULL)
    return H_MSG_FAIL;
  *Contours = NULL;
  F_create_tuple_s(&mode, Mode);
  err = HcPreCall(70, &proc);
  if (err == H_MSG_OK)
    err = HcStoreIO(proc, 1, Regions);
  if (err == H_MSG_OK)
    err = HcStoreICTEnc(proc, 0, &mode);
  if (err == H_MSG_OK)
    err = CCallHProc(proc);
  if (err == H_MSG_OK)
    err = HcStoreOO(proc, 1, Contours, err);
  HcPostCall(proc, err);
  F_destroy_tuple(&mode);
  return err;
}

/* area_center_xld(XLD : : : Area, Row, Column, PointOrder) -- opid 1687. */
Herror area_center_xld(const Hobject XLD, double* Area, double* Row,
                       double* Column, char* PointOrder)
{
  Hproc_handle proc = NULL;
  Htuple       a = HCTUPLE_INITIALIZER;
  Htuple       r = HCTUPLE_INITIALIZER;
  Htuple       c = HCTUPLE_INITIALIZER;
  Htuple       po = HCTUPLE_INITIALIZER;
  Herror       err;

  err = HcPreCall(1687, &proc);
  if (err == H_MSG_OK)
    err = HcStoreIO(proc, 1, XLD);
  if (err == H_MSG_OK)
  {
    HtsPlainBind(proc, 0, &a);
    HtsPlainBind(proc, 1, &r);
    HtsPlainBind(proc, 2, &c);
    HtsPlainBind(proc, 3, &po);
    err = CCallHProc(proc);
  }
  if (err == H_MSG_OK)
  {
    if (Area != NULL)
      *Area = HtsPlainD(&a, 0);
    if (Row != NULL)
      *Row = HtsPlainD(&r, 0);
    if (Column != NULL)
      *Column = HtsPlainD(&c, 0);
    HtsPlainSetS(PointOrder, &po);
  }
  HcPostCall(proc, err);
  F_destroy_tuple(&a);
  F_destroy_tuple(&r);
  F_destroy_tuple(&c);
  F_destroy_tuple(&po);
  return err;
}

Herror get_obj_class(const Hobject Object, char* Class)
{
  Htuple cls = HCTUPLE_INITIALIZER;
  Herror err;

  if (Class == NULL)
    return H_MSG_FAIL;
  Class[0] = 0;
  err = T_get_obj_class(Object, &cls);
  if (err == H_MSG_OK)
    HtsPlainSetS(Class, &cls);
  F_destroy_tuple(&cls);
  return err;
}

/* ---- window operators ---------------------------------------------------- */

Herror open_window(Hlong Row, Hlong Column, Hlong Width, Hlong Height,
                   Hlong FatherWindow, const char* Mode, const char* Machine,
                   Hlong* WindowHandle)
{
  Htuple r, c, w, h, f, m, mc;
  Htuple wh = HCTUPLE_INITIALIZER;
  Herror err;

  if (Mode == NULL || Machine == NULL || WindowHandle == NULL)
    return H_MSG_FAIL;
  *WindowHandle = 0;
  F_create_tuple_i(&r, Row);
  F_create_tuple_i(&c, Column);
  F_create_tuple_i(&w, Width);
  F_create_tuple_i(&h, Height);
  F_create_tuple_i(&f, FatherWindow);
  F_create_tuple_s(&m, Mode);
  F_create_tuple_s(&mc, Machine);
  err = T_open_window(r, c, w, h, f, m, mc, &wh);
  F_destroy_tuple(&r);
  F_destroy_tuple(&c);
  F_destroy_tuple(&w);
  F_destroy_tuple(&h);
  F_destroy_tuple(&f);
  F_destroy_tuple(&m);
  F_destroy_tuple(&mc);
  if (err == H_MSG_OK)
    *WindowHandle = HtsPlainL(&wh, 0);
  F_destroy_tuple(&wh);
  return err;
}

Herror close_window(Hlong WindowHandle)
{
  Htuple wh = HCTUPLE_INITIALIZER;
  Herror err;

  F_create_tuple_i(&wh, WindowHandle);
  err = T_close_window(wh);
  F_destroy_tuple(&wh);
  return err;
}

Herror flush_buffer(Hlong WindowHandle)
{
  Htuple wh = HCTUPLE_INITIALIZER;
  Herror err;

  F_create_tuple_i(&wh, WindowHandle);
  err = T_flush_buffer(wh);
  F_destroy_tuple(&wh);
  return err;
}

Herror set_color(Hlong WindowHandle, const char* Color)
{
  Htuple wh = HCTUPLE_INITIALIZER;
  Htuple col = HCTUPLE_INITIALIZER;
  Herror err;

  if (Color == NULL)
    return H_MSG_FAIL;
  F_create_tuple_i(&wh, WindowHandle);
  F_create_tuple_s(&col, Color);
  err = T_set_color(wh, col);
  F_destroy_tuple(&wh);
  F_destroy_tuple(&col);
  return err;
}

Herror set_colored(Hlong WindowHandle, Hlong NumberOfColors)
{
  Htuple wh = HCTUPLE_INITIALIZER;
  Htuple n  = HCTUPLE_INITIALIZER;
  Herror err;

  F_create_tuple_i(&wh, WindowHandle);
  F_create_tuple_i(&n, NumberOfColors);
  err = T_set_colored(wh, n);
  F_destroy_tuple(&wh);
  F_destroy_tuple(&n);
  return err;
}

Herror set_tposition(Hlong WindowHandle, Hlong Row, Hlong Column)
{
  Htuple wh = HCTUPLE_INITIALIZER;
  Htuple r  = HCTUPLE_INITIALIZER;
  Htuple c  = HCTUPLE_INITIALIZER;
  Herror err;

  F_create_tuple_i(&wh, WindowHandle);
  F_create_tuple_i(&r, Row);
  F_create_tuple_i(&c, Column);
  err = T_set_tposition(wh, r, c);
  F_destroy_tuple(&wh);
  F_destroy_tuple(&r);
  F_destroy_tuple(&c);
  return err;
}

Herror write_string(Hlong WindowHandle, const char* String)
{
  Htuple wh = HCTUPLE_INITIALIZER;
  Htuple s  = HCTUPLE_INITIALIZER;
  Herror err;

  if (String == NULL)
    return H_MSG_FAIL;
  F_create_tuple_i(&wh, WindowHandle);
  F_create_tuple_s(&s, String);
  err = T_write_string(wh, s);
  F_destroy_tuple(&wh);
  F_destroy_tuple(&s);
  return err;
}

Herror disp_obj(const Hobject Object, Hlong WindowHandle)
{
  Htuple wh = HCTUPLE_INITIALIZER;
  Herror err;

  F_create_tuple_i(&wh, WindowHandle);
  err = T_disp_obj(Object, wh);
  F_destroy_tuple(&wh);
  return err;
}

Herror disp_region(const Hobject DispRegions, Hlong WindowHandle)
{
  Htuple wh = HCTUPLE_INITIALIZER;
  Herror err;

  F_create_tuple_i(&wh, WindowHandle);
  err = T_disp_region(DispRegions, wh);
  F_destroy_tuple(&wh);
  return err;
}

Herror disp_image(const Hobject Image, Hlong WindowHandle)
{
  Htuple wh = HCTUPLE_INITIALIZER;
  Herror err;

  F_create_tuple_i(&wh, WindowHandle);
  err = T_disp_image(Image, wh);
  F_destroy_tuple(&wh);
  return err;
}

Herror disp_xld(const Hobject XLDObject, Hlong WindowHandle)
{
  Htuple wh = HCTUPLE_INITIALIZER;
  Herror err;

  F_create_tuple_i(&wh, WindowHandle);
  err = T_disp_xld(XLDObject, wh);
  F_destroy_tuple(&wh);
  return err;
}

Herror dump_window_image(Hobject* Image, Hlong WindowHandle)
{
  Htuple wh = HCTUPLE_INITIALIZER;
  Herror err;

  if (Image == NULL)
    return H_MSG_FAIL;
  *Image = NULL;
  F_create_tuple_i(&wh, WindowHandle);
  err = T_dump_window_image(Image, wh);
  F_destroy_tuple(&wh);
  return err;
}

Herror copy_obj(const Hobject Objects, Hobject* ObjectsSelected, Hlong Index,
                Hlong NumObj)
{
  Htuple idx = HCTUPLE_INITIALIZER;
  Htuple num = HCTUPLE_INITIALIZER;
  Herror err;

  F_create_tuple_i(&idx, Index);
  F_create_tuple_i(&num, NumObj);
  err = T_copy_obj(Objects, ObjectsSelected, idx, num);
  F_destroy_tuple(&idx);
  F_destroy_tuple(&num);
  return err;
}

Herror select_obj(const Hobject Objects, Hobject* ObjectSelected, Hlong Index)
{
  Htuple idx = HCTUPLE_INITIALIZER;
  Herror err;

  F_create_tuple_i(&idx, Index);
  err = T_select_obj(Objects, ObjectSelected, idx);
  F_destroy_tuple(&idx);
  return err;
}

Herror area_center(const Hobject Regions, Hlong* Area, double* Row,
                   double* Column)
{
  Htuple a = HCTUPLE_INITIALIZER;
  Htuple r = HCTUPLE_INITIALIZER;
  Htuple c = HCTUPLE_INITIALIZER;
  Herror err;

  err = T_area_center(Regions, &a, &r, &c);
  if (err == H_MSG_OK)
  {
    if (Area != NULL)
      *Area = HtsPlainL(&a, 0);
    if (Row != NULL)
      *Row = HtsPlainD(&r, 0);
    if (Column != NULL)
      *Column = HtsPlainD(&c, 0);
  }
  F_destroy_tuple(&a);
  F_destroy_tuple(&r);
  F_destroy_tuple(&c);
  return err;
}

Herror get_image_type(const Hobject Image, char* Type)
{
  Htuple t = HCTUPLE_INITIALIZER;
  Herror err;

  if (Type == NULL)
    return H_MSG_FAIL;
  Type[0] = 0;
  err = T_get_image_type(Image, &t);
  if (err == H_MSG_OK)
    HtsPlainSetS(Type, &t);
  F_destroy_tuple(&t);
  return err;
}

Herror count_channels(const Hobject MultiChannelImage, Hlong* Channels)
{
  Htuple t = HCTUPLE_INITIALIZER;
  Herror err;

  if (Channels == NULL)
    return H_MSG_FAIL;
  *Channels = 0;
  err = T_count_channels(MultiChannelImage, &t);
  if (err == H_MSG_OK)
    *Channels = HtsPlainL(&t, 0);
  F_destroy_tuple(&t);
  return err;
}

Herror obj_to_integer(const Hobject Objects, Hlong Index, Hlong Number,
                      Hlong* SurrogateTuple)
{
  Htuple idx  = HCTUPLE_INITIALIZER;
  Htuple num  = HCTUPLE_INITIALIZER;
  Htuple surr = HCTUPLE_INITIALIZER;
  Herror err;

  if (SurrogateTuple == NULL)
    return H_MSG_FAIL;
  *SurrogateTuple = 0;
  F_create_tuple_i(&idx, Index);
  F_create_tuple_i(&num, Number);
  err = T_obj_to_integer(Objects, idx, num, &surr);
  if (err == H_MSG_OK)
    *SurrogateTuple = HtsPlainL(&surr, 0);
  F_destroy_tuple(&idx);
  F_destroy_tuple(&num);
  F_destroy_tuple(&surr);
  return err;
}

Herror test_region_point(const Hobject Regions, Hlong Row, Hlong Column,
                         Hlong* IsInside)
{
  Htuple r  = HCTUPLE_INITIALIZER;
  Htuple c  = HCTUPLE_INITIALIZER;
  Htuple in = HCTUPLE_INITIALIZER;
  Herror err;

  if (IsInside == NULL)
    return H_MSG_FAIL;
  *IsInside = 0;
  F_create_tuple_i(&r, Row);
  F_create_tuple_i(&c, Column);
  err = T_test_region_point(Regions, r, c, &in);
  if (err == H_MSG_OK)
    *IsInside = HtsPlainL(&in, 0);
  F_destroy_tuple(&r);
  F_destroy_tuple(&c);
  F_destroy_tuple(&in);
  return err;
}

Herror access_channel(const Hobject MultiChannelImage, Hobject* Image,
                      Hlong Channel)
{
  Htuple ch = HCTUPLE_INITIALIZER;
  Herror err;

  if (Image == NULL)
    return H_MSG_FAIL;
  *Image = NULL;
  F_create_tuple_i(&ch, Channel);
  err = T_access_channel(MultiChannelImage, Image, ch);
  F_destroy_tuple(&ch);
  return err;
}

Herror smallest_rectangle1_xld(const Hobject XLD, double* Row1,
                               double* Column1, double* Row2, double* Column2)
{
  Htuple r1 = HCTUPLE_INITIALIZER;
  Htuple c1 = HCTUPLE_INITIALIZER;
  Htuple r2 = HCTUPLE_INITIALIZER;
  Htuple c2 = HCTUPLE_INITIALIZER;
  Herror err;

  err = T_smallest_rectangle1_xld(XLD, &r1, &c1, &r2, &c2);
  if (err == H_MSG_OK)
  {
    if (Row1 != NULL)
      *Row1 = HtsPlainD(&r1, 0);
    if (Column1 != NULL)
      *Column1 = HtsPlainD(&c1, 0);
    if (Row2 != NULL)
      *Row2 = HtsPlainD(&r2, 0);
    if (Column2 != NULL)
      *Column2 = HtsPlainD(&c2, 0);
  }
  F_destroy_tuple(&r1);
  F_destroy_tuple(&c1);
  F_destroy_tuple(&r2);
  F_destroy_tuple(&c2);
  return err;
}

Herror get_window_pointer3(Hlong WindowHandle, Hlong* ImageRed,
                           Hlong* ImageGreen, Hlong* ImageBlue, Hlong* Width,
                           Hlong* Height)
{
  Htuple wh = HCTUPLE_INITIALIZER;
  Htuple r  = HCTUPLE_INITIALIZER;
  Htuple g  = HCTUPLE_INITIALIZER;
  Htuple b  = HCTUPLE_INITIALIZER;
  Htuple w  = HCTUPLE_INITIALIZER;
  Htuple h  = HCTUPLE_INITIALIZER;
  Herror err;

  F_create_tuple_i(&wh, WindowHandle);
  err = T_get_window_pointer3(wh, &r, &g, &b, &w, &h);
  if (err == H_MSG_OK)
  {
    if (ImageRed != NULL)
      *ImageRed = HtsPlainL(&r, 0);
    if (ImageGreen != NULL)
      *ImageGreen = HtsPlainL(&g, 0);
    if (ImageBlue != NULL)
      *ImageBlue = HtsPlainL(&b, 0);
    if (Width != NULL)
      *Width = HtsPlainL(&w, 0);
    if (Height != NULL)
      *Height = HtsPlainL(&h, 0);
  }
  F_destroy_tuple(&wh);
  F_destroy_tuple(&r);
  F_destroy_tuple(&g);
  F_destroy_tuple(&b);
  F_destroy_tuple(&w);
  F_destroy_tuple(&h);
  return err;
}

/* dilation_rectangle1 and crop_contours_xld as plain C entry points.
 *
 * The IDE reaches these two through the scalar form while hit-testing a click:
 * it dilates a region so a click beside the boundary still counts and crops the
 * XLD to a small rectangle around the pointer.  The wrappers keep to the same
 * shape as the other plain C entry points above. */
Herror dilation_rectangle1(const Hobject Region, Hobject* RegionDilation,
                           Hlong Width, Hlong Height)
{
  Htuple w, h;
  Herror err;

  F_create_tuple_i(&w, Width);
  F_create_tuple_i(&h, Height);
  err = T_dilation_rectangle1(Region, RegionDilation, w, h);
  F_destroy_tuple(&w);
  F_destroy_tuple(&h);
  return err;
}

Herror crop_contours_xld(const Hobject Contours, Hobject* CroppedContours,
                         double Row1, double Col1, double Row2, double Col2,
                         const char* CloseContours)
{
  Htuple r1, c1, r2, c2, cl;
  Herror err;

  if (CloseContours == NULL) return H_MSG_FAIL;
  F_create_tuple_d(&r1, Row1);
  F_create_tuple_d(&c1, Col1);
  F_create_tuple_d(&r2, Row2);
  F_create_tuple_d(&c2, Col2);
  F_create_tuple_s(&cl, CloseContours);
  err = T_crop_contours_xld(Contours, CroppedContours, r1, c1, r2, c2, cl);
  F_destroy_tuple(&r1);
  F_destroy_tuple(&c1);
  F_destroy_tuple(&r2);
  F_destroy_tuple(&c2);
  F_destroy_tuple(&cl);
  return err;
}

/* get_image_pointer1(Image : : : Pointer, Type, Width, Height)
 *
 * HDevelop calls this plain prototype (not T_get_image_pointer1) once per
 * object while it wraps an image into its own window widget.  The generated
 * placeholder answered H_MSG_FAIL, and because HDevelop checks the display
 * call only after its own per-object loop, the failure surfaced as
 * "Operator failed (FAIL) 5 / error while displaying graphical objects" the
 * moment the parameter held more than one object. */
Herror get_image_pointer1(const Hobject Image, Hlong* Pointer, char* Type,
                          Hlong* Width, Hlong* Height)
{
  Htuple p = HCTUPLE_INITIALIZER;
  Htuple t = HCTUPLE_INITIALIZER;
  Htuple w = HCTUPLE_INITIALIZER;
  Htuple h = HCTUPLE_INITIALIZER;
  Herror err;

  if (Pointer == NULL || Type == NULL || Width == NULL || Height == NULL)
    return H_MSG_FAIL;
  *Pointer = 0;
  Type[0]  = 0;
  *Width   = 0;
  *Height  = 0;
  err = T_get_image_pointer1(Image, &p, &t, &w, &h);
  if (err == H_MSG_OK)
  {
    *Pointer = HtsPlainL(&p, 0);
    HtsPlainSetS(Type, &t);
    *Width   = HtsPlainL(&w, 0);
    *Height  = HtsPlainL(&h, 0);
  }
  F_destroy_tuple(&p);
  F_destroy_tuple(&t);
  F_destroy_tuple(&w);
  F_destroy_tuple(&h);
  return err;
}

Herror get_image_pointer3(const Hobject ImageRGB, Hlong* PointerRed,
                          Hlong* PointerGreen, Hlong* PointerBlue, char* Type,
                          Hlong* Width, Hlong* Height)
{
  Htuple pr = HCTUPLE_INITIALIZER;
  Htuple pg = HCTUPLE_INITIALIZER;
  Htuple pb = HCTUPLE_INITIALIZER;
  Htuple t  = HCTUPLE_INITIALIZER;
  Htuple w  = HCTUPLE_INITIALIZER;
  Htuple h  = HCTUPLE_INITIALIZER;
  Herror err;

  if (PointerRed == NULL || PointerGreen == NULL || PointerBlue == NULL ||
      Type == NULL || Width == NULL || Height == NULL)
    return H_MSG_FAIL;
  *PointerRed   = 0;
  *PointerGreen = 0;
  *PointerBlue  = 0;
  Type[0]       = 0;
  *Width        = 0;
  *Height       = 0;
  err = T_get_image_pointer3(ImageRGB, &pr, &pg, &pb, &t, &w, &h);
  if (err == H_MSG_OK)
  {
    *PointerRed   = HtsPlainL(&pr, 0);
    *PointerGreen = HtsPlainL(&pg, 0);
    *PointerBlue  = HtsPlainL(&pb, 0);
    HtsPlainSetS(Type, &t);
    *Width        = HtsPlainL(&w, 0);
    *Height       = HtsPlainL(&h, 0);
  }
  F_destroy_tuple(&pr);
  F_destroy_tuple(&pg);
  F_destroy_tuple(&pb);
  F_destroy_tuple(&t);
  F_destroy_tuple(&w);
  F_destroy_tuple(&h);
  return err;
}

/* union1(Region : RegionUnion : : )
 *
 * HDevelop unions a region tuple into one region while it displays it; the
 * placeholder for this plain prototype is what made the display of a region
 * tuple fail the same way an image tuple did. */
Herror union1(const Hobject Region, Hobject* RegionUnion)
{
  return T_union1(Region, RegionUnion);
}

Herror change_domain(const Hobject Image, const Hobject NewDomain,
                     Hobject* ImageNew)
{
  return T_change_domain(Image, NewDomain, ImageNew);
}
