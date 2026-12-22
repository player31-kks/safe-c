// Asm outside a function can define or replace any function, or run at startup,
// so it is allowed only when marked __unsafe, as a statement is. Linux emits its
// symbol and init tables this way.
// RUN: %clang_cc1 -fsafe-c -fbounds-safety -include safec.h -fsyntax-only -verify %s
__asm__("nop"); // expected-error {{inline assembly outside a function is not allowed in Safe C; it can define or replace any function, and nothing checks it; if you have checked it yourself, write '__unsafe' before it}}
__asm__(""); // expected-error {{inline assembly outside a function is not allowed in Safe C}}

int f(void);
#define EXPORT(fn) __unsafe __asm__(".long " #fn " - .")
EXPORT(f);
__unsafe __asm__("nop");
// The mark covers one asm, not the next.
__asm__("nop"); // expected-error {{inline assembly outside a function is not allowed in Safe C}}
__unsafe __asm__("nop"); __asm__("nop"); // expected-error {{inline assembly outside a function is not allowed in Safe C}}
#define TWO __unsafe __asm__("nop"); __asm__("nop")
TWO; // expected-error {{inline assembly outside a function is not allowed in Safe C}}
// Any other attribute there is still an error.
[[maybe_unused]] __asm__("nop"); // expected-error {{an attribute list cannot appear here}} expected-error {{inline assembly outside a function is not allowed in Safe C}}
