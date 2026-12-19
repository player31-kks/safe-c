// After 'x.kind = V; x.m = ...;' the tag is known on that path: writing one
// field of the member ('x.m.y = 5') is fine, and storing the member does not
// forget the tag beside it.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -verify %s
#include <stdint.h>

enum { T, A };
struct pa { int32_t x, y; };
struct ev { uint8_t kind; union _Tagged_by(kind) { struct pa a _When(A); }; };

struct ev make(int32_t x) {
  struct ev e = {0};
  e.kind = A;
  e.a = (struct pa){x, 0};
  e.a.y = 5;
  return e;
}

// Not written since the tag changed: the union holds the old bytes.
struct ev unwritten(void) {
  struct ev e = {0};
  e.kind = A;
  e.a.y = 5; // expected-error {{the tag 'kind' now names 'a', but 'a' has not been written since the tag changed}}
  return e;
}

// The wrong tag.
struct ev wrong(int32_t x) {
  struct ev e = {0};
  e.kind = T;
  e.a = (struct pa){x, 0}; // expected-error {{writing 'a' needs the tag 'kind' known to be 1}}
  return e;
}

// The tag set on one path only.
struct ev one_path(int k, int32_t x) {
  struct ev e = {0};
  if (k) {
    e.kind = A;
    e.a = (struct pa){x, 0};
  }
  e.a.y = 5; // expected-error {{reading 'a' needs the tag 'kind' known to be 1}}
  return e;
}
