#!/bin/bash
# The "no checks left" claim for __bounds_proven under Safe C++: libc++ keeps
# its hardening checks and the optimizer removes the ones Sema proved. Builds
# proven.cpp at -O2 against the SDK's libc++ (-fsafe-cxx sets hardening FAST)
# and counts the hardening traps (llvm.trap) left per function: 0 in every
# proven_ function, at least 1 in every control_ one (so the count still sees
# them). UBSan traps (llvm.ubsantrap: null, overflow) are not bounds checks
# and are listed apart. Then checks itself: with -DSELFTEST, a proven_
# function that is not provable must make it fail.
#   CXX=path/to/clang++ bash clang/utils/safe-cxx/bounds-proven/measure.sh
H=$(cd "$(dirname "$0")" && pwd); R=$(cd "$H/../../../.." && pwd)
C=${CXX:-$R/build.noindex/bin/clang++}; S=$(xcrun --show-sdk-path 2>/dev/null)
F=(-fsafe-cxx -std=c++20 ${S:+-isysroot "$S"})

# Every proven_ function is proven by Sema (an unproven one is an error).
"$C" "${F[@]}" -fsyntax-only "$H/proven.cpp" || { echo "FAIL proven.cpp does not compile"; exit 1; }

# One line per function: traps, ubsan traps, name.
count() {
  "$C" "${F[@]}" -O2 -S -emit-llvm -o - "$@" "$H/proven.cpp" |
    awk '/^define/ { match($0, /@[^(]+/); f = substr($0, RSTART + 1, RLENGTH - 1); t[f] = 0; u[f] = 0 }
         /call void @llvm\.trap\(/ { t[f]++ } /@llvm\.ubsantrap\(/ { u[f]++ }
         END { for (k in t) if (k ~ /proven_|control_/) print t[k], u[k], k }' | sort -k3
}
# Fails when a proven_ function keeps a trap or a control_ one has none.
judge() {
  awk '{ n = $3; match(n, /^_Z[0-9]+/); l = substr(n, 3, RLENGTH - 2) + 0; n = substr(n, RLENGTH + 1, l) }
       $3 ~ /proven_/ && $1 != 0 { print "FAIL " n ": " $1 " bounds traps left"; bad++ }
       $3 ~ /control_/ && $1 == 0 { print "FAIL " n ": no trap; the count sees nothing"; bad++ }
       { printf "%-36s %s traps, %s ubsan\n", n, $1, $2 }
       END { exit bad > 0 }'
}
rows=$(count) || { echo "FAIL -O2 build"; exit 1; }
[ -n "$rows" ] || { echo "FAIL no functions counted"; exit 1; }
printf '%s\n' "$rows" | judge; ok=$?
self=$(count -DSELFTEST | judge 2>&1); selfok=$?
if [ $selfok = 0 ] || ! printf '%s\n' "$self" | grep -q "FAIL proven_selftest_unchecked"; then
  echo "FAIL self-test: an unprovable proven_ function passed"; ok=1
else
  printf '%s\n' "$self" | grep "FAIL proven_selftest" | sed 's/^/self-test (expected): /'
fi
p=$(printf '%s\n' "$rows" | grep -c proven_); c=$(printf '%s\n' "$rows" | grep -c control_)
echo "bounds-proven: $p proven functions, $c controls, $([ $ok = 0 ] && echo ok || echo FAILED)"
exit $ok
