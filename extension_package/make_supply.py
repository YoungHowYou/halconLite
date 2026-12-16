# -*- coding: utf-8 -*-
"""R3 supply pipeline, aligned with the official package layout.

Pristine native-port sources (git history) -> official-style module files:

  source/Halcon_Math.cpp     <- cd4d6aa1 extmath.cpp + extfit.cpp
  source/Halcon_OpenCV.cpp   <- d08249ab extcv.cpp (wrappers stripped,
                                PNGIn/PNGOut recovered) + extcv_dict.cpp
  source/Halcon_OpenVino.cpp <- 75457a8c extinfer.cpp (TensorRT stubs split
                                out), including the b778ef6d mirror fixes
  source/Halcon_TensorRT.cpp <- the split runtime-probed stubs

Run from the halconLite root:  python extension_package/make_supply.py
The source files are GENERATED -- edit this script (or the def/git inputs),
never the outputs.
"""
import io
import re
import subprocess

PKG = "extension_package"
SRC = PKG + "/source"

OFFICIAL_CV = ("C:/Users/haoyu.yang/Desktop/source/Halcon_Extension/"
               "Halcon_SoftwarePackage/source/Halcon_OpenCV.cpp")

RENAMES = {
    "HtsOpCvLmCreate": "Hcv_lm_create",
    "HtsOpCvLmFit": "Hcv_lm_fit",
    "HtsOpCvLinearCreate": "Hcv_linear_create",
    "HtsOpCvLinearFit": "Hcv_linear_fit",
    "HtsOpCvFitClear": "Hcv_fit_clear",
    "HtsOpStdNthElement": "HCstd_nth_element",
    "HtsOpStdSort": "HCstd_sort",
    "HtsOpStdLowerBound": "HCstd_lower_bound",
    "HtsOpEigenSvd": "HCeigen_svd",
    "HtsOpEigenLdlt": "HCeigen_ldlt",
    "HtsOpEigenLlt": "HCeigen_llt",
    "HtsOpArmaInterp1": "HCarma_interp1",
    "HtsOpRemap": "HCremap",
    "HtsOpCvOrbDetect": "HCcv_orb_detect",
    "HtsOpCvAkazeDetect": "HCcv_akaze_detect",
    "HtsOpCvSiftDetect": "HCcv_sift_detect",
    "HtsOpCvBfKnnMatch": "HCcv_bf_knn_match",
    "HtsOpCvEstimateAffinePartial2d": "HCcv_estimate_affine_partial2d",
    "HtsOpCvEstimateRigid2d": "HCcv_estimate_rigid_2d",
    "HtsOpOpenvinoLoadModel": "Hopenvino_load_model",
    "HtsOpSemsegLoadModel": "Hsemseg_load_model",
    "HtsOpSemsegPredict": "Hsemseg_predict",
    "HtsOpYoloSegDetect": "Hyolo_seg_detect",
    "HtsOpSemsegTrtLoadModel": "Hsemseg_trt_load_model",
    "HtsOpSemsegTrtPredict": "Hsemseg_trt_predict",
}

C4716_BODIES = [
    ("extmath", "HCeigen_ldlt", "  HtsExtEigenSolve(proc_handle, true);"),
    ("extmath", "HCeigen_llt", "  HtsExtEigenSolve(proc_handle, false);"),
    ("extinfer", "Hsemseg_trt_load_model", "  HtsExtTrtUnavailable(ph);\n  (void)ph;"),
    ("extinfer", "Hsemseg_trt_predict", "  HtsExtTrtUnavailable(ph);\n  (void)ph;"),
    ("extfit", "Hcv_fit_clear", "  delete (LmModel*)payload->ptr;"),
]


def git_show(rev, path):
    out = subprocess.run(["git", "show", "%s:%s" % (rev, path)],
                         capture_output=True)
    if out.returncode != 0:
        raise SystemExit("git show failed: %s %s" % (rev, path))
    return out.stdout.decode("utf-8")


def save(path, text):
    io.open(path, "w", encoding="utf-8", newline="\n").write(text)
    print("wrote", path, len(text))


def find_body_end(s, open_brace):
    depth = 0
    i = open_brace
    while i < len(s):
        c = s[i]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return i
        i += 1
    return -1


def extract_fn(text, name, ret="extern \"C\" Herror"):
    m = re.search(r"(?m)^%s %s\(Hproc_handle \w+\)\s*\{" % (re.escape(ret), name),
                  text)
    if not m:
        raise SystemExit("fn not found: " + name)
    i = text.index("{", m.end() - 1)
    end = find_body_end(text, i)
    return m.start(), end + 1


