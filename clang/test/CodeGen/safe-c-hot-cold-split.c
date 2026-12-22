// A hot function's trap path is split into a cold function, which must not
// keep 'hot': the verifier rejected 'hot' and 'cold' together and the backend
// aborted (issue #223).
// RUN: %clang -fsafe-c -O1 -Xclang -fsplit-cold-code -S -emit-llvm %s -o - | FileCheck %s

__attribute__((hot)) void msg_blink(int val) {
  volatile int sink = 1 % val;
}

// CHECK: define internal void @msg_blink.cold.1() [[COLD:#[0-9]+]]
// Attributes print sorted, so a kept hot would sit between cold and minsize.
// CHECK: attributes [[COLD]] = { cold minsize
