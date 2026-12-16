"""Transform the Halcon_SoftwarePackage OpenCV supply into HalconLite's
source/hlib/ext/extcv.cpp: legacy/dict/exiv2 operators are removed (the dict
ones are rewritten natively in extcv_dict.cpp), the HLI stays verbatim on top
of the shims in exthli.cpp, and one extern "C" wrapper per operator is
appended for the dispatch table.

    python tools/gen_extcv.py
"""
from __future__ import annotations

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = Path(r"C:/Users/haoyu.yang/Desktop/source/Halcon_Extension/Halcon_SoftwarePackage/source/Halcon_OpenCV.cpp")
DEST = ROOT / "source" / "hlib" / "ext" / "extcv.cpp"

# operators moved to extcv_dict.cpp (native dict) or dropped entirely
DICT_OPS = {
    "HCremap", "HCcv_orb_detect", "HCcv_akaze_detect", "HCcv_sift_detect",
    "HCcv_bf_knn_match", "HCcv_estimate_affine_partial2d",
    "HCcv_estimate_rigid_2d",
}
DROP_OPS = {"HPNGIn", "HPNGOut"} | DICT_OPS
STUB_OPS = {"HCWriteImageExif": (
    '    HSetErrText(const_cast<char*>("write_image_exif: exiv2 support is not available in this build"));\n'
    "    return 30053;")}

PREAMBLE = """/*****************************************************************************
 * extcv.cpp -- Halcon_SoftwarePackage port: OpenCV module (non-dict operators)
 *
 * Transcribed from the extension package supply (source/Halcon_OpenCV.cpp);
 * the HLI calls are served by the shims in exthli.cpp.  Dict-parameter
 * operators (remap/orb/sift/akaze/bf_knn/affine_partial/rigid) live in
 * extcv_dict.cpp on top of the native dict.  write_image_exif is a stub
 * until an exiv2 build is available.
 *****************************************************************************/

#if defined(_WIN32) || defined(_WIN64)
  #include <windows.h>
#endif

#include <stdio.h>
#include <opencv2/opencv.hpp>
#include "cvflow/measure.hpp"
#include "cvflow/fit.hpp"
#include "cvflow/features.hpp"
#include "cvflow/roi_arith.hpp"
#include "Halcon.h"
#include "hlib/DBNew.h"
#include "objparam.h"
#include "imgbase.h"
#include "tuple_op.h"

#include <string>
#include <vector>
#include <memory>
#include <stdlib.h>
#include <fstream>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <exception>
#include <limits>

#define H__LINE__ __LINE__

using namespace std;

extern "C" Herror HSetErrText(char const* text);

"""


def find_function(text: str, name: str):
    """Return (start, end) of `Herror name(Hproc_handle ...)`, end exclusive
    (start of the next top-level `Herror `/comment banner at column 0)."""
    m = re.search(r"^Herror %s\(Hproc_handle[^)]*\)\n" % re.escape(name), text, re.M)
    if not m:
        raise SystemExit("function not found: " + name)
    start = m.start()
    nxt = re.search(r"^(Herror [A-Za-z_]|/\*=*=)", text[m.end():], re.M)
    end = m.end() + (nxt.start() if nxt else len(text) - m.end())
    return start, end


def main() -> int:
    text = SRC.read_text(encoding="utf-8")
    cut_start = text.index("/*=============================================================================\n * remap")
    cut_end = text.index("/*=============================================================================\n * add_roi")
    text = text[:cut_start] + text[cut_end:]

    for name in DROP_OPS:
        m = re.search(r"^Herror %s\(Hproc_handle[^)]*\)\n" % re.escape(name), text, re.M)
        if not m:
            continue  # already removed with an earlier slice
        s, e = find_function(text, name)
        text = text[:s] + text[e:]

    for name, body in STUB_OPS.items():
        s, e = find_function(text, name)
        head = text[s:text.index("{", s) + 1]
        text = text[:s] + head + "\n" + body + "\n}\n\n" + text[e:]

    # drop exiv2 helpers (write_image_exif is a stub without exiv2)
    if 'void eraseExifKey(' in text:
        hs = text.index('void eraseExifKey(')
        he = text.index('Herror HCWriteImageExif(')
        text = text[:hs] + text[he:]

    # drop the original include/using block (everything before the enum table)
    anchor = text.index("struct CvEnumEntry")
    text = PREAMBLE + text[anchor:]

    # extern "C" wrappers for every remaining HC* operator
    ops = re.findall(r"^Herror (HC[A-Za-z0-9_]+)\(Hproc_handle", text, re.M)
    wrappers = [
        "/* ---- dispatch wrappers (HOpFunc is void (*)(Hproc_handle)) ----",
        "   The HLI output-object shims build one pending object per call;",
        "   commit it on success, tear it down on failure. */",
        'extern "C" void HtsExtHliCommit(Hproc_handle proc_handle);',
        'extern "C" void HtsExtHliAbort(Hproc_handle proc_handle);',
    ]
    for op in ops:
        wrappers.append(
            'extern "C" void %sWrap(Hproc_handle ph)\n{\n'
            "  Herror e = %s(ph);\n\n"
            "  if (e == H_MSG_OK)\n"
            "    HtsExtHliCommit(ph);\n"
            "  else\n"
            "    HtsExtHliAbort(ph);\n"
            "  if (e != H_MSG_OK)\n"
            "    HProcFail(ph, e);\n"
            "}" % (op, op))
    text += "\n" + "\n\n".join(wrappers) + "\n"
    DEST.write_text(text, encoding="utf-8", newline="\n")
    print("wrote %s (%d HC ops: %s)" % (DEST, len(ops), ", ".join(ops)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
