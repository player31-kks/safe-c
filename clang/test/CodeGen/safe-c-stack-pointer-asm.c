// Asm that reads and writes the stack pointer stays in its own function: in one
// split off from it, the stack pointer is a different one.
// RUN: %clang -O2 --target=arm64-apple-macosx -S -emit-llvm %s -o - | FileCheck %s
// RUN: %clang -Os --target=arm64-apple-macosx -S -emit-llvm %s -o - | FileCheck %s
register unsigned long sp asm("sp");
void cold_sink(void) __attribute__((cold));
void use(unsigned long);
void after(void);
void f(int c) {
  if (c) {
    cold_sink();
    use(1);
    use(2);
    use(3);
    asm volatile("bl _g" : "+r"(sp));
    use(4);
  }
  after();
}
// CHECK-NOT: define {{.*}}.cold
