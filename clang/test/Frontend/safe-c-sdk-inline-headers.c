// The platform's own headers compile under Safe C, inline functions included:
// stdio's __sputc passes its FILE * on to __swbuf, and both must see the
// same parameter type. Only the real SDK has these bodies.
// REQUIRES: system-darwin
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %s
// expected-no-diagnostics
#include <ctype.h>
#include <stdio.h>
#include <string.h>

int main(void) {
  putchar(toupper('a'));
  return 0;
}
