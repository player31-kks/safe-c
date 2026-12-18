#!/bin/bash
# Safe C++ spike gate: every bad/ program must be rejected, every good/ program
# must compile, every trap/ program must compile and die at its bad access.
# Usage: run.sh [filter]   (CXX defaults to the build.noindex clang++)
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../../../.." && pwd)
CXX=${CXX:-$root/build.noindex/bin/clang++}
# Ports compile from their own directory, so a relative CXX must not break them.
case $CXX in /*) ;; */*) CXX=$PWD/$CXX ;; esac
# -w must not weaken Safe C++.
# safe-cxx-std is a system header set, as safec++ passes it.
flags=(-std=c++23 -fsafe-cxx -w -isystem "$here/include" -isystem "$root/safe-cxx-std")
if [ "$(uname)" = Darwin ]; then
  sdk=$(xcrun --show-sdk-path)
  flags+=(-isysroot "$sdk" -isystem "$sdk/usr/include/c++/v1")
else
  # Safe C++ needs libc++ (its hardening is the bounds checks); the build has it.
  flags+=(-stdlib=libc++)
fi
out=$(mktemp -d); trap 'rm -rf "$out"' EXIT
pass=0; fail=0; failed=()
# libc++ before 20 (Xcode 16) has no std::jthread, which Safe C++ threads need:
# there a jthread program would be rejected for the missing name, so skip them.
skip=0; jthread=1
printf '#include <thread>\n#ifndef __cpp_lib_jthread\n#error no\n#endif\n' |
  "$CXX" "${flags[@]}" -fsyntax-only -x c++ - >/dev/null 2>&1 || jthread=0
# A bad/ program must be valid C++ without -fsafe-cxx (__unsafe expanded to nothing), so its rejection is Safe C++'s:
# otherwise a typo or a missing include passes as "rejected".
plain=("${flags[@]/-fsafe-cxx/-D__unsafe=}")
# macOS xargs -I gives up on a substituted argument over 255 bytes and stops,
# checking none of the files after it: pass the path as its own argument, and
# fail the gate if xargs fails.
notcxx=$(set -o pipefail; ls "$here"/bad/*.cpp | { grep -- "${1:-}" || true; } | { [ $jthread = 1 ] && cat || xargs grep -L jthread || true; } |
  xargs -P 8 -I{} bash -c 'f=$1; shift; "$0" "$@" -fsyntax-only "$f" >/dev/null 2>&1 || echo "$f"' "$CXX" {} "${plain[@]}") ||
  { fail=$((fail+1)); echo "FAIL could not check that the bad/ programs are valid C++"; }
shopt -s nullglob
for f in "$here"/bad/*.cpp "$here"/good/*.cpp "$here"/trap/*.cpp; do
  n=$(basename "$(dirname "$f")")/$(basename "$f" .cpp)
  [ -n "$1" ] && [[ $n != *$1* ]] && continue
  [ $jthread = 0 ] && grep -q jthread "$f" && { skip=$((skip+1)); continue; }
  # "// flags: ARGS" adds compiler flags for this program (a later -std wins).
  extra=($(sed -n "s|^// flags: ||p" "$f" | head -1))
  case $n in
    # A bad/ program must be refused for the reason its "// expect:" line names, not just any
    # error: otherwise a rule could disappear behind another one and the test would still pass.
    bad/*)  want=$(sed -n "s|^// expect: ||p" "$f" | head -1)
            if [ -z "$want" ]; then ok=0; echo "no // expect: line" >"$out/log"
            elif "$CXX" "${flags[@]}" "${extra[@]}" -fsyntax-only "$f" >"$out/log" 2>&1; then ok=0
            # The text must be in an error line: a note, or the source line the compiler echoes, does not count.
            else grep "error:" "$out/log" | grep -qF -- "$want" &&
                 ! grep -qE "fatal error:|frontend command failed|PLEASE submit" "$out/log" && ok=1 || ok=0; fi ;;
    good/*) if grep -q "^// run:" "$f"; then
              # A program marked "// run: ARGS" must also build and exit 0 ({} is its own path).
              args=$(sed -n "s|^// run:||p" "$f" | head -1); args=${args//\{\}/$f}
              "$CXX" "${flags[@]}" "${extra[@]}" -O1 "$f" -o "$out/g" >"$out/log" 2>&1 && "$out/g" $args >>"$out/log" 2>&1 && ok=1 || ok=0
            else "$CXX" "${flags[@]}" "${extra[@]}" -fsyntax-only "$f" >"$out/log" 2>&1 && ok=1 || ok=0; fi ;;
    trap/*) ok=0
            if "$CXX" "${flags[@]}" "${extra[@]}" -O1 "$f" -o "$out/a" >"$out/log" 2>&1; then
              "$out/a" >"$out/run" 2>&1; rc=$?
              # A check stops the program: SIGILL or SIGTRAP from a trap, SIGABRT from
              # libc++'s abort. SIGSEGV or SIGBUS means the bad access happened.
              case $rc in 132|133|134) ok=1 ;; esac
              echo "exit $rc" >>"$out/log"; cat "$out/run" >>"$out/log"
            fi ;;
  esac
  if [ $ok = 1 ]; then pass=$((pass+1)); else fail=$((fail+1)); failed+=("$n")
    # Print why, always: a CI failure is otherwise a bare name with no log to read.
    echo "== $n"; grep -E "error|warning|exit" "$out/log" | head -5; fi
done
# Real ports must keep compiling: a rule change that breaks one is a false
# positive the corpus did not catch.
for d in "$here"/../ports/*/; do
  p=ports/$(basename "$d")
  [ -n "$1" ] && [[ $p != *$1* ]] && continue
  src=$(ls "$d"main.cpp "$d"*.cpp 2>/dev/null | head -1)
  if (cd "$d" && "$CXX" "${flags[@]}" -fsyntax-only "$src" >"$out/log" 2>&1); then pass=$((pass+1))
  else fail=$((fail+1)); failed+=("$p"); fi
done
for f in $notcxx; do fail=$((fail+1)); echo "FAIL bad/$(basename "$f" .cpp): not valid C++ without -fsafe-cxx"; done
# A glob that stops matching checks nothing: with no filter, expect at least as many programs as exist today.
n=$((pass + fail + skip)); [ -z "$1" ] && [ $n -lt 2657 ] && { fail=$((fail+1)); echo "FAIL only $n programs found, expected 2657"; }
# A filter that matches no program checked nothing.
[ $n = 0 ] && { fail=$((fail+1)); echo "FAIL no program matches '$1'"; }
for n in "${failed[@]}"; do echo "FAIL $n"; done
echo "safe-cxx spike: $pass passed, $fail failed$([ $skip = 0 ] || echo ", $skip skipped (no std::jthread)")"
[ $fail = 0 ]
