#!/bin/bash
# Every Safe C gate, against one built compiler, with one line per gate. Exits non-zero if any gate fails.
#   clang/utils/safe-c/check-all.sh            all gates
#   clang/utils/safe-c/check-all.sh lit docs   only the gates named
# SAFEC=path/to/clang picks the compiler (default build.noindex/bin/clang); the lit gate uses that build's llvm-lit.
R=$(cd "$(dirname "$0")/../../.." && pwd); cd "$R" || exit 1
export SAFEC=${SAFEC:-$R/build.noindex/bin/clang}; export SDKROOT=${SDKROOT:-$(xcrun --show-sdk-path 2>/dev/null)}
B=$(dirname "$(dirname "$SAFEC")")
LOG=$(mktemp -d); fails=0

# name | command. Each command's last line of output is shown; its exit status decides pass or fail.
GATES=(
  # Every Safe C / Safe C++ test at any depth (CIR/CodeGen, SemaCXX, Headers, APINotes too), by name or by
  # the flag on its RUN line; lit-tests.sh fails when it finds fewer than exist today.
  "lit|T=\$(bash clang/utils/safe-c/lit-tests.sh) && $B/bin/llvm-lit -s \$T clang/test/Sema/LifetimeSafety clang/test/BoundsSafety"
  "headers|cmp clang/lib/Headers/safec.h safe-c-std/safec.h && echo 'safec.h: both copies identical' && bun clang/utils/safe-c/libc/apinotes-sync.ts"
  "libc|bash clang/utils/safe-c/libc/check.sh"
  "misuse|bash safe-c-std/misuse/check.sh"
  "docs|bun clang/utils/safe-c/gen-readme.ts --check && bun clang/utils/safe-cxx/gen-errors.ts --check && bun clang/utils/safe-c/docs-check.ts && bun clang/utils/safe-c/prose-check.ts"
  # Every Safe C error code (SafeCErrors.def) has a program in errors/ that the compiler refuses with it.
  "cerrors|bun clang/utils/safe-c/gen-errors.ts --check"
  "corpus|bun clang/utils/safe-c/corpus/check.ts"
  # The same programs against glibc's headers, which say nothing about sizes (issues 5 to 7).
  # The corpus against libcs whose headers say nothing about sizes, by Ubuntu's packages (libc-headers.sh).
  "glibc|bun clang/utils/safe-c/corpus/check.ts --libc=glibc"
  "musl|bun clang/utils/safe-c/corpus/check.ts --libc=musl"
  "picolibc|bun clang/utils/safe-c/corpus/check.ts --libc=picolibc"
  # On Linux, natively: what glibc accepts and macOS rejects, and every accepted program, run under ASan.
  "linux|bun clang/utils/safe-c/corpus/check.ts --linux --audit"
  "holes|bash clang/utils/safe-c/holes/check.sh"
  # 200 random programs on fixed seeds (fuzz.sh fails on a hole, and when nearly nothing compiles: the
  # generator rotted unnoticed once, when the language changed and no gate ran it).
  "fuzz|FUZZ_OUT=\$(mktemp -d) bash clang/utils/safe-c/fuzz/fuzz.sh 1000 200 gate"
  # Random integer casts, sums and guards in __bounds_proven functions, run on boundary values.
  "intfuzz|bun clang/utils/safe-c/fuzz/int.ts $B/bin/clang 1 20000"
  "cve|bash clang/utils/safe-c/cve/run.sh"
  "ports|bash safe-c-notes/ports/test-ports.sh"
  "types|bash safe-c-types/check.sh"
  "races|bash clang/utils/safe-c/races/check.sh"
  "std|bash safe-c-std/tests/run.sh"
  "everyday|bash clang/utils/safe-c/everyday/check.sh"
  # Programs from a port of the Linux kernel: what was fixed stays fixed, and code beside it stays refused.
  "kernel|bun clang/utils/safe-c/kernel/check.ts"
  "migrate|bash clang/utils/safe-c/migrate/check.sh"
  "lean|bash safe-c-lean/check.sh"
  # Safe C++: every bad/ program rejected, good/ compiles, trap/ builds and traps; then the member matrix (no hole,
  # no wrong lifetime error on a std member beyond known-wrong-errors.txt).
  "cxx|CXX=$B/bin/clang++ bash clang/utils/safe-cxx/spike/run.sh && SAFECXX=$B/bin/clang++ bun clang/utils/safe-cxx/matrix/matrix.ts --check"
  # Safe C++ respellings: each bad/ program rewritten into equivalent spellings (s.operator[](i), a class
  # derived from the std type, a same-type cast, ...) must stay refused; fails on any HOLE or compiler crash.
  # The default sample (400 programs per transform, about 8,000 mutants) takes about 17 minutes on 10 cores.
  "respell|bun clang/utils/safe-cxx/respell/respell.ts --check --cxx $B/bin/clang++"
  # Safe C++ across files: disagreeing declarations fail to link or stop at startup.
  "cxxlink|CXX=$B/bin/clang++ bash clang/utils/safe-cxx/link/check.sh"
  # Every Stmt/Expr kind in StmtNodes.td has one row in SafeCXXKinds.def, every Refused kind C++ can reach has a
  # census test that shows it refused, and every function a row cites exists (clang/utils/safe-cxx/kinds).
  "kinds|bun clang/utils/safe-cxx/kinds/check.ts"
  "cxxconform|CXX=$B/bin/clang++ bun clang/utils/safe-cxx/conformance/gen.ts --check"
  # The Safe C++ hole judges still call a known race and a known UBSan error a HOLE (plain clang++ as the checker).
  # __bounds_proven under Safe C++: no libc++ bounds trap left at -O2 in a proven function, and the count still
  # sees the trap in an unproven one (clang/utils/safe-cxx/bounds-proven).
  "cxxbounds|CXX=$B/bin/clang++ bash clang/utils/safe-cxx/bounds-proven/measure.sh"
  "cxxjudge|bash clang/utils/safe-cxx/holes/selftest.sh"
  "asmtable|bun clang/utils/safe-c/check-asm-table.ts"
  # The 19 adversarial cases of the C++ Profiles report P4415R0: each gives the first error recorded in
  # expected.txt, or compiles where it says accepted (A17, valid C++; see the folder's README).
  "p4415|CXX=$B/bin/clang++ bash clang/utils/safe-cxx/p4415/run.sh"
  # The SafeCXXEffect notes (reads, keeps-elements) against libc++ at run time: a reference taken before
  # the call must name the same live element after it, under ASan (Homebrew clang++, the SDK's libc++); for reads an
  # iterator must too, and libc++ must declare the member const. Then coverage: no std member the spike programs
  # and ports call is missing a note it needs (Safe C++ takes such a member at its worst).
  "effects|SAFECXX=$B/bin/clang++ bun clang/utils/safe-cxx/effect-check/check.ts"
)

