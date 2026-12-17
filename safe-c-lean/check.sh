#!/bin/bash
# The Lean gate: the model builds, every file in SafeC/ and SafeCxx/ is imported (lake builds only what SafeC.lean and
# SafeCxx.lean reach), no proof is skipped or assumed, and every recipient the compiler lists has a row in the model.
set -o pipefail; cd "$(dirname "$0")" || exit 1; bad=0
for lib in SafeC SafeCxx; do
  for f in "$lib"/*.lean; do m=$lib.$(basename "$f" .lean); grep -rqw "import $m" "$lib.lean" "$lib" || { echo "not imported: $f"; bad=1; }; done
done
grep -rnwE --include='*.lean' 'sorry|admit|axiom|native_decide|implemented_by|extern' SafeC SafeC.lean SafeCxx SafeCxx.lean && bad=1

# Recipients: each kind marked Merge in SafeCXXKinds.def (a place several borrows meet) must have a row in
# SafeCxx/Recipients.lean naming the construct and theorems that cover it, and each row must be a Merge kind.
def=../clang/include/clang/Sema/SafeCXXKinds.def
merge=$(tr '\n' ' ' < "$def" | grep -oE 'SAFE_CXX_KIND\([[:space:]]*[A-Za-z]+[[:space:]]*,[[:space:]]*Merge[[:space:]]*,' |
  sed -E 's/SAFE_CXX_KIND\([[:space:]]*([A-Za-z]+).*/\1/' | sort -u)
rows=$(grep -oE '^[[:space:]]*row "[A-Za-z]+"' SafeCxx/Recipients.lean | sed -E 's/.*"([A-Za-z]+)"/\1/' | sort -u)
if [ -z "$merge" ]; then echo "recipients: no Merge kind found in $def"; bad=1; fi
missing=$(comm -23 <(echo "$merge") <(echo "$rows")); stale=$(comm -13 <(echo "$merge") <(echo "$rows"))
for k in $missing; do echo "recipient with no row in SafeCxx/Recipients.lean: $k"; bad=1; done
for k in $stale; do echo "row in SafeCxx/Recipients.lean for a kind that is not Merge: $k"; bad=1; done
[ -z "$missing$stale" ] && [ -n "$merge" ] && echo "recipients: $(echo "$merge" | wc -l | tr -d ' ') Merge kinds, each with a row"

lake build 2>&1 | tail -3 || bad=1
exit $bad
