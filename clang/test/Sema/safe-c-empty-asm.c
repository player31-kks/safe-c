// Inline asm with no instructions is allowed outside __unsafe: a compiler fence
// or a value barrier. Anything that could read or write memory, run an
// instruction or assign a variable is not.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -verify %s

void fence(void) { __asm__ volatile("" ::: "memory"); }
unsigned barrier(unsigned x) {
  __asm__("" : "+r"(x));
  return x;
}
_Bool barrier_bool(_Bool b) {
  __asm__("" : "+r"(b) : : "cc");
  return b;
}
void keep_array(int v) {
  int buf[4] = {0};
  buf[0] = v;
  __asm__ volatile("" : : "r"(buf) : "memory");
}
void keep_pointer(const int *p) { __asm__ volatile("" : : "r"(p) : "memory"); }

struct pair { int n; };

void instruction(void) { __asm__ volatile("brk #0"); } // expected-error {{inline assembly can switch off Safe C's checks}} expected-note {{refused because}}
int output_only(void) {
  int x = 0;
  __asm__("" : "=r"(x)); // expected-error {{inline assembly can switch off Safe C's checks}}
  return x;
}
// An assignment in disguise: it could set a '__counted_by' length.
int tied(int y) {
  int x = 0;
  __asm__("" : "=r"(x) : "0"(y)); // expected-error {{inline assembly can switch off Safe C's checks}}
  return x;
}
void memory_output(int x) { __asm__("" : "+m"(x)); } // expected-error {{inline assembly can switch off Safe C's checks}}
void memory_input(int x) { __asm__("" : : "m"(x)); } // expected-error {{inline assembly can switch off Safe C's checks}}
void pointer_output(int *p) { __asm__("" : "+r"(p)); } // expected-error {{inline assembly can switch off Safe C's checks}}
void field(struct pair *p) { __asm__("" : "+r"(p->n)); } // expected-error {{inline assembly can switch off Safe C's checks}}
void static_local(void) {
  static _Thread_local int n;
  __asm__("" : "+r"(n)); // expected-error {{inline assembly can switch off Safe C's checks}}
}
void expression(int *__counted_by(4) p) { __asm__("" : : "r"(p[1])); } // expected-error {{inline assembly can switch off Safe C's checks}}
void two_outputs(int a, int b) { __asm__("" : "+r"(a), "+r"(b)); } // expected-error {{inline assembly can switch off Safe C's checks}}
void jump(void) {
  __asm__ goto("" : : : : out); // expected-error {{inline assembly can switch off Safe C's checks}}
out:;
}
