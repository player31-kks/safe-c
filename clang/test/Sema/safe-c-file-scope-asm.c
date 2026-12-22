// Asm outside a function can define or replace any function, or run at startup.
// RUN: %clang_cc1 -fsafe-c -fbounds-safety -fsyntax-only -verify %s
__asm__("nop"); // expected-error {{inline assembly outside a function is not allowed in Safe C}}
__asm__(""); // expected-error {{inline assembly outside a function is not allowed in Safe C}}
