// cpuid and xgetbv on x86-64: every register they read has an input, and every
// one they change is an output or a clobber.
// RUN: %clang_cc1 -triple x86_64-linux-gnu -fsafe-c -fbounds-safety -fsyntax-only -verify %s
// RUN: %clang_cc1 -triple x86_64-apple-macos14 -fsafe-c -fbounds-safety -fsyntax-only -verify %s
unsigned global; // expected-warning 0-1 {{}} expected-error 0-1 {{}}
void leaf(unsigned n) {
  unsigned a = n, b, c = 0, d;
  __asm__("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
  __asm__ volatile("cpuid\n\t" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(7), "c"(0) : "memory", "cc");
  __asm__("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "0"(1), "2"(0));
  __asm__("cpuid" : "=a"(a), "=c"(c) : "a"(0), "c"(0) : "ebx", "%rdx");
  c = 0;
  __asm__("cpuid" : "+c"(c), "+a"(a) : : "rbx", "edx");
}
void xcr0(void) {
  unsigned lo, hi;
  __asm__("xgetbv" : "=a"(lo), "=d"(hi) : "c"(0));
  unsigned long long wide, high;
  __asm__("xgetbv" : "=a"(wide), "=d"(high) : "c"(0));
}
void bad0(void) {
  unsigned a = 0, b = 0, c = 0, d = 0; unsigned short small = 0; unsigned arr[2] = {0, 0};
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{'cpuid' changes 'ebx', which is not an output or a clobber}}
  __asm__("cpuid" : "+a"(a), "+c"(c), "=d"(d));
}
void bad1(void) {
  unsigned a = 0, b = 0, c = 0, d = 0; unsigned short small = 0; unsigned arr[2] = {0, 0};
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{'cpuid' changes 'ecx', which is not an output or a clobber}}
  __asm__("cpuid" : "+a"(a), "=b"(b), "=d"(d) : "c"(0));
}
void bad2(void) {
  unsigned a = 0, b = 0, c = 0, d = 0; unsigned short small = 0; unsigned arr[2] = {0, 0};
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{'cpuid' reads 'ecx', which has no input; give it one, such as 0}}
  __asm__("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d));
}
void bad3(void) {
  unsigned a = 0, b = 0, c = 0, d = 0; unsigned short small = 0; unsigned arr[2] = {0, 0};
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{'cpuid' reads 'eax', which has no input}}
  __asm__("cpuid" : "=a"(a), "=b"(b), "+c"(c), "=d"(d));
}
void bad4(void) {
  unsigned a = 0, b = 0, c = 0, d = 0; unsigned short small = 0; unsigned arr[2] = {0, 0};
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{two of its outputs are the same variable}}
  __asm__("cpuid" : "+a"(a), "=b"(a), "+c"(c), "=d"(d));
}
void bad5(void) {
  unsigned a = 0, b = 0, c = 0, d = 0; unsigned short small = 0; unsigned arr[2] = {0, 0};
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{'cpuid' does not read 'ebx'}}
  __asm__("cpuid" : "+a"(a), "+b"(b), "+c"(c), "=d"(d));
}
void bad6(void) {
  unsigned a = 0, b = 0, c = 0, d = 0; unsigned short small = 0; unsigned arr[2] = {0, 0};
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{constraint '=r' is not supported; name the register}}
  __asm__("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=r"(d));
}
void bad7(void) {
  unsigned a = 0, b = 0, c = 0, d = 0; unsigned short small = 0; unsigned arr[2] = {0, 0};
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{it names the register 'esi'}}
  __asm__("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d) : : "esi");
}
void bad8(void) {
  unsigned a = 0, b = 0, c = 0, d = 0; unsigned short small = 0; unsigned arr[2] = {0, 0};
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{the input in 'eax' has fewer than 32 bits}}
  __asm__("cpuid" : "+a"(small), "=b"(b), "+c"(c), "=d"(d));
}
void bad9(void) {
  unsigned a = 0, b = 0, c = 0, d = 0; unsigned short small = 0; unsigned arr[2] = {0, 0};
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{an output is not a local integer variable}}
  __asm__("cpuid" : "+a"(a), "=b"(arr[0]), "+c"(c), "=d"(d));
}
void bad10(void) {
  unsigned a = 0, b = 0, c = 0, d = 0; unsigned short small = 0; unsigned arr[2] = {0, 0};
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{an output is not a local integer variable}}
  __asm__("cpuid" : "+a"(a), "=b"(*&b), "+c"(c), "=d"(d));
}
void bad11(void) {
  unsigned a = 0, b = 0, c = 0, d = 0; unsigned short small = 0; unsigned arr[2] = {0, 0};
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{an output is not a local integer variable}}
  __asm__("cpuid" : "+a"(a), "=b"(global), "+c"(c), "=d"(d));
}
void bad12(void) {
  unsigned a = 0, b = 0, c = 0, d = 0; unsigned short small = 0; unsigned arr[2] = {0, 0};
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{an input is not a local integer variable}}
  __asm__("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d) : "a"(arr[1]));
}
void bad13(void) {
  unsigned a = 0, b = 0, c = 0, d = 0; unsigned short small = 0; unsigned arr[2] = {0, 0};
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{'xgetbv' changes 'edx', which is not an output or a clobber}}
  __asm__("xgetbv" : "=a"(a) : "c"(0));
}
void bad14(void) {
  unsigned a = 0, b = 0, c = 0, d = 0; unsigned short small = 0; unsigned arr[2] = {0, 0};
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{'xgetbv' reads 'ecx', which has no input}}
  __asm__("xgetbv" : "=a"(a), "=d"(d));
}
void bad15(void) {
  unsigned a = 0, b = 0, c = 0, d = 0; unsigned short small = 0; unsigned arr[2] = {0, 0};
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{'xgetbv' does not set 'ecx'}}
  __asm__("xgetbv" : "=a"(a), "=d"(d), "=c"(c) : "c"(0));
}
void bad16(void) {
  unsigned a = 0, b = 0, c = 0, d = 0; unsigned short small = 0; unsigned arr[2] = {0, 0};
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{on x86-64 only a single 'cpuid' or 'xgetbv' is allowed}}
  __asm__("cpuid\n\tcpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
}
void bad17(void) {
  unsigned a = 0, b = 0, c = 0, d = 0; unsigned short small = 0; unsigned arr[2] = {0, 0};
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{on x86-64 only a single 'cpuid' or 'xgetbv' is allowed}}
  __asm__("rdtsc" : "=a"(a), "=d"(d));
}
void bad18(void) {
  unsigned a = 0, b = 0, c = 0, d = 0; unsigned short small = 0; unsigned arr[2] = {0, 0};
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{on x86-64 only a single 'cpuid' or 'xgetbv' is allowed}}
  __asm__("cpuid; movl $0, (%%rax)" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
}
// The macro in Clang's <cpuid.h>, which keeps rbx.
#define KEEPS_RBX "  xchg{q|}  {%%|}rbx,%q1\n  cpuid\n  xchg{q|}  {%%|}rbx,%q1"
void header(void) {
  unsigned a, b, c, d;
  __asm__(KEEPS_RBX : "=a"(a), "=r"(b), "=c"(c), "=d"(d) : "0"(7), "2"(0));
}
void header_bad0(void) {
  unsigned a, b, c, d;
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{'cpuid' reads 'ecx', which has no input}}
  __asm__(KEEPS_RBX : "=a"(a), "=r"(b), "=c"(c), "=d"(d) : "0"(7));
}
void header_bad1(void) {
  unsigned a, b, c, d;
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{constraint '=r' is not supported}}
  __asm__(KEEPS_RBX : "=r"(b), "=a"(a), "=c"(c), "=d"(d) : "1"(7), "2"(0));
}
void header_bad2(void) {
  unsigned a, b, c, d;
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{constraint '=b' is not supported}}
  __asm__(KEEPS_RBX : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "0"(7), "2"(0));
}
void header_bad3(void) {
  unsigned a, b, c, d;
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{constraint '=c' is not supported}}
  __asm__(KEEPS_RBX : "=a"(a), "=c"(c), "=d"(d), "=r"(b) : "0"(7), "1"(0));
}
void header_bad4(void) {
  unsigned a, b, c, d;
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{'cpuid' changes 'edx', which is not an output or a clobber}}
  __asm__(KEEPS_RBX : "=a"(a), "=r"(b), "=c"(c) : "0"(7), "2"(0));
}
void header_bad5(void) {
  unsigned a, b, c, d;
  // expected-error@+2 {{inline assembly can switch off}}
  // expected-note@+1 {{it names the register 'ebx'}}
  __asm__(KEEPS_RBX : "=a"(a), "=r"(b), "=c"(c), "=d"(d) : "0"(7), "2"(0) : "ebx");
}
