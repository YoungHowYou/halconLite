// End-to-end check for the HDevEngineCpp binding.
//
// This is the layer a C++ application actually uses: load a .hdev, execute it
// and read the variables back. The expected values are the ones the shipped
// hrun produces for the same files (see tests/hdev/smoke.hdev and
// tests/hdev/pipeline.hdev, which tools/hdev_diff.py compares against the
// shipped runtime), so a mismatch here means the C++ binding is wrong even
// though the interpreter itself is fine.
#include "hdevengine/HDevEngineCpp.h"

#include <cstdio>
#include <cstring>

using namespace HDevEngineCpp;

static int failures = 0;

static void check(const char* what, bool ok)
{
  if (!ok)
  {
    printf("FAIL: %s\n", what);
    failures++;
  }
}

static Hlong tupleLong(const HalconCpp::HTuple& t)
{
  if (t.Length() != 1)
    return -999999;
  return t[0].L();
}

int main()
{
  setvbuf(stdout, NULL, _IONBF, 0);

  /* ---- exception surface ------------------------------------------------ */
  {
    HDevEngineException exc("boom", HDevEngineException::ExceptionFile, "p", 7,
                            "line", 5200, HalconCpp::HTuple());

    check("exception Message", strcmp(exc.Message(), "boom") == 0);
    check("exception Category",
          exc.Category() == HDevEngineException::ExceptionFile);
    check("exception ExecProcedureName",
          strcmp(exc.ExecProcedureName(), "p") == 0);
    check("exception ProgLineNum", exc.ProgLineNum() == 7);
    check("exception ProgLineName", strcmp(exc.ProgLineName(), "line") == 0);
    check("exception HalconErrorCode", exc.HalconErrorCode() == 5200);
    check("exception CategoryText is non-empty", exc.CategoryText()[0] != '\0');
  }

  /* ---- a program that only does arithmetic and tuple ops ---------------- */
  {
    HDevEngine engine;

    (void)engine;
    HDevProgram prog("tests/hdev/smoke.hdev");

    check("smoke IsLoaded", prog.IsLoaded());
    check("smoke GetName", strcmp(prog.GetName(), "tests/hdev/smoke.hdev") == 0);

    HDevProgramCall call = prog.Execute();

    check("smoke c == 3", tupleLong(call.GetCtrlVarTuple("c")) == 3);
    check("smoke Len == 3", tupleLong(call.GetCtrlVarTuple("Len")) == 3);
    check("smoke Sum == 6", tupleLong(call.GetCtrlVarTuple("Sum")) == 6);
    check("smoke Flag == 1", tupleLong(call.GetCtrlVarTuple("Flag")) == 1);
    check("smoke Width == 4", tupleLong(call.GetCtrlVarTuple("Width")) == 4);
    check("smoke Height == 3", tupleLong(call.GetCtrlVarTuple("Height")) == 3);
    check("smoke Dist == 5", tupleLong(call.GetCtrlVarTuple("Dist")) == 5);

    /* an iconic variable has to survive the round trip */
    HalconCpp::HObject region = call.GetIconicVarObject("Region");

    check("smoke Region is an object", region.Key() != NULL);
    if (region.Key() != NULL)
    {
      HalconCpp::HTuple count = HalconCpp::HTuple();

      call.GetCtrlVarTuple("c", &count);
      check("smoke by-name overload agrees", tupleLong(count) == 3);
    }

    /* A variable that does not exist THROWS, it does not read as empty.
       Measured on the shipped hdevenginecpp: an unknown name answers
       "no ctrl variable with name='nope' in main procedure found" and code 4,
       which is what hrun turns into
       "no ctrl variable found (error #4)." and "-c ... not defined (error #4)". */
    {
      bool threw = false;

      try
      {
        call.GetCtrlVarTuple("nope");
      }
      catch (const HDevEngineException&)
      {
        threw = true;
      }
      check("smoke unknown variable throws", threw);
    }
  }

  /* ---- object pipeline -------------------------------------------------- */
  {
    HDevProgram prog("tests/hdev/pipeline.hdev");

    check("pipeline IsLoaded", prog.IsLoaded());
    {
      HDevProgramCall call = prog.Execute();

      check("pipeline N == 2", tupleLong(call.GetCtrlVarTuple("N")) == 2);
      check("pipeline NB == 1", tupleLong(call.GetCtrlVarTuple("NB")) == 1);
      check("pipeline AB == 110", tupleLong(call.GetCtrlVarTuple("AB")) == 110);
      check("pipeline NS == 1", tupleLong(call.GetCtrlVarTuple("NS")) == 1);
      check("pipeline AS == 5", tupleLong(call.GetCtrlVarTuple("AS")) == 5);
    }
  }

  /* ---- copy semantics: the second call does not reuse the first --------- */
  {
    HDevProgram prog("tests/hdev/smoke.hdev");
    HDevProgram copy(prog);

    check("copy IsLoaded", copy.IsLoaded());
    {
      HDevProgramCall first  = prog.Execute();
      HDevProgramCall second = copy.Execute();

      check("copy first c == 3", tupleLong(first.GetCtrlVarTuple("c")) == 3);
      check("copy second c == 3", tupleLong(second.GetCtrlVarTuple("c")) == 3);
    }
  }

  /* ---- procedure interface --------------------------------------------- */
  {
    HDevProgram prog("tests/hdev/procedure.hdev");

    if (prog.IsLoaded())
    {
      HDevProcedure proc(prog, "main");

      check("procedure IsLoaded", proc.IsLoaded());
      check("procedure name", strcmp(proc.GetName(), "main") == 0);
      check("procedure input ctrl count >= 0",
            proc.GetInputCtrlParamCount() >= 0);
      check("procedure CompileUsedProcedures is false",
            proc.CompileUsedProcedures() == false);
    }
  }

  /* ---- external procedures through the procedure path ------------------ */
  {
    HDevEngineCpp::HDevEngine engine;

    engine.SetProcedurePath("tests/hdev/extp");

    {
      /* HDevProcedure by name resolves through the same search the shipped
         engine uses: <name>.hdvp in the walk, then a .hdpl that declares it */
      HDevProcedure proc("ext_flat");

      check("external procedure IsLoaded", proc.IsLoaded());
      check("external procedure name", strcmp(proc.GetName(), "ext_flat") == 0);
      check("external procedure has one input",
            proc.GetInputCtrlParamCount() == 1);
      check("external procedure has two outputs",
            proc.GetOutputCtrlParamCount() == 2);
    }
    {
      /* the same name also exists in a sub directory; the flat file wins */
      HDevProcedure proc("ext_flat");
      HDevProcedureCall call(proc);
      call.SetInputCtrlParamTuple("X", HalconCpp::HTuple(7));
      call.Execute();
      check("external procedure ran",
            tupleLong(call.GetOutputCtrlParamTuple("N")) == 2);
    }
    {
      /* a procedure that only a library declares, matched by name not file */
      HDevProcedure proc("ext_lib_b");
      HDevProcedureCall call(proc);
      call.SetInputCtrlParamTuple("X", HalconCpp::HTuple(1));
      call.Execute();
      {
        HalconCpp::HTuple y = call.GetOutputCtrlParamTuple("Y");

        check("library procedure ran", y.Length() == 2 && y[1].L() == 1);
      }
    }
    engine.SetProcedurePath((const char*)NULL);
  }

  /* ---- a file that does not exist raises ExceptionFile ----------------- */
  {
    bool thrown = false;
    int  category = -1;

    try
    {
      HDevProgram prog("tests/hdev/definitely_missing.hdev");
    }
    catch (const HDevEngineException& e)
    {
      thrown   = true;
      category = (int)e.Category();
    }
    check("missing file throws", thrown);
    check("missing file category is ExceptionFile",
          category == (int)HDevEngineException::ExceptionFile);
  }

  if (failures == 0)
    printf("hdevengine_check: all checks passed\n");
  else
    printf("hdevengine_check: %d FAILURES\n", failures);
  return failures == 0 ? 0 : 1;
}
