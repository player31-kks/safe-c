// strncmp's reads depend on where the terminators are, so with a buffer it
// cannot be checked; the message points at memcmp (usability round 2).
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %s
#include <string.h>
// strncmp on a buffer points at memcmp.
int prefix(void) {
  char line[32] = "GET /";
  return strncmp(line, "GET ", 4) == 0; // expected-error {{'strncmp' is checked only with strings ('__null_terminated'), and this argument is a buffer; to compare a prefix of a buffer use 'memcmp'}} expected-error {{drops its bounds}}
}
int prefix_ok(void) {
  char line[32] = "GET /";
  return memcmp(line, "GET ", 4) == 0;
}
// expected-note@* {{above stopped the ownership check}}