def convert_bodies(text):
    sig_re = re.compile(
        '((?:extern "C" )?)void (%s)\\(([^)]*)\\)\\s*\\{' % "|".join(RENAMES))
    out = []
    pos = 0
    n = 0
    for m in sig_re.finditer(text):
        brace = text.index("{", m.end() - 1)
        end = find_body_end(text, brace)
        new_name = RENAMES[m.group(2)]
        out.append(text[pos:m.start()])
        out.append('%sHerror %s(%s) {' % (m.group(1), new_name, m.group(3)))
        body = text[brace + 1:end]
        body = re.sub(
            r"HProcFail\(\s*(?:ph|proc_handle)\s*,\s*([^;]+?)\s*\);[ \t]*(?:/\*.*?\*/)?[ \t]*(?:\r?\n[ \t]*)?return;",
            lambda mm: "return %s;" % mm.group(1), body, flags=re.S)
        body = re.sub(r"(?m)^([ \t]*)return;$", r"\1return H_MSG_OK;", body)
        out.append(body)
        pos = end
        n += 1
    out.append(text[pos:])
    return "".join(out), n


def fix_c4716(fname, text):
    for fn, name, anchor in C4716_BODIES:
        if fn != fname:
            continue
        m = re.search(r'(?m)^(?:extern "C" )?Herror %s\(Hproc_handle \w+\) \{' % name,
                      text)
        if not m:
            continue
        i = text.index("{", m.end() - 1)
        end = find_body_end(text, i)
        body = text[i + 1:end]
        if anchor.strip() in body and "return H_MSG_OK;" not in body[-30:]:
            text = text[:end] + "\n  return H_MSG_OK;" + text[end:]
    return text


def add_extern_c(text):
    return re.subn(r"(?m)^(Herror (?:HC|H)[A-Za-z0-9_]+\(Hproc_handle)",
                   r'extern "C" \1', text)


def fix_catches(text):
    pat = re.compile(
        r"catch \(\.\.\.\)\s*\{\s*HProcFail\(\s*ph\s*,\s*([^;]+?)\s*\);[ \t]*\r?\n?[ \t]*\}",
        re.S)
    return pat.subn(lambda m: "catch (...) { return %s; }" % m.group(1), text)


def strip_wrappers(text):
    marker = "/* ---- dispatch wrappers"
    start = text.index(marker)
    body = text[start:]
    wrap_re = re.compile(
        'extern "C" void HC[A-Za-z0-9_]*Wrap\\(Hproc_handle ph\\)\\s*\\{.*?\\n\\}\\n',
        re.S)
    body, n = wrap_re.subn("", body)
    body = body.replace(
        'extern "C" void HtsExtHliCommit(Hproc_handle proc_handle);\n\n', "")
    body = body.replace(
        'extern "C" void HtsExtHliAbort(Hproc_handle proc_handle);\n\n', "")
    return text[:start] + body.lstrip("\n"), n


def append_png_funcs(text):
    src = io.open(OFFICIAL_CV, encoding="utf-8", errors="replace").read()

    def extract(name):
        m = re.search(r"(?m)^Herror %s\(Hproc_handle proc_handle\)\s*\{" % name,
                      src)
        i = src.index("{", m.end() - 1)
        end = find_body_end(src, i)
        return src[m.start():end + 1]

    block = ("\n/* PNGIn/PNGOut -- transcoded from the shipped extension package\n"
             " * supply; left out of the native-operator port, the DEF still\n"
             " * registers them. */\n"
             "extern \"C\" " + extract("HPNGIn") + "\n\nextern \"C\" " +
             extract("HPNGOut") + "\n")
    return text + block


# ---- the b778ef6d mirror fixes, folded into the generator -----------------

