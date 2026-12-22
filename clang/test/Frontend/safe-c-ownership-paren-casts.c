// Parentheses around an operand do not change the cast verdict: a cast the
// compiler made up for a bounds check covers exactly its operand, so a
// parenthesized operand must not make it look like a written cast (lz4 port,
// repros 01 and 02). Written casts with a parenthesized operand stay refused.
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify=accepted %s
// RUN: %clang -fsafe-c -fsyntax-only -DWRITTEN -Xclang -verify -Xclang -verify-ignore-unexpected=note %s
// accepted-no-diagnostics

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef unsigned char BYTE;
struct st { uint32_t memsize; uint32_t mem32[4]; };
struct a { int x; };
struct b { int y; };

BYTE paren_arg(void) {
  BYTE v[8];
  memset((v), 0, 8);
  return v[1];
}

void cast_in_arg(struct st *s, const BYTE *__counted_by(n) p, size_t n) {
  memcpy((BYTE *)s->mem32 + s->memsize, p, n);
}

#ifdef WRITTEN
int written_cast_paren_operand(struct a *p) {
  struct b *q = (struct b *)(p); // expected-error {{pointers to the same memory}}
  return q->y;
}
#endif
