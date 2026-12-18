// A plain 'char *' result is a pointer to one char: a caller that reads it as
// a string stops at run time. Returning a pointer into a buffer through one is
// an error at the return (usability round 2026-11-30). A counted result, or an
// allocator marked 'alloc_size', keeps the size and is fine.
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %s
#include <stddef.h>
#include <stdlib.h>
static char *skip(char *__counted_by(n) s, size_t n) {
  size_t i = 0;
  while (i < n && s[i] == ' ')
    i++;
  return s + i; // expected-error {{this returns a pointer into a buffer as a pointer to one 'char'}}
}
static size_t skip_index(char *__counted_by(n) s, size_t n) {
  size_t i = 0;
  while (i < n && s[i] == ' ')
    i++;
  return i;
}
static char *__counted_by(n) whole(char *__counted_by(n) s, size_t n) { return s; }
__attribute__((malloc, alloc_size(1))) char *_Nullable bytes(size_t n) {
  char *_Nullable p = malloc(n);
  return p;
}
int main(void) {
  char line[] = "  hi";
  return (int)skip_index(line, sizeof line) + (skip(line, sizeof line) ? 0 : 1) +
         (whole(line, sizeof line) ? 0 : 1);
}
// expected-note@* {{above stopped the ownership check}}