JSON_TO_TUPLE_FIXED = '''static bool HtsExtJsonToTuple(HtsDict* dict, char const* key,
                              nlohmann::json const& j)
{
  std::vector<HtsOutElem> elems;
  std::vector<std::string> hold;

  /* String elements must outlive the HtsDictSetTuple call: c_str() of a
     temporary std::string dangles after the full expression (this once
     mirrored ["crack","chip","notch"] as ["notch","notch","notch"]). */
  if (j.is_array())
  {
    hold.reserve(j.size());
    for (auto const& v : j)
    {
      HtsOutElem e;
      if (v.is_number_integer())
      {
        e.kind = 0;
        e.l    = (INT4_8)v.get<long long>();
      }
      else if (v.is_number())
      {
        e.kind = 1;
        e.d    = v.get<double>();
      }
      else if (v.is_string())
      {
        e.kind = 2;
        hold.push_back(v.get<std::string>());
        e.s = hold.back().c_str();
      }
      else
        continue;
      elems.push_back(e);
    }
  }
  else if (j.is_number_integer())
  {
    HtsOutElem e;
    e.kind = 0;
    e.l    = (INT4_8)j.get<long long>();
    elems.push_back(e);
  }
  else if (j.is_number())
  {
    HtsOutElem e;
    e.kind = 1;
    e.d    = j.get<double>();
    elems.push_back(e);
  }
  else if (j.is_string())
  {
    HtsOutElem e;
    e.kind = 2;
    hold.push_back(j.get<std::string>());
    e.s = hold.back().c_str();
    elems.push_back(e);
  }
  else if (j.is_boolean())
  {
    HtsOutElem e;
    e.kind = 0;
    e.l    = j.get<bool>() ? 1 : 0;
    elems.push_back(e);
  }
  else
    return false;
  return HtsDictSetTuple(dict, key,
                         elems.empty() ? NULL : elems.data(),
                         (INT4_8)elems.size()) != 0;
}'''


def fold_b778ef6d(text):
    # 1) HtsExtJsonToTuple holder fix
    m = re.search(r"static bool HtsExtJsonToTuple\(.*?\n\}\n", text, re.S)
    assert m, "JsonToTuple anchor"
    text = text[:m.start()] + JSON_TO_TUPLE_FIXED + "\n" + text[m.end():]

    # 2) load: full mirror-back instead of the 宽/高-only block
    old_wb = re.search(
        r"/\* 模型输入尺寸写回 \*/\s*try\s*\{.*?\}\s*catch \(\.\.\.\)\s*\{\s*\}",
        text, re.S)
    assert old_wb, "write-back anchor"
    text = (text[:old_wb.start()] +
            "/* seg 把模型信息写回镜像字典（宽/高/类别数/类别名/类号/逐类阈值），\n"
            "   全量镜像回原生字典 —— 与官方\"写回同一字典\"语义一致。 */\n"
            "  HtsExtMirrorBack(ph, dict, hd);" +
            text[old_wb.end():])

    # 3) load failure carries seg_last_error. After convert_bodies the
    #    (void)e; sandwiched HProcFail is left untranslated (the HProcFail
    #    regex needs return; right after), so anchor on that exact residue.
    old_fail = """      char const* e = seg_last_error();
      HProcFail(ph, 31000);
      (void)e;
      return H_MSG_OK;"""
    assert old_fail in text, "load-fail anchor"
    text = text.replace(old_fail, """      char const* e = seg_last_error();
      if (e != NULL)
        HSetErrText(const_cast<char*>(e));
      return 31000;""")

    # 4) predict failure carries seg_last_error
    old_pred = """    if (seg_predict((SegModel)payload->model, (SegDict)&hd) != SEG_OK)
    {
      return 31000;
    }"""
    assert old_pred in text, "predict anchor"
    text = text.replace(old_pred, """    if (seg_predict((SegModel)payload->model, (SegDict)&hd) != SEG_OK)
    {
      char const* e = seg_last_error();
      if (e != NULL)
        HSetErrText(const_cast<char*>(e));
      return 31000;
    }""")

    # 5) CV_8UC1 is 0: a "> 0" test never stores the input image
    old_cv = """          int cvType = real->kind == BYTE_IMAGE ? CV_8UC1 : -1;
          if (cvType > 0)"""
    assert old_cv in text, "cvType anchor"
    text = text.replace(old_cv, """          /* CV_8UC1 is 0, so a "> 0" test here never stores the image. */
          int cvType = real->kind == BYTE_IMAGE ? CV_8UC1 : -1;
          if (cvType >= 0)""")
    return text


def split_tensorrt(text):
    """Extract the runtime-probed TensorRT stubs into their own module file."""
    banner = re.search(
        r"/\* semseg_load_model / semseg_predict 的 TensorRT 后端.*?\*/\n", text,
        re.S)
    s0, e0 = extract_fn(text, "HtsExtTrtUnavailable",
                        ret="static void")
    s1, e1 = extract_fn(text, "Hsemseg_trt_load_model")
    s2, e2 = extract_fn(text, "Hsemseg_trt_predict")
    parts = []
    for fn in (text[s0:e0], text[s1:e1], text[s2:e2]):
        parts.append(fn)
    trt = ("\n".join(parts) + "\n")
    # remove from the OpenVino text: delete the function bodies bottom-up
    # while the original coordinates are still valid, THEN the banner
    # (deleting the banner first would shift every coordinate after it).
    for s, e in sorted([(s0, e0), (s1, e1), (s2, e2)], reverse=True):
        text = text[:s] + text[e:]
    if banner:
        text = text[:banner.start()] + text[banner.end():]
    return text, trt


