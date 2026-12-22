// Asm outside a function is allowed only when marked __unsafe, one at a time.
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -verify %s
#define __unsafe [[clang::suppress("safe-cxx")]]
asm("nop"); // expected-error {{this inline assembly is not allowed}} expected-note 0+ {{}}
__unsafe asm("nop");
__unsafe asm("nop"); asm("nop"); // expected-error {{this inline assembly is not allowed}} expected-note 0+ {{}}
#define TWO __unsafe asm("nop"); asm("nop")
TWO; // expected-error {{this inline assembly is not allowed}} expected-note 0+ {{}}
namespace n { __unsafe asm("nop"); }
extern "C" { __unsafe asm("nop"); }
[[maybe_unused]] asm("nop"); // expected-error {{an attribute list cannot appear here}} expected-error {{this inline assembly is not allowed}} expected-note 0+ {{}}
