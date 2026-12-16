# -*- coding: utf-8 -*-
"""Publish the self-built MLDefectDetection build into the JiaDing dependency
tree, following the layout that tree already uses:

    extlib/IQMetrics/
      include/MLDefectDetection/   (headers, already there -- untouched)
      lib_debug/                   Debug configuration payload
      lib_release/                 Release configuration payload

Each lib_<config>/ gets, in the order the existing entries use:
  - MLDefectDetection.dll / .lib / .exp      (our build, per configuration)
  - MLDefectDetectionTest.exe                (the shipped test host, per config)
  - the runtime DLLs the module loads: litecore, litecpp, litecapi,
    litedevengine (flat, like libopenblas/openvino sit there)
  - the extension package folder VisionExt/ plus, FLAT in the same directory,
    every runtime DLL that package needs (muparser, hwloc, OpenCV ...). The
    package DLL is loaded with plain LoadLibraryA, so its dependencies are
    resolved against the host executable's directory -- on the acceptance venue
    those files sit next to hrun.exe for exactly this reason.
  - hdev/ + config/AlgConfig/                (script + model; the DLL resolves
                                              both relative to its own folder)

Usage: python tools/deploy_to_jiading.py [Debug|Release|both]
"""
import os
import shutil
import sys

sys.stdout.reconfigure(encoding='utf-8', errors='replace')

ROOT = 'C:/Users/haoyu.yang/Desktop/source/halconLite'
DST_ROOT = 'C:/Users/haoyu.yang/Desktop/source/mloptic/JiaDing/src/extlib/IQMetrics'
VENUE = ROOT + '/build/acceptance/bin'
LITE_BIN = ROOT + '/build/vs2019-x64/out/bin/Release'
MODEL_SRC = ROOT + '/build/acceptance/bin/MLDefect/config/AlgConfig'
CONFIGS = ['Debug', 'Release'] if (len(sys.argv) < 2 or sys.argv[1] == 'both') else [sys.argv[1]]


for cfg in CONFIGS:
    dst = os.path.join(DST_ROOT, 'lib_' + cfg.lower())
    build = ROOT + '/build/mldefect/bin/' + cfg
    print('=== %s -> %s' % (cfg, dst))

    # 1) our module: dll + import lib + exp, exactly like the other modules
    for ext in ('.dll', '.lib', '.exp'):
        src = os.path.join(build, 'MLDefectDetection' + ext)
        if os.path.exists(src):
            shutil.copy2(src, os.path.join(dst, 'MLDefectDetection' + ext))
            print('   MLDefectDetection' + ext)

    # 2) the test host, per configuration
    for name in ('MLDefectDetectionTest.exe', 'MLDefectDetectionTest_debug.exe'):
        src = os.path.join(build, name)
        if os.path.exists(src):
            shutil.copy2(src, os.path.join(dst, 'MLDefectDetectionTest.exe'))
            print('   MLDefectDetectionTest.exe  (%s)' % name)
            break

    # 3) runtime DLLs (flat, like the other third-party payloads)
    for name in ('litecore.dll', 'litecpp.dll', 'litecapi.dll', 'litedevengine.dll'):
        shutil.copy2(os.path.join(LITE_BIN, name), os.path.join(dst, name))
        print('   ' + name)

    # 4) extension package folder (fresh copy)
    vision_dst = os.path.join(dst, 'VisionExt')
    shutil.rmtree(vision_dst, ignore_errors=True)
    shutil.copytree(os.path.join(VENUE, 'VisionExt'), vision_dst)
    print('   VisionExt/ (%d files)' % len(os.listdir(vision_dst)))

    # 5) the package's own dependencies, FLAT next to the host exe. Copied from
    #    the venue bin root (where the venue deployment keeps them) and from the
    #    package folder; existing files are left alone so the tree's own
    #    third-party builds (openvino/intel plugin/tbb) keep working.
    wanted = []
    for src_dir in (VENUE, os.path.join(VENUE, 'VisionExt')):
        if not os.path.isdir(src_dir):
            continue
        for name in os.listdir(src_dir):
            low = name.lower()
            if not low.endswith('.dll'):
                continue
            if name.lower() == 'visionext.dll' or name.startswith('h'):
                continue  # skip the package itself and the venue's halcon-named dlls
            if any(k in low for k in ('muparser', 'hwloc', 'opencv', 'openvino', 'tbb')):
                wanted.append(os.path.join(src_dir, name))
    added = 0
    for src in sorted(set(wanted)):
        name = os.path.basename(src)
        target = os.path.join(dst, name)
        if not os.path.exists(target):
            shutil.copy2(src, target)
            added += 1
    print('   package dependencies added flat: %d' % added)

    # 6) script + model so the DLL is self-contained in this folder
    hdev_dst = os.path.join(dst, 'hdev')
    os.makedirs(hdev_dst, exist_ok=True)
    shutil.copy2(ROOT + '/integrations/MLDefectDetection/hdev/BackLightCracks_lite.hdev',
                 os.path.join(hdev_dst, 'BackLightCracks_lite.hdev'))
    cfg_dst = os.path.join(dst, 'config', 'AlgConfig')
    os.makedirs(cfg_dst, exist_ok=True)
    for name in ('task1_best.xml', 'task1_best.bin'):
        src = os.path.join(MODEL_SRC, name)
        if os.path.exists(src):
            shutil.copy2(src, os.path.join(cfg_dst, name))
    print('   hdev/ + config/AlgConfig/task1_best.{xml,bin}')

print('done')