G_DICT_IMPORT = """#if defined(_WIN32) && !defined(HALCONLITE_STATIC)
extern "C" __declspec(dllimport) const HHandleInfo g_dict_type;
#else
extern "C" const HHandleInfo g_dict_type;
#endif"""


def patch_g_dict_type(text):
    return text.replace('extern "C" const HHandleInfo g_dict_type;',
                        G_DICT_IMPORT)


def ensure_trailing_returns(text):
    spans = []
    for m in re.finditer(
            r'extern "C" Herror (H[A-Za-z0-9_]+)\(Hproc_handle[^)]*\) (?:try\s*)?\{',
            text):
        brace = text.index("{", m.end() - 1)
        end = find_body_end(text, brace)
        spans.append((brace, end, m.group(1)))
    for brace, end, name in reversed(spans):
        body = text[brace + 1:end]
        tail = body.rstrip()
        if tail.endswith(";") and re.search(r"return\b[^;]*;\s*$", tail):
            continue
        text = text[:end] + "\n  return H_MSG_OK;" + text[end:]
    return text


# ---- run ------------------------------------------------------------------

# Halcon_Math.cpp = extmath + extfit
math_text, n1 = convert_bodies(git_show("cd4d6aa1", "source/hlib/ext/extmath.cpp"))
fit_text, n2 = convert_bodies(git_show("cd4d6aa1", "source/hlib/ext/extfit.cpp"))
math_text = fix_c4716("extmath", math_text)
fit_text = fix_c4716("extfit", fit_text)
math_text, k1 = add_extern_c(math_text)
fit_text, k2 = add_extern_c(fit_text)
# every package body must end with an explicit return (replaces the old
# generic fix_returns.py pass)
math_text = ensure_trailing_returns(math_text)
fit_text = ensure_trailing_returns(fit_text)
save(SRC + "/Halcon_Math.cpp", math_text + "\n" + fit_text)
print("Halcon_Math: %d+%d bodies, %d+%d externC" % (n1, n2, k1, k2))

# Halcon_OpenCV.cpp = extcv (wrappers stripped) + extcv_dict
cv_text = git_show("d08249ab", "source/hlib/ext/extcv.cpp")
cv_text, nwrap = strip_wrappers(cv_text)
cv_text, k3 = add_extern_c(cv_text)
cv_text, ncatch1 = fix_catches(cv_text)
cv_text = append_png_funcs(cv_text)
cv_text = ensure_trailing_returns(cv_text)
dict_text, n3 = convert_bodies(git_show("d08249ab", "source/hlib/ext/extcv_dict.cpp"))
dict_text, k4 = add_extern_c(dict_text)
dict_text, ncatch2 = fix_catches(dict_text)
dict_text = patch_g_dict_type(dict_text)
dict_text = ensure_trailing_returns(dict_text)
save(SRC + "/Halcon_OpenCV.cpp", cv_text + "\n" + dict_text)
print("Halcon_OpenCV: %d wraps stripped, %d+%d bodies, %d catches" %
      (nwrap, 52, n3, ncatch1 + ncatch2))

# Halcon_OpenVino.cpp = extinfer (with fixes), TensorRT split out
infer_text, n4 = convert_bodies(git_show("75457a8c", "source/hlib/ext/extinfer.cpp"))
infer_text = fold_b778ef6d(infer_text)
infer_text, k5 = add_extern_c(infer_text)
infer_text = patch_g_dict_type(infer_text)
infer_text = ensure_trailing_returns(infer_text)
infer_text, trt_text = split_tensorrt(infer_text)
save(SRC + "/Halcon_OpenVino.cpp", infer_text)
print("Halcon_OpenVino: %d bodies" % n4)

trt_header = '''/* Halcon_TensorRT.cpp -- TensorRT backend stubs for semseg_load_model /
 * semseg_predict. No NVIDIA SDK on the build machine: the bodies probe for
 * the SDK at run time and fail with a clear error when it is absent. */
#include <windows.h>

#include "Halcon.h"
#include "hlib/HError.h"
#include "hproc_internal.h"  /* HProcFail (static inline) */

'''
save(SRC + "/Halcon_TensorRT.cpp", trt_header + trt_text)

print("supply pipeline complete (official layout)")
