// std::bit_cast is allowed between types each of whose bit patterns is a
// value and that have no padding (#197): integers but bool, std::byte, float,
// double, and std::array or C arrays of those. Anything else could make an
// invalid bool, enum or pointer, or read padding.

// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %S/Inputs/safe-cxx-bit -verify %s

#include <bit>

using u8 = unsigned char;
using u32 = unsigned int;
using u64 = unsigned long long;

float to_float(u32 x) { return std::bit_cast<float>(x); }
u64 from_double(double d) { return std::bit_cast<u64>(d); }
std::array<std::byte, 4> to_bytes(float f) {
  return std::bit_cast<std::array<std::byte, 4>>(f);
}
int from_chars(std::array<char, 4> a) { return std::bit_cast<int>(a); }
int pop(u32 x) { return std::popcount(x); }

u32 via_reinterpret(u32 x) {
  return reinterpret_cast<u32>(x); // expected-error {{reinterpret_cast is not allowed; it reads memory as a type it does not hold, which can}}
}

struct Padded {
  u8 tag = 0;
  u32 value = 0;
};
struct Plain {
  u32 v = 0;
};
enum Unscoped { Zero, One };
enum class Scoped : u32 { A };

bool to_bool(u8 b) { return std::bit_cast<bool>(b); } // expected-error {{std::bit_cast to or from a type other than integers, std::byte, float, double or arrays of them is not allowed in Safe C++; bool, enums and pointers have bit patterns that are not values, and other types may have padding}}
u8 from_bool(bool b) { return std::bit_cast<u8>(b); } // expected-error {{std::bit_cast to or from a type other than integers}}
Unscoped to_enum(u32 v) { return std::bit_cast<Unscoped>(v); } // expected-error {{std::bit_cast to or from a type other than integers}}
u32 from_enum(Scoped v) { return std::bit_cast<u32>(v); } // expected-error {{std::bit_cast to or from a type other than integers}}
u64 from_padded(Padded p) { return std::bit_cast<u64>(p); } // expected-error {{std::bit_cast to or from a type other than integers}}
Padded to_padded(u64 v) { return std::bit_cast<Padded>(v); } // expected-error {{std::bit_cast to or from a type other than integers}}
u32 from_plain(Plain p) { return std::bit_cast<u32>(p); } // expected-error {{std::bit_cast to or from a type other than integers}}
std::array<u8, sizeof(long double)> from_ld(long double d) {
  return std::bit_cast<std::array<u8, sizeof(long double)>>(d); // expected-error {{std::bit_cast to or from a type other than integers}}
}
long double to_ld(std::array<u8, sizeof(long double)> a) {
  return std::bit_cast<long double>(a); // expected-error {{std::bit_cast to or from a type other than integers}}
}
u64 from_fn(void (*f)()) { return std::bit_cast<u64>(f); } // expected-error {{std::bit_cast to or from a type other than integers}}

// Safe C++ fix notes.
// expected-note@23 {{use std::bit_cast between integers (not bool), std::byte, float, double and arrays of}}
