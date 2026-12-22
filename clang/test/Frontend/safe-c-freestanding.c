// The driver's own safec.h finds ptrcheck.h next to it under -nostdinc (without
// it, __counted_by meant nothing), and with no C library a program's own
// strlen is an ordinary function.
// RUN: %clang -target x86_64-linux-gnu -fsafe-c -ffreestanding -nostdinc -fsyntax-only -Xclang -verify -Xclang -verify-ignore-unexpected=note %s
int second(const int *__counted_by(n) p, unsigned long n) { return n > 1 ? p[1] : 0; }
int call(void) { int a[2] = {1, 2}; return second(a, 3); } // expected-error {{passing array 'a' (which has 2 elements)}}

unsigned long strlen(const char *__null_terminated s);
unsigned long strlen(const char *__null_terminated s) {
  unsigned long n = 0;
  while (*s) { ++s; ++n; }
  return n;
}
