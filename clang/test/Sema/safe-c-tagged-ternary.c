// A tag set by '?:' with constant arms may hold either value, as after the
// same 'if'/'else'; the arms are converted to the tag's type.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -verify %s
#include <stdint.h>

enum { NUM, ADD, MUL };
struct bin { uint32_t l, r; };
struct node {
  uint8_t kind;
  union _Tagged_by(kind) {
    int32_t v _When(NUM);
    struct bin b _When(ADD, MUL);
  };
};
struct node2 {
  uint8_t kind;
  union _Tagged_by(kind) {
    int32_t v _When(NUM);
    struct bin add _When(ADD);
    struct bin mul _When(MUL);
  };
};

struct node ternary(int k) {
  struct node e = {0};
  e.kind = k < 5 ? ADD : MUL;
  e.b = (struct bin){1, 2};
  if (e.kind == ADD)
    e.b.l = 3;
  return e;
}

struct node ternary_wrong(int k) {
  struct node e = {0};
  e.kind = k < 5 ? ADD : NUM;
  e.b = (struct bin){1, 2}; // expected-error {{writing 'b' needs the tag 'kind' known to be 1}}
  return e;
}

// ADD or MUL: a member live only for ADD needs a test.
uint32_t ternary_tested(int k) {
  struct node2 e = {0};
  e.kind = k < 5 ? ADD : MUL;
  if (e.kind == ADD) {
    e.add = (struct bin){1, 2};
    return e.add.l;
  }
  return 0;
}
uint32_t ternary_untested(int k) {
  struct node2 e = {0};
  e.kind = k < 5 ? ADD : MUL;
  e.add = (struct bin){1, 2}; // expected-error {{writing 'add' needs the tag 'kind' known to be 1}}
  return 0;
}

// '?:' arms are converted to the tag's type: 256 stores 0 (NUM) in a uint8_t.
struct node ternary_truncated(int k) {
  struct node e = {0};
  e.kind = k ? 256 : ADD; // expected-warning {{implicit conversion from 'int' to 'uint8_t'}}
  e.b = (struct bin){1, 2}; // expected-error {{writing 'b' needs the tag 'kind' known to be 1}}
  return e;
}
