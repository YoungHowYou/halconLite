// Real end to end check for the C++ binding.
//
// This is not a link test: it runs gen_rectangle1 and area_center through the
// full C++ -> HalconAPI -> halconc -> halcon chain and compares the values with
// what the shipped engine produces for the same HDevelop script
// (tests/hdev/pipeline.hdev uses the same operator pair):
//
//   gen_rectangle1 (R, 0, 0, 3, 7)  ->  4 x 8 = 32 pixels
//   area_center (R, A, Rr, Cc)      ->  A=32, Rr=1.5, Cc=3.5
//
// A generated placeholder body would answer 0/NULL, and the object would not
// even survive its own destructor, so this covers the whole layer.
#include "halconcpp/HalconCpp.h"

#include <cstdio>
#include <cstring>

using namespace HalconCpp;

int main()
{
  HRegion reg;

  reg.GenRectangle1(HTuple(0), HTuple(0), HTuple(3), HTuple(7));
  if (reg.Key() == NULL)
  {
    printf("FAIL: gen_rectangle1 produced no object\n");
    return 1;
  }

  HTuple row, col;
  HTuple area = reg.AreaCenter(&row, &col);

  /* HTuple::operator[] is still a placeholder, so read the recovered Hctuple
     directly; the subject here is the forwarding layer, not the accessor. */
  long   a = (long)const_cast<Hctuple&>(area.GetHctupleRef()).elem.l[0];
  double r = const_cast<Hctuple&>(row.GetHctupleRef()).elem.d[0];
  double c = const_cast<Hctuple&>(col.GetHctupleRef()).elem.d[0];

  printf("area=%ld row=%g col=%g\n", a, r, c);
  if (a != 32 || r != 1.5 || c != 3.5)
  {
    printf("FAIL: expected area=32 row=1.5 col=3.5\n");
    return 1;
  }

  /* ---------------------------------------------------------------------
     The remaining bodies exercise every parameter class the shipped
     forwarding pattern distinguishes. Every expected value is either the
     shipped engine's answer for the same call or follows from the geometry.
     --------------------------------------------------------------------- */

  /* gen_image_const (Oiii) + threshold (IOii): an 8x4 constant image holds 32
     pixels, and threshold(0, 255) keeps all of them. This is the only place
     where Store(object) is followed by Store(control) with the same index, so
     it pins the "object 1-based / control 0-based" rule. */
  {
    HImage  img;
    HRegion all;
    HTuple  arow, acol;
    HTuple  area;

    img.GenImageConst(HString("byte"), 8, 4);
    if (img.Key() == NULL)
    {
      printf("FAIL: gen_image_const produced no image\n");
      return 1;
    }
    all  = img.Threshold(HTuple(0), HTuple(255));
    area = all.AreaCenter(&arow, &acol);
    long a = (long)const_cast<Hctuple&>(area.GetHctupleRef()).elem.l[0];
    printf("threshold area=%ld\n", a);
    if (a != 32)
    {
      printf("FAIL: threshold of an 8x4 image should keep 32 pixels\n");
      return 1;
    }
  }

  /* connection (IO) + count_obj (Io) */
  {
    HRegion conn = reg.Connection();

    if (conn.Key() == NULL)
    {
      printf("FAIL: connection produced no object\n");
      return 1;
    }
    Hlong n = conn.CountObj();
    printf("connection components=%lld\n", (long long)n);
    if (n != 1)
    {
      printf("FAIL: expected 1 component from a single rectangle\n");
      return 1;
    }
  }

  /* select_shape (IOiiii): keep everything, area 1..1000 */
  {
    HRegion kept =
        reg.SelectShape(HTuple("area"), HString("and"), HTuple(1), HTuple(1000));

    if (kept.Key() == NULL)
    {
      printf("FAIL: select_shape produced no object\n");
      return 1;
    }
    Hlong n = kept.CountObj();
    printf("select_shape kept=%lld\n", (long long)n);
    if (n != 1)
    {
      printf("FAIL: select_shape should keep the single rectangle\n");
      return 1;
    }
  }

  /* get_error_text (io): no object parameter at all, string result through
     LoadEnc, compared with the shipped error table */
  {
    HString text = HSystem::GetErrorText(5200);

    printf("get_error_text(5200)=\"%s\"\n", text.TextA());
    if (strcmp(text.TextA(), "File not found") != 0)
    {
      printf("FAIL: expected \"File not found\"\n");
      return 1;
    }
  }

  /* ---------------------------------------------------------------------
     Second batch. Every expected value was read off the shipped engine with
     `hrun -d` for the same call, not derived here.
     --------------------------------------------------------------------- */

  /* get_image_size (Ioo) */
  {
    HImage img;
    HTuple w, h;

    img.GenImageConst(HString("byte"), 8, 4);
    img.GetImageSize(&w, &h);
    long wi = (long)const_cast<Hctuple&>(w.GetHctupleRef()).elem.l[0];
    long he = (long)const_cast<Hctuple&>(h.GetHctupleRef()).elem.l[0];
    printf("get_image_size=%ldx%ld\n", wi, he);
    if (wi != 8 || he != 4)
    {
      printf("FAIL: expected 8x4\n");
      return 1;
    }
  }

  /* get_grayval (Iiio) / set_grayval (Iiii): shipped answers 77 */
  {
    HImage img;

    img.GenImageConst(HString("byte"), 8, 4);
    img.SetGrayval(HTuple(1), HTuple(2), HTuple(77));
    HTuple g = img.GetGrayval(HTuple(1), HTuple(2));
    long  gv = (long)const_cast<Hctuple&>(g.GetHctupleRef()).elem.l[0];
    printf("get_grayval=%ld\n", gv);
    if (gv != 77)
    {
      printf("FAIL: expected 77\n");
      return 1;
    }
  }

  /* gen_region_runs (Oiii) + get_region_runs (Iooo) round trip.
     Shipped: runs ([0,2],[1,5],[3,9]) -> area 8, row 1.25, column 5.125 */
  {
    HRegion r;
    HTuple  rw, cb, ce;

    /* build the two-run argument through HTuple::operator[], which
       element_check.cpp already covers */
    HTuple rows, cbeg, cend;
    rows[0] = 0;
    rows[1] = 2;
    cbeg[0] = 1;
    cbeg[1] = 5;
    cend[0] = 3;
    cend[1] = 9;
    r.GenRegionRuns(rows, cbeg, cend);
    r.GetRegionRuns(&rw, &cb, &ce);
    HTuple arow, acol;
    HTuple area = r.AreaCenter(&arow, &acol);
    long   av = (long)const_cast<Hctuple&>(area.GetHctupleRef()).elem.l[0];
    double rv = const_cast<Hctuple&>(arow.GetHctupleRef()).elem.d[0];
    double cv = const_cast<Hctuple&>(acol.GetHctupleRef()).elem.d[0];
    Hctuple& rt = const_cast<Hctuple&>(rw.GetHctupleRef());
    printf("region_runs area=%ld row=%g col=%g rows=%lld first=%lld\n", av, rv,
           cv, (long long)rt.num, (long long)rt.elem.l[0]);
    if (av != 8 || rv != 1.25 || cv != 5.125 || rt.num != 2 ||
        rt.elem.l[0] != 0 || rt.elem.l[1] != 2)
    {
      printf("FAIL: region_runs round trip\n");
      return 1;
    }
  }

  /* gen_empty_obj (O) + copy_obj (IOii) + concat_obj (IIO) */
  {
    HObject empty;

    empty.GenEmptyObj();
    if (empty.CountObj() != 0)
    {
      printf("FAIL: gen_empty_obj should count 0\n");
      return 1;
    }

    /* Index is 1-based (measured: copy_obj with Index 0 answers 1302), and the
       concrete classes redeclare these with their own return type, so call the
       HRegion overloads rather than converting through HObject. */
    HRegion one;
    one.GenRectangle1(HTuple(0), HTuple(0), HTuple(3), HTuple(7));
    HRegion copied = one.CopyObj(1, 1);
    if (copied.CountObj() != 1)
    {
      printf("FAIL: copy_obj should yield 1 object\n");
      return 1;
    }
    HRegion both = one.ConcatObj(copied);
    Hlong   n = both.CountObj();
    printf("concat_obj count=%lld\n", (long long)n);
    if (n != 2)
    {
      printf("FAIL: concat_obj of two should count 2\n");
      return 1;
    }
  }

  /* distance_pp (iiiio) / angle_lx (iiiio): shipped answers 5 and -1.5708 */
  {
    HTuple d = HMisc::DistancePp(HTuple(0), HTuple(0), HTuple(3), HTuple(4));
    HTuple a = HMisc::AngleLx(HTuple(0), HTuple(0), HTuple(1), HTuple(0));
    double dv = const_cast<Hctuple&>(d.GetHctupleRef()).elem.d[0];
    double av = const_cast<Hctuple&>(a.GetHctupleRef()).elem.d[0];
    printf("distance_pp=%g angle_lx=%g\n", dv, av);
    if (dv < 4.999 || dv > 5.001)
    {
      printf("FAIL: distance_pp(0,0,3,4) should be 5\n");
      return 1;
    }
    if (av > -1.5707 || av < -1.5709)
    {
      printf("FAIL: angle_lx(0,0,1,0) should be -1.5708\n");
      return 1;
    }
  }

  /* count_seconds (o): no object, plain double */
  {
    double t = HSystem::CountSeconds();
    printf("count_seconds=%g\n", t);
    if (t <= 0.0)
    {
      printf("FAIL: count_seconds should be positive\n");
      return 1;
    }
  }

  /* HObjectBase key life cycle, each branch taken from the shipped body:
       IsInitialized @0x14d00 tests mKey only
       Detach        @0x14cc0 only clears mAttached (no release)
       Clear         @0x14ac0 == the destructor body
       CopyKey       @0x14c80 answers UNDEF (0) for an unattached object */
  {
    HRegion a;

    if (a.IsInitialized())
    {
      printf("FAIL: fresh HRegion should not be initialized\n");
      return 1;
    }
    if (a.CopyKey() != NULL)
    {
      printf("FAIL: CopyKey of an unattached object must be UNDEF (0)\n");
      return 1;
    }
    a.GenRectangle1(HTuple(0), HTuple(0), HTuple(3), HTuple(3));
    if (!a.IsInitialized())
    {
      printf("FAIL: generated HRegion should be initialized\n");
      return 1;
    }

    Hkey copy = a.CopyKey();

    if (copy == NULL || copy == a.Key())
    {
      printf("FAIL: CopyKey must return a new reference\n");
      return 1;
    }
    { /* take ownership of the copy so its reference is released again */
      HRegion holder;
      holder.SetKey(copy, false);
    }

    /* Detach drops ownership without releasing, so the key must still be
       usable afterwards; then Clear releases the key the object still holds. */
    a.Detach();
    if (!a.IsInitialized())
    {
      printf("FAIL: Detach must not clear mKey\n");
      return 1;
    }
    a.Clear();
    if (a.IsInitialized())
    {
      printf("FAIL: Clear should drop the key\n");
      return 1;
    }
    printf("objectbase lifecycle ok\n");
  }

  printf("ok: C++ layer forwards to halcon correctly\n");
  return 0;
}