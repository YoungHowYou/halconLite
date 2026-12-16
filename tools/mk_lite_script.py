# -*- coding: utf-8 -*-
"""Build the runtime-adapted copy of BackLightCracks.hdev for the self-built
runtime. Three kinds of edits, nothing else changes:

1. extension-package dict operators -> native dict operators (same argument
   order):
       hdict_create(D)         -> create_dict(D)
       hdict_set_tuple(D,k,v)  -> set_dict_tuple(D,k,v)
       hdict_set_object(O,D,k) -> set_dict_object(O,D,k)
       hdict_get_tuple(D,k,v)  -> get_dict_tuple(D,k,v)
       hdict_get_object(D,k,v) -> get_dict_object(D,k,v)
2. load_param -> the script's own LoadParams procedure (load_param is a
   hparams operator this runtime does not implement; LoadParams is its body and
   takes one extra leading `n`, always 0 on entry). read_dict(edge.json) is
   dropped: the handle it produced is never used and the file is plain JSON,
   which read_dict (HALCON serialisation) rejects.
3. blob(): cv_threshold + cv_bin_to_region -> native threshold.
   cv_bin_to_region belongs to the cv_region module, which this runtime's
   extension package does not carry; a native threshold on the label image
   produces exactly the same region (every pixel with class id >= 1), so the
   pair is replaced by `threshold (ObjectSelected, RegionUnion, 1, 65535)`.
"""
import re

SRC = r'C:/Users/haoyu.yang/Desktop/source/划伤/BackLightCracks.hdev'
DST = r'C:/Users/haoyu.yang/Desktop/source/halconLite/integrations/MLDefectDetection/hdev/BackLightCracks_lite.hdev'

MAP = [
    ('hdict_create', 'create_dict'),
    ('hdict_set_tuple', 'set_dict_tuple'),
    ('hdict_set_object', 'set_dict_object'),
    ('hdict_get_tuple', 'get_dict_tuple'),
    ('hdict_get_object', 'get_dict_object'),
]


def split_args(text, open_pos):
    depth = 0
    args, cur = [], []
    for i in range(open_pos, len(text)):
        c = text[i]
        if c in '([':
            depth += 1
            if depth > 1:
                cur.append(c)
        elif c in ')]':
            depth -= 1
            if depth == 0:
                args.append(''.join(cur).strip())
                return args, i
            cur.append(c)
        elif c == ',' and depth == 1:
            args.append(''.join(cur).strip())
            cur = []
        elif depth >= 1:
            cur.append(c)
    return None, -1


def load_param_to_loadparams(text):
    out, pos = [], 0
    pat = re.compile(r'\bload_param\s*\(')
    for m in pat.finditer(text):
        out.append(text[pos:m.start()])
        args, close = split_args(text, m.end() - 1)
        if args is None or len(args) != 7:
            out.append(m.group(0))
            pos = m.end()
            continue
        out.append('LoadParams (' + ', '.join(args[:2] + ['0'] + args[2:]) + ')')
        pos = close + 1
    out.append(text[pos:])
    return ''.join(out)


def blob_to_native_threshold(text):
    """cv_threshold + cv_bin_to_region -> threshold, inside blob() only."""
    pat = re.compile(
        r"<l>[ \t]*cv_threshold \(ObjectSelected, imageOut, 0, 255, 0, threshUsed\)</l>[ \t]*\r?\n"
        r"[ \t]*<l>[ \t]*cv_bin_to_region \(imageOut, RegionUnion, 1\)</l>")
    repl = ("<l>* cv_bin_to_region belongs to the cv_region module this runtime's package does not carry;</l>\n"
            "<l>* a native threshold on the label image yields the same region (class id >= 1).</l>\n"
            "<l>    threshold (ObjectSelected, RegionUnion, 1, 65535)</l>")
    text2, n = pat.subn(repl, text, count=1)
    return text2, n == 1


text = open(SRC, encoding='utf-8', errors='replace').read()
for old, new in MAP:
    text = re.sub(r'\b%s\b' % old, new, text)

text = re.sub(r'[ \t]*<l>[^<]*read_dict\s*\(\s*\'\./config/AlgConfig/edge\.json\'[^<]*</l>\r?\n', '', text)
text = load_param_to_loadparams(text)
text, replaced = blob_to_native_threshold(text)


def hoist_allregion_dict(text):
    """Set_Quality_Dll: create AllRegionDict BEFORE its try block.

    The original creates it as the first statement inside try; when anything in
    that block raises (an empty region on a defect-free frame does), the
    dictionary never exists and the trailing
    set_dict_tuple (Quality, 'AllRegion', AllRegionDict) fails with 1302,
    aborting the whole analyse stage. Creating it up front keeps the documented
    semantics (AllRegion is always present, empty when nothing was found) and
    only changes WHERE the empty dictionary is created.
    """
    pat = re.compile(
        r"<l>try</l>\s*\r?\n"
        r"[ \t]*<l>[ \t]*region_features \(SelectedRegions, 'area', area\)</l>\s*\r?\n"
        r"[ \t]*<l>[ \t]*create_dict \(AllRegionDict\)</l>")
    repl = ("<l>create_dict (AllRegionDict)</l>\n"
            "<l>try</l>\n"
            "<l>    region_features (SelectedRegions, 'area', area)</l>")
    text2, n = pat.subn(repl, text, count=1)
    return text2, n == 1


text, hoisted = hoist_allregion_dict(text)


def cv_region_ops_to_native(text):
    """cv_* operators from the cv_region module -> the native HALCON ones.

    The analyse stage of this script walks regions with
    cv_connection / cv_select_shape / cv_union1 / cv_region_features, which live
    in the cv_region module the self-built runtime's package does not carry.
    Each has a native operator with the same argument order and the same
    semantics; the extension package used the cv_* spelling only for speed.
    """
    mapping = [
        ('cv_connection', 'connection'),
        ('cv_select_shape', 'select_shape'),
        ('cv_union1', 'union1'),
        ('cv_region_features', 'region_features'),
    ]
    n = 0
    for old, new in mapping:
        text2, k = re.subn(r'\b%s\b' % old, new, text)
        n += k
        text = text2
    return text, n


text, cv_region_ops = cv_region_ops_to_native(text)

# 4. absolute image paths in the demo `main` -> relative ones. `main` only exists
#    so the script can be run by hand in HDevelop; the shipped copy must not
#    carry a developer's machine paths. Relative paths resolve against the
#    HDevelop working directory.
text, demo_paths = re.subn(r"(read_image\s*\(\s*\w+\s*,\s*')[A-Za-z]:/[^']*?/([^/']+)(')",
                           r'\1./testimages/\2\3', text)

open(DST, 'w', encoding='utf-8', newline='\n').write(text)
print('wrote', DST, len(text), 'bytes')
print('demo image paths made relative:', demo_paths)
print('remaining load_param:', len(re.findall(r'\bload_param\b', text)))
print('LoadParams calls:', len(re.findall(r'\bLoadParams\s*\(', text)))
print('read_dict left:', len(re.findall(r'\bread_dict\b', text)))
print('cv_bin_to_region replaced:', replaced)
print('AllRegionDict hoisted:', hoisted)
print('cv_region ops mapped to native:', cv_region_ops)
