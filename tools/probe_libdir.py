# -*- coding: utf-8 -*-
"""Run the adapted script through literun inside the JiaDing lib folder, to tell
an environment difference from an interface problem."""
import os
import re
import subprocess
import sys
import time

sys.stdout.reconfigure(encoding='utf-8', errors='replace')

LIB = 'C:/Users/haoyu.yang/Desktop/source/mloptic/JiaDing/src/extlib/IQMetrics/lib_release'
ROOT = 'C:/Users/haoyu.yang/Desktop/source/halconLite'
SCRIPT = LIB + '/hdev/BackLightCracks_lite.hdev'
OUT = LIB + '/hdev/_selftest.hdev'

data = open(SCRIPT, encoding='utf-8', errors='replace').read()
main = '''<procedure name="main">
<interface/>
<body>
<l>create_dict (ParmDict)</l>
<l>create_dict (Mm)</l>
<l>set_dict_tuple (ParmDict, 'Model', Mm)</l>
<l>create_dict (Mp)</l>
<l>set_dict_tuple (Mm, 'Path', Mp)</l>
<l>set_dict_tuple (Mp, 'Value', 'C:/Users/haoyu.yang/Desktop/source/mloptic/JiaDing/src/extlib/IQMetrics/lib_release/config/AlgConfig/task1_best.xml')</l>
<l>count_seconds (T0)</l>
<l>Detection_init (ParmDict, ResourceDictHandle, OutJson, Ex)</l>
<l>count_seconds (T1)</l>
<l>read_image (I1, 'C:/Users/haoyu.yang/Desktop/data/huan/111/111/top1-100.png')</l>
<l>read_image (I2, 'C:/Users/haoyu.yang/Desktop/data/huan/111/111/top2-500.png')</l>
<l>read_image (I3, 'C:/Users/haoyu.yang/Desktop/data/huan/111/111/top3-300.png')</l>
<l>read_image (I4, 'C:/Users/haoyu.yang/Desktop/data/huan/111/111/bottom1-50.png')</l>
<l>read_image (I5, 'C:/Users/haoyu.yang/Desktop/data/huan/111/111/bottom2-500.png')</l>
<l>read_image (I6, 'C:/Users/haoyu.yang/Desktop/data/huan/111/111/bottom3-50.png')</l>
<l>concat_obj (I1, I2, CA)</l>
<l>concat_obj (CA, I3, CB)</l>
<l>concat_obj (CB, I4, CC)</l>
<l>concat_obj (CC, I5, CD)</l>
<l>concat_obj (CD, I6, Images)</l>
<l>count_seconds (T2)</l>
<l>Detection_process (Images, SaveImage, DispImage, '123456', ParmDict, ResourceDictHandle, AllQuality, OutParmDict, Ex2)</l>
<l>count_seconds (T3)</l>
<l>TInit := T1 - T0</l>
<l>TProc := T3 - T2</l>
<l>Result := Ex2</l>
</body>
</procedure>'''
m = re.search(r'<procedure name="main">.*?</procedure>', data, re.S)
open(OUT, 'w', encoding='utf-8', newline='\n').write(data[:m.start()] + main + data[m.end():])

t0 = time.time()
r = subprocess.run([ROOT + '/build/acceptance/bin/literun.exe', '-d', 'hdev/_selftest.hdev'],
                   capture_output=True, timeout=900, cwd=LIB)
out = (r.stdout + r.stderr).decode('utf-8', 'replace')
print('literun in lib_release: rc=%d  %.1fs' % (r.returncode, time.time() - t0))
for line in out.splitlines():
    s = line.strip()
    if s.startswith(('Ex', 'Ex2', 'TInit', 'TProc', 'Result', 'Error')):
        print('  ' + s[:170])
os.remove(OUT)
