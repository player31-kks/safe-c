#!/bin/bash
# The 19 adversarial use-after-free cases of P4415R0 Appendix A under -fsafe-cxx. Each case must give the
# result recorded in expected.txt: its first error message exactly, or "accepted". Fails on any change, a
# missing case, or a case file with no line in expected.txt.
#   CXX=path/to/clang++ bash clang/utils/safe-cxx/p4415/run.sh
H=$(cd "$(dirname "$0")" && pwd); R=$(cd "$H/../../../.." && pwd)
C=${CXX:-$R/build.noindex/bin/clang++}; S=$(xcrun --show-sdk-path 2>/dev/null)
n=0; refused=0; bad=0
while IFS='|' read -r id right want; do
  case $id in ''|'#'*) continue ;; esac
  n=$((n+1)); f="$H/$id.cpp"
  [ -f "$f" ] || { echo "FAIL $id: no $id.cpp"; bad=$((bad+1)); continue; }
  out=$("$C" -fsafe-cxx -std=c++20 -fsyntax-only ${S:+-isysroot "$S"} "$f" 2>&1); rc=$?
  first=$(printf '%s\n' "$out" | grep -m1 'error: ' | sed 's/^.*error: //')
  if [ $rc = 0 ]; then got=accepted; else got=$first; refused=$((refused+1)); fi
  [ "$got" = "$want" ] || { echo "FAIL $id: expected '$want', got '${got:-exit $rc with no error line}'"; bad=$((bad+1)); }
done < "$H/expected.txt"
# A case file nobody listed would never run.
for f in "$H"/*.cpp; do
  grep -q "^$(basename "$f" .cpp)|" "$H/expected.txt" || { echo "FAIL $(basename "$f"): not in expected.txt"; bad=$((bad+1)); }
done
[ $n = 19 ] || { echo "FAIL $n cases in expected.txt, the paper has 19"; bad=$((bad+1)); }
echo "p4415: $refused of $n refused, $bad wrong"
[ $bad = 0 ]
