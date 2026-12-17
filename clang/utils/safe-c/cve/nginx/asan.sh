#!/bin/bash
# The plain C reductions (bug.c) under ASan with ../../ref-flags: each must show its memory error (for CVE-2026-141133,
# ASan's 0xbe fill in $document_root, the bytes never written), and with -DFIXED (the upstream fix) run clean.
# Needs a clang with an ASan runtime: ASAN_CC, or Homebrew's LLVM. Not part of run.sh, which needs only the fork.
H=$(cd "$(dirname "$0")" && pwd); A=${ASAN_CC:-/opt/homebrew/opt/llvm/bin/clang}; export SDKROOT=$(xcrun --show-sdk-path 2>/dev/null)
F=$(grep -v '^#' "$H/../../ref-flags"); T=$(mktemp -d /tmp/nginx-asan.XXXXXX); bad=0
for d in "$H"/CVE-*; do
  id=$(basename "$d")
  $A $F "$d/bug.c" -o $T/b && $T/b >$T/bo 2>&1
  $A $F -DFIXED "$d/bug.c" -o $T/f && $T/f >$T/fo 2>&1; fx=$?
  err=$(grep -m1 -oE 'AddressSanitizer: [a-z-]+' $T/bo)
  [ -z "$err" ] && grep -q '^\$document_root:.* 00 be' $T/bo && err="0xbe bytes sent"
  if [ -n "$err" ] && [ $fx = 0 ] && ! grep -q Sanitizer $T/fo; then echo "SHOWN  $id: $err (fixed runs clean)"
  else echo "FAILED $id: bug '${err:-nothing}', fixed exit $fx"; bad=1; fi
done
# A bug-safe.c that Safe C accepts (expect.txt: missed) still has the memory error: built as plain C with safec.h.
for id in $(awk '$2 == "missed" { print $1 }' "$H/expect.txt"); do
  $A $F -include "$H/../../../../../safe-c-std/safec.h" "$H/$id/bug-safe.c" -o $T/s && $T/s >$T/so 2>&1
  err=$(grep -m1 -oE 'AddressSanitizer: [a-z-]+' $T/so)
  if [ -n "$err" ]; then echo "SHOWN  $id bug-safe.c, accepted by Safe C: $err"; else echo "FAILED $id bug-safe.c: no error under ASan"; bad=1; fi
done
exit $bad
