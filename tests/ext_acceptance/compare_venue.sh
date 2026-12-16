#!/usr/bin/env bash
# 验收对比（以 build/acceptance/bin 场地为唯一测试床）。
#
#   我方：场地 literun.exe + 场地 VisionExt（自动发现，无环境变量）
#   官方：官方 hrun.exe + 官方扩展包（机器全局 HALCONEXTENSIONS 指向原仓库）
#
# 用法：
#   bash tests/ext_acceptance/compare_venue.sh          # 全部 5 个验收脚本
#   bash tests/ext_acceptance/compare_venue.sh ac_math  # 只跑匹配的脚本
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
VENUE="$ROOT/build/acceptance/bin"
OFFROOT="C:/Program Files/MVTec/HALCON-24.11-Progress-Steady"
OFF_HRUN="$OFFROOT/bin/x64-win64/hrun.exe"

pass=0; fail=0; failed=""
for h in "$ROOT"/tests/ext_acceptance/ac_cv_a.hdev "$ROOT"/tests/ext_acceptance/ac_cv_b.hdev \
         "$ROOT"/tests/ext_acceptance/ac_cv_b2.hdev "$ROOT"/tests/ext_acceptance/ac_ext_sample.hdev \
         "$ROOT"/tests/ext_acceptance/ac_math.hdev; do
  base="$(basename "$h")"
  if [ $# -gt 0 ] && ! echo "$base" | grep -q "$1"; then continue; fi
  our=$(cd "$VENUE" && ./literun.exe -d "$h" 2>&1)
  off=$("$OFF_HRUN" -d "$h" 2>&1)
  if [ "$our" == "$off" ]; then
    pass=$((pass+1)); echo "PASS $base"
  else
    fail=$((fail+1)); failed="$failed $base"
    echo "FAIL $base"
    diff <(echo "$off") <(echo "$our") | head -10
  fi
done
echo "== pass=$pass fail=$fail$failed"
[ "$fail" == "0" ]
