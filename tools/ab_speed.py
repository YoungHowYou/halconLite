# -*- coding: utf-8 -*-
"""A/B wall-clock comparison: self-built vs shipped HALCON, alternating runs.

Runs el_engine.exe (self-built runtime) and el_engine_ofc.exe (shipped SDK)
alternately N times each and reports per-run times plus min/median.
"""
import os
import statistics
import subprocess
import sys
import time

ROOT = r'C:/Users/haoyu.yang/Desktop/source/halconLite'
VENUE = ROOT + r'/build/acceptance/bin'
TEST = ROOT + r'/build/acceptance/test'
OFC = ROOT + r'/build/acceptance/test/ofc/el_engine_ofc.exe'
OURS = VENUE + r'/el_engine.exe'
RUNTIME = r'C:\Program Files\MVTec\HALCON-24.11-Progress-Steady\bin\x64-win64'

ROUNDS = int(sys.argv[1]) if len(sys.argv) > 1 else 3


def run(exe, official):
    env = dict(os.environ)
    if official:
        env['PATH'] = RUNTIME + ';' + env.get('PATH', '')
    t0 = time.time()
    r = subprocess.run([exe], capture_output=True, timeout=600, env=env, cwd=TEST)
    dt = time.time() - t0
    ok = r.returncode == 0 and b'EL ENGINE OK' in r.stdout
    return dt, ok


ours, ofc = [], []
for i in range(ROUNDS):
    d, ok = run(OURS, False)
    ours.append(d)
    print('round %d  ours  %.2fs  %s' % (i + 1, d, 'ok' if ok else 'FAILED'))
    d, ok = run(OFC, True)
    ofc.append(d)
    print('round %d  ofc   %.2fs  %s' % (i + 1, d, 'ok' if ok else 'FAILED'))

print()
for label, xs in (('ours', ours), ('official', ofc)):
    print('%-9s min %.2fs  median %.2fs  mean %.2fs  max %.2fs' %
          (label, min(xs), statistics.median(xs), statistics.mean(xs), max(xs)))
ratio = statistics.median(ours) / statistics.median(ofc)
print('median ratio ours/official = %.3f' % ratio)
