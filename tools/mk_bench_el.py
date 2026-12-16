# -*- coding: utf-8 -*-
"""Build a timing copy of EL.hdev: the main procedure reports how long
Detection_init and Detection_process take, so the two runtimes can be compared
per phase without touching the original script."""
import re

SRC = r'C:/Users/haoyu.yang/Desktop/source/halconLite/build/acceptance/test/EL.hdev'
DST = r'C:/Users/haoyu.yang/Desktop/source/halconLite/build/acceptance/test/_bench_el.hdev'

data = open(SRC, encoding='utf-8').read()

main_start = data.index('<procedure name="main">')
main_end = data.index('</procedure>', main_start)
main = data[main_start:main_end]

new_main = '''<procedure name="main">
<interface/>
<body>
<l>read_image (Image, './BottomMultiChannelImage.png')</l>
<l>create_dict (ParmDict)</l>
<l>count_seconds (T0)</l>
<l>Detection_init (ParmDict, ResourceDictHandle, ParmDict, Exception)</l>
<l>count_seconds (T1)</l>
<l>Detection_process (Image, SaveImage, DispImage, int(T1), ParmDict, ResourceDictHandle, AllQuality, RegionDict, Exception)</l>
<l>count_seconds (T2)</l>
<l>TInit := T1 - T0</l>
<l>TProc := T2 - T1</l>
<l>Result := TInit</l>
</body>'''

merged = data[:main_start] + new_main + data[main_end:]
open(DST, 'w', encoding='utf-8', newline='\n').write(merged)
print('wrote', DST)
