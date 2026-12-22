// '__unsafe' that is needed gets no warning. (No errors in this file: after one,
// -Wunused-unsafe says nothing, which is how these were missed.)
// RUN: %clang_cc1 -fsyntax-only -Wunused-unsafe -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -include safec.h -verify %s
__unsafe __asm__("nop");

struct box { int *p; };
int *_Nullable field(struct box *b) { int *_Nullable q; __unsafe { q = b->p; } return q; }

int unneeded(int *p) { __unsafe { return *p; } } // expected-warning {{unsafe block contains nothing Safe C would reject}}
int *_Nullable unneeded_read(int *p) { int *_Nullable q; __unsafe { q = p; } return q; } // expected-warning {{unsafe block contains nothing Safe C would reject}}
int after(struct box *b, int n) { __unsafe { n++; } return n + (b->p != 0); } // expected-warning {{unsafe block contains nothing Safe C would reject}}
