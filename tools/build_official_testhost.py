# -*- coding: utf-8 -*-
"""Build the ORIGINAL MLDefectDetectionTest project against the self-built
MLDefectDetection.dll, for one configuration (Debug|x64 or Release|x64).

The shipped project references ..\\MLDefectDetection\\MLDefectDetection.vcxproj
through a ProjectReference. This copy keeps every compiler/linker setting of the
original and replaces only that reference by an AdditionalDependencies entry for
our import library, plus the include/lib search paths. Nothing in the original
tree is modified.

Usage:  python tools/build_official_testhost.py [Debug|Release]

Debug builds against the /MD runtime like the shipped project does (its props
force MultiThreadedDLL even for Debug, because the static dependencies ship as
Release-only). The exe is written into the deployment folder under a
configuration-specific name so both builds can be run side by side.
"""
import os
import re
import shutil
import subprocess
import sys

sys.stdout.reconfigure(encoding='utf-8', errors='replace')

CONFIG = sys.argv[1] if len(sys.argv) > 1 else 'Release'

SRC = ('C:/Users/haoyu.yang/Desktop/source/mloptic/IQMetrics/src/'
       'MLDefectDetectionTest')
ROOT = 'C:/Users/haoyu.yang/Desktop/source/halconLite'
DST = ROOT + '/build/mldefect/testhost_' + CONFIG.lower()
DEPLOY = ROOT + '/build/acceptance/bin/MLDefect'
LITE_LIB = ROOT + '/build/mldefect/bin/' + CONFIG
OUT_NAME = 'MLDefectDetectionTest' + ('' if CONFIG == 'Release' else '_debug') + '.exe'
MSBUILD = ('C:/Program Files (x86)/Microsoft Visual Studio/2019/Community/'
           'MSBuild/Current/Bin/MSBuild.exe')

BS = chr(92)
proj = open(SRC + '/MLDefectDetectionTest.vcxproj', encoding='utf-8').read()

# 1) drop the ProjectReference to the in-tree implementation
proj = re.sub(r'\s*<ProjectReference[^>]*>.*?</ProjectReference>', '', proj, flags=re.S)

# 2) link our import library, add its directory
proj = proj.replace(
    '<AdditionalDependencies>opencv_core.lib;opencv_imgproc.lib;opencv_imgcodecs.lib;%(AdditionalDependencies)</AdditionalDependencies>',
    '<AdditionalDependencies>MLDefectDetection.lib;opencv_core.lib;opencv_imgproc.lib;opencv_imgcodecs.lib;%(AdditionalDependencies)</AdditionalDependencies>')
proj = proj.replace(
    '<AdditionalLibraryDirectories>$(MLDD_CV_LIB);%(AdditionalLibraryDirectories)</AdditionalLibraryDirectories>',
    '<AdditionalLibraryDirectories>' + LITE_LIB.replace('/', BS) +
    ';$(MLDD_CV_LIB);%(AdditionalLibraryDirectories)</AdditionalLibraryDirectories>')

# 3) the props/include paths are relative to the ORIGINAL project directory
props_path = (SRC + '/../MLDefectDetection/MLDefectDetection.props').replace('/', BS)
proj = proj.replace(
    '<Import Project="$(ProjectDir)..' + BS + 'MLDefectDetection' + BS + 'MLDefectDetection.props" />',
    '<Import Project="' + props_path + '" />')

hdr = (SRC + '/../../IQMetrics/include/MLDefectDetection').replace('/', BS)
json_dir = (SRC + '/../extlib/json').replace('/', BS)
proj = proj.replace('$(ProjectDir)..' + BS + '..' + BS + 'IQMetrics' + BS + 'include' + BS + 'MLDefectDetection', hdr)
proj = proj.replace('$(ProjectDir)..' + BS + 'extlib' + BS + 'json', json_dir)

# 4) write the exe straight into the deployment folder
proj = proj.replace('<OutDir>$(SolutionDir)$(Platform)' + BS + '$(Configuration)' + BS + '</OutDir>',
                    '<OutDir>' + DEPLOY.replace('/', BS) + BS + '</OutDir>')
proj = proj.replace('<IntDir>$(SolutionDir)obj' + BS + '$(ProjectName)' + BS + '$(Platform)' + BS + '$(Configuration)' + BS + '</IntDir>',
                    '<IntDir>' + DST.replace('/', BS) + BS + 'obj' + BS + '</IntDir>')
# configuration-specific output name
proj = proj.replace('<TargetName>$(ProjectName)</TargetName>', '<TargetName>$(ProjectName)</TargetName>')
if '<TargetName>' not in proj:
    proj = proj.replace('<PropertyGroup Label="UserMacros" />',
                        '<PropertyGroup Label="UserMacros" />' + chr(10) + '  <PropertyGroup>' +
                        chr(10) + '    <TargetName>' + OUT_NAME.rsplit('.', 1)[0] + '</TargetName>' +
                        chr(10) + '  </PropertyGroup>')

shutil.rmtree(DST, ignore_errors=True)
os.makedirs(DST, exist_ok=True)
shutil.copy2(SRC + '/main.cpp', DST + '/main.cpp')
open(DST + '/MLDefectDetectionTest.vcxproj', 'w', encoding='utf-8', newline='\r\n').write(proj)
print('project written to', DST, '| config', CONFIG)

rc = subprocess.run([MSBUILD, 'MLDefectDetectionTest.vcxproj',
                     '/p:Configuration=' + CONFIG, '/p:Platform=x64',
                     '/nologo', '/v:minimal'],
                    cwd=DST, capture_output=True, text=True,
                    encoding='utf-8', errors='replace')
print((rc.stdout or '')[-1500:])
print((rc.stderr or '')[-400:])
print('msbuild rc =', rc.returncode)
