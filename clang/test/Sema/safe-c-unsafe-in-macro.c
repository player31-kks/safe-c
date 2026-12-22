// An __unsafe block in a macro covers itself, not the rest of what the macro
// expands to.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -verify %s
#define AFTER(p) __unsafe { *(p) = 1; } *(p) = 2
#define BEFORE(p) *(p) = 2; __unsafe { *(p) = 1; }
#define INNER(p) __unsafe { *(p) = 1; }
#define NESTED(p) INNER(p) *(p) = 2
#define ASM __unsafe { __asm__("nop"); } __asm__("mov x0, #1")
void after(int *_Nullable p) { AFTER(p); }   // expected-error {{dereference of nullable pointer}} expected-note {{add a null check}}
void before(int *_Nullable p) { BEFORE(p); } // expected-error {{dereference of nullable pointer}} expected-note {{add a null check}}
void nested(int *_Nullable p) { NESTED(p); } // expected-error {{dereference of nullable pointer}} expected-note {{add a null check}}
void assembly(void) { ASM; }                 // expected-error {{inline assembly can switch off Safe C's checks}} expected-note {{this one is refused because}}

// These are fine: the block holds the code, wherever its pieces are written.
#define IN_BLOCK(x) __unsafe { x; }
#define SET(p, v) *(p) = (v)
#define SET_UNSAFE(p) __unsafe { SET(p, 1); }
#define ID(x) x
void inside(int *_Nullable p) {
  INNER(p);
  IN_BLOCK(*p = 1);
  SET_UNSAFE(p);
  ID(__unsafe { *p = 1; })
  __unsafe SET(p, 3);
  __unsafe { SET(p, 4); }
}
