// [[clang::trusted_interface]] is a claim about a library: in checked
// code it is refused, on a class or a function. The marks that refuse more
// (unsafe_buffer_usage) or are upstream lock attributes (capability) mean the
// same in checked code as anywhere and are not refused.
// clang/test/APINotes/safecxx-library-kind.cpp
// checks the attributes against their API notes spellings in a library header.
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fcxx-exceptions -fexceptions -verify %s

class [[clang::trusted_interface]] mine {}; // expected-error {{[[clang::trusted_interface]] in checked code is not allowed in Safe C++}}
[[clang::trusted_interface]] void f(); // expected-error {{[[clang::trusted_interface]] in checked code is not allowed in Safe C++}}

[[clang::unsafe_buffer_usage]] void g();
void call_g() {
  g(); // expected-error {{'g', marked [[clang::unsafe_buffer_usage]], is not allowed in Safe C++}}
}