want=" $* "
# A misspelled gate name would run nothing and exit 0.
for w in "$@"; do
  known=0; for g in "${GATES[@]}"; do [ "${g%%|*}" = "$w" ] && known=1; done
  [ $known = 1 ] || { echo "no gate named '$w'"; exit 2; }
done
# The gates that run on Linux so far (the others call xcrun, libgmalloc or the macOS SDK).
LINUX_GATES="linux"
printf '%-8s %-6s %6s  %s\n' gate result secs "last line"
for g in "${GATES[@]}"; do
  name=${g%%|*}; cmd=${g#*|}
  [ $# -gt 0 ] && [[ "$want" != *" $name "* ]] && continue
  # With no names: the gates for this platform. The others are listed, so a skipped gate is never silent.
  if [ $# = 0 ] && { { [ "$(uname)" = Darwin ] && [ "$name" = linux ]; } || { [ "$(uname)" != Darwin ] && [[ " $LINUX_GATES " != *" $name "* ]]; }; }; then
    printf '%-8s %-6s %6s  %s\n' "$name" skip - "not on $(uname)"; continue
  fi
  t0=$(date +%s)
  bash -c "$cmd" >"$LOG/$name" 2>&1; rc=$?
  t=$(( $(date +%s) - t0 ))
  [ $rc = 0 ] && res=pass || { res=FAIL; fails=$((fails + 1)); [ -n "$CI" ] && cat "$LOG/$name"; }
  printf '%-8s %-6s %6s  %s\n' "$name" "$res" "$t" "$(grep -v '^\s*$' "$LOG/$name" | tail -1 | cut -c1-110)"
done
[ $fails -gt 0 ] && echo "$fails gate(s) failed; full output in $LOG"
exit $((fails > 0))
