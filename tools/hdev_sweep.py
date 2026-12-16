"""hdev_sweep.py -- run the whole hrun.exe case matrix and dump the result as JSON.

    python tools/hdev_sweep.py out.json                       # x64-win64 default
    python tools/hdev_sweep.py out.json --runtime <dir>
    python tools/hdev_sweep.py out.json --only "d:smoke.hdev"

The point is acceptance, not unit testing: two runs of the same matrix produce
two JSON files whose entries must be equal field by field (rc / out / err).
See docs/PROGRESS.md for the recorded acceptance results.

The default acceptance combination is this tree's hrun.exe together with this
tree's hdevenginecpp.dll, with halcon/halconc/halconcpp left shipped.  Use
tools/deploy_runtime.ps1 to switch the runtime between that combination and the
shipped baseline instead of copying files by hand:

    powershell -NoProfile -ExecutionPolicy Bypass -File tools\deploy_runtime.ps1 -Shipped
    python tools\hdev_sweep.py baseline.json
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\deploy_runtime.ps1
    python tools\hdev_sweep.py ours.json

Every script is run with cwd = the script's own directory.  That is the
convention tools/hdev_diff.py uses, and it matters: scripts such as
file_list.hdev resolve relative paths, so a different cwd invents differences
that are not there.

Output is normalised before comparison so that handles and pointers do not
count as differences:

    H[0-9A-F]{6,}  ->  H#
    0x[0-9a-f]{6,}  ->  0x#
    -0  ->  0                       (standalone, not -0.5)

The negative zero rule exists because the shipped matrix and pose operators
print -0 for elements whose value is exactly zero, and whether that sign
survives depends on the association order inside its matrix product -- something
no reimplementation can reproduce element by element (measured: hom_mat3d_invert
of a pure translation answers [1,-0,-0,-1,...] where transposing answers
[1,0,0,-1,...]).  IEEE 754 makes -0 and 0 equal, so the rule cannot hide a value
difference.  It cannot affect the pre-existing matrix either: all nine
standalone -0 tokens in the shipped baseline sit in pose_math.hdev and the two
matrix scripts added with it, and none in the other 66 cases.

The handle rule starts at six hex digits, not ten, because a handle is printed
as H%I64X of an opaque per-process value: the shipped runtime hands out
0x203B4890010-style numbers while HalconLite numbers its handles from a much
smaller counter (0x6040A0), so a ten digit rule silently let every handle
through as a difference.  Measured over the whole 66 case matrix, the shipped
baseline contains no H-prefixed hex token shorter than ten digits and every
short one on our side is a handle outside any quoted literal, so the wider rule
cannot swallow real string data.

A timeout is recorded as rc == "TIMEOUT" rather than raising, because a
blocking modal error box is exactly the failure this matrix is meant to catch.
"""
from __future__ import annotations

import argparse
import glob
import json
import os
import re
import subprocess
import sys

HANDLE = re.compile(r'\bH[0-9A-F]{6,}\b')
PTR = re.compile(r'0[xX][0-9a-fA-F]{6,}')
NEGZERO = re.compile(r'(?<![\d.])-0(?![\d.])')

SCRIPTS = ['-d', '-j', '-v', '-l', '-b', '-W']


def normalize(text):
    return NEGZERO.sub('0', PTR.sub('0x#', HANDLE.sub('H#', text)))


def run(hrun, args, workdir, timeout):
    try:
        p = subprocess.run([hrun] + args, cwd=workdir, capture_output=True,
                           text=True, errors='replace', timeout=timeout)
        return {'rc': p.returncode, 'out': normalize(p.stdout),
                'err': normalize(p.stderr)}
    except subprocess.TimeoutExpired:
        return {'rc': 'TIMEOUT', 'out': '', 'err': ''}


def cases(repo):
    """(name, argv) pairs.  Names are stable so two runs line up."""
    test_dir = os.path.join(repo, 'tests', 'hdev')
    out = []

    for path in sorted(glob.glob(os.path.join(test_dir, '*.hdev'))):
        out.append(('d:' + os.path.basename(path), ['-d', os.path.basename(path)]))

    chk = 'cli_check.hdev'
    for opt in (['-d', '-P'], ['-d', '-j'], ['-d', '-v'], ['-d', '-l'],
                ['-d', '-b'], ['-d', '-W'], ['-d', '--no-spinlocks'],
                ['-c', 'cli_check_height'], ['-c', 'NoSuchVar'],
                ['-p', '.'], ['-D', 'Foo=1'],
                ['-d', '-t', 'Worker'], ['-d', '-t', 'NoSuch']):
        out.append(('opt:' + ' '.join(opt), opt + [chk]))

    for argv in (['-h'], ['--help'], ['-V'], ['--version'], ['-Z'],
                 [os.path.join(test_dir, 'no_such_script.hdev')]):
        out.append(('cli:' + ' '.join(os.path.basename(a) for a in argv), argv))

    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('out')
    # The acceptance runtime lives next to the repository, not inside it:
    # <desktop>\source\halconLite -> <desktop>\x64-win64
    ap.add_argument('--runtime', default=os.path.join(
        os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(
            os.path.abspath(__file__))))), 'x64-win64'))
    ap.add_argument('--timeout', type=int, default=120)
    ap.add_argument('--only', default=None)
    opts = ap.parse_args()

    repo = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    runtime = os.path.abspath(opts.runtime)
    hrun = os.path.join(runtime, 'hrun.exe')
    if not os.path.isfile(hrun):
        print('hrun.exe not found in %s' % runtime, file=sys.stderr)
        return 2

    workdir = os.path.join(repo, 'tests', 'hdev')
    result = {}
    for name, argv in cases(repo):
        if opts.only and opts.only not in name:
            continue
        result[name] = run(hrun, argv, workdir, opts.timeout)

    with open(opts.out, 'w', encoding='utf-8') as fh:
        json.dump(result, fh, indent=1, sort_keys=True, ensure_ascii=False)

    stuck = [k for k, v in result.items() if v['rc'] == 'TIMEOUT']
    print('cases   : %d' % len(result))
    print('timeouts: %d %s' % (len(stuck), stuck))
    print('written : %s' % opts.out)
    return 0


if __name__ == '__main__':
    sys.exit(main())