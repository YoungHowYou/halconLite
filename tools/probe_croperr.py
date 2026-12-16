import subprocess, os, tempfile, re
HDR = '''<?xml version="1.0" encoding="utf-8"?>
<hdevelop file_version="1.2" halcon_version="24.11.3.0">
<procedure name="main">
<interface/>
<body>
<l>read_image (Im, 'zeiss1')</l>
%s
</body>
</procedure>
</hdevelop>
'''
cases = {
 "cr_r1neg":   "<l>crop_rectangle1 (Im, P, -1, 20, 40, 60)</l>",
 "cr_c1neg":   "<l>crop_rectangle1 (Im, P, 10, -1, 40, 60)</l>",
 "cr_r2neg":   "<l>crop_rectangle1 (Im, P, 10, 20, -1, 60)</l>",
 "cr_c2neg":   "<l>crop_rectangle1 (Im, P, 10, 20, 40, -1)</l>",
 "cr_rrev":    "<l>crop_rectangle1 (Im, P, 40, 20, 10, 60)</l>",
 "cr_crev":    "<l>crop_rectangle1 (Im, P, 10, 60, 40, 20)</l>",
 "cp_rneg":    "<l>crop_part (Im, P, -5, -5, 10, 10)</l>",
 "cp_cneg":    "<l>crop_part (Im, P, 5, -5, 10, 10)</l>",
 "cp_wneg":    "<l>crop_part (Im, P, 10, 20, -1, 10)</l>",
 "cp_hneg":    "<l>crop_part (Im, P, 10, 20, 10, -1)</l>",
 "cp_wzero":   "<l>crop_part (Im, P, 10, 20, 0, 10)</l>\n<l>get_image_size (P, W, H)</l>",
 "cp_hzero":   "<l>crop_part (Im, P, 10, 20, 10, 0)</l>\n<l>get_image_size (P, W, H)</l>",
 "cp_exact":   "<l>crop_part (Im, P, 0, 0, 679, 557)</l>\n<l>get_image_size (P, W, H)</l>",
}
env = dict(os.environ); env["HALCONEXTENSIONS"] = ""
exes = {"ship": r"bin\hrun.exe", "ours": r"build\vs2019-x64\out\bin\Release\hrun.exe"}
bad = 0
for name, body in cases.items():
    p = os.path.join(tempfile.gettempdir(), "hdev_%s.hdev" % name)
    open(p, "w", encoding="utf-8").write(HDR % body)
    res = {}
    for tag, exe in exes.items():
        r = subprocess.run([exe, "-d", p], capture_output=True, text=True, env=env)
        s = (r.stdout or "") + (r.stderr or "")
        m = re.search(r"Error #(\d+)", s)
        if m: res[tag] = "ERR#" + m.group(1)
        else: res[tag] = "|".join(l.strip() for l in s.splitlines() if re.match(r"^[A-Z]\w*\s+:", l))
    flag = "" if res["ship"] == res["ours"] else "   <<< DIFF"
    if flag: bad += 1
    print("%-10s ship=%-24s ours=%-24s%s" % (name, res["ship"][:24], res["ours"][:24], flag))
print("differing", bad)
