// Inline assembly that only computes an integer from integers is allowed in Safe
// C++ on 64-bit ARM, with the same checker as Safe C (Sema/safe-c-register-asm.c
// has the instruction cases). Here: what C++ adds.
// RUN: %clang_cc1 -triple arm64-apple-macos14 -std=c++20 -fsafe-cxx -fsyntax-only -verify %s
using u64 = unsigned long long;

unsigned crc(unsigned c, u64 w) {
  asm("crc32x %w0, %w0, %x1" : "+r"(c) : "r"(w));
  return c;
}
template <class T> T rotated(T x) {
  T r;
  asm("ror %0, %1, #3" : "=r"(r) : "r"(static_cast<u64>(x)));
  return r;
}
u64 instantiated(u64 a) { return rotated<u64>(a) + rotated<long long>(3); }
struct M {
  u64 high(u64 a, u64 b) const {
    u64 r;
    asm("umulh %0, %1, %2" : "=r"(r) : "r"(a), "r"(b));
    return r;
  }
};
u64 own_local(u64 a) {
  return [](u64 b) { u64 r; asm("clz %0, %1" : "=r"(r) : "r"(b)); return r; }(a);
}
void fence() { asm volatile("" ::: "memory"); }
u64 barrier(u64 x) { asm("" : "+r"(x)); return x; }

// expected-error@+3 {{this inline assembly is not allowed}}
// expected-note@+2 {{'ldr' is not on the list}}
// expected-note@+1 {{use a library function}}
void load(u64 a) { u64 r; asm("ldr %0, [%1]" : "=r"(r) : "r"(a)); }
// expected-error@+3 {{this inline assembly is not allowed}}
// expected-note@+2 {{its output is not a local integer variable}}
// expected-note@+1 {{use a library function}}
void reference_out(u64 &x) { asm("mov %0, #1" : "=r"(x)); }
// expected-error@+3 {{this inline assembly is not allowed}}
// expected-note@+2 {{an input is not a local integer variable}}
// expected-note@+1 {{use a library function}}
void reference_in(const u64 &x) { u64 r; asm("mov %0, %1" : "=r"(r) : "r"(x)); }
// expected-error@+2 {{this inline assembly is not allowed}}
// expected-note@+1 {{use a library function}}
void reference_empty(u64 &x) { asm("" : "+r"(x)); }
// expected-error@+3 {{this inline assembly is not allowed}}
// expected-note@+2 {{its output is not a local integer variable}}
// expected-note@+1 {{use a library function}}
void capture() { u64 x = 0; auto f = [&x] { asm("mov %0, #1" : "=r"(x)); }; f(); }
// expected-error@+3 {{this inline assembly is not allowed}}
// expected-note@+2 {{its output is not a local integer variable}}
// expected-note@+1 {{use a library function}}
void copied() { u64 x = 0; auto f = [x]() mutable { asm("mov %0, #1" : "=r"(x)); return x; }; f(); }
struct P { u64 a = 1, b = 2; };
// expected-error@+3 {{this inline assembly is not allowed}}
// expected-note@+2 {{its output is not a local integer variable}}
// expected-note@+1 {{use a library function}}
void binding() { auto [a, b] = P(); asm("mov %0, #1" : "=r"(a)); }
// expected-error@+3 {{this inline assembly is not allowed}}
// expected-note@+2 {{its output is not a local integer variable}}
// expected-note@+1 {{use a library function}}
struct F { u64 n = 0; void f() { asm("mov %0, #1" : "=r"(n)); } };
struct Conv { operator u64() const { return 1; } };
// expected-error@+3 {{this inline assembly is not allowed}}
// expected-note@+2 {{an input is not a local integer variable}}
// expected-note@+1 {{use a library function}}
void conversion(Conv c) { u64 r; asm("mov %0, %1" : "=r"(r) : "r"(static_cast<u64>(c))); }
// expected-error@+3 {{this inline assembly is not allowed}}
// expected-note@+2 {{a 'naked' function has no code to return}}
// expected-note@+1 {{use a library function}}
[[gnu::naked]] void naked() { asm("nop"); }
// expected-error@+3 {{this inline assembly is not allowed}}
// expected-note@+2 {{it is outside a function}}
// expected-note@+1 {{use a library function}}
asm("nop");
// expected-error@+3 {{this inline assembly is not allowed}}
// expected-note@+2 {{it is outside a function}}
// expected-note@+1 {{use a library function}}
namespace n { asm("nop"); }
// expected-error@+3 {{this inline assembly is not allowed}}
// expected-note@+2 {{it is outside a function}}
// expected-note@+1 {{use a library function}}
extern "C" { asm("nop"); }
// expected-error@+3 {{this inline assembly is not allowed}}
// expected-note@+2 {{its output is a bool or an enum}}
// expected-note@+1 {{use a library function}}
template <class T> T truth() { T r; asm("mov %w0, #2" : "=r"(r)); return r; }
bool use_truth() { return truth<bool>(); } // expected-note 0-1 {{in instantiation of}}
