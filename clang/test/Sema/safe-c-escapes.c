// Under -fsafe-c, attributes, builtins, pragmas and asm that can switch off
// Safe C's checks are errors outside __unsafe.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -verify %s
// RUN: %clang_cc1 -fsyntax-only -fbounds-safety -include safec.h -verify=plain %s
// plain-no-diagnostics

__attribute__((no_sanitize("undefined"))) int nosan(int a, int b) { return a / b; } // expected-error {{'no_sanitize' can switch off Safe C's checks}}

__unsafe __attribute__((no_sanitize("undefined"))) int nosan_ok(int a, int b) { return a / b; }

int uninit(void) {
  __attribute__((uninitialized)) int a[4]; // expected-error {{'uninitialized' can switch off Safe C's checks}}
  a[0] = 1;
  return a[0];
}

int assume(int *__counted_by(2) a, int i) {
  __builtin_assume(i >= 0 && i < 2); // checked: traps when false
  return a[i];
}

int unreach(int i) {
  if (i > 3)
    __builtin_unreachable(); // checked: traps when reached
  return i;
}

void asm_use(void) {
  __asm__ volatile("brk #0"); // expected-error {{inline assembly can switch off Safe C's checks}} expected-note {{refused because}}
}

struct node { int v; };
int raw(int *__unsafe_indexable p, struct node *__unsafe_indexable n) {
  int a = *p;     // expected-error {{dereferencing an '__unsafe_indexable' pointer can switch off Safe C's checks}}
  int b = p[1];   // expected-error {{indexing an '__unsafe_indexable' pointer can switch off Safe C's checks}}
  int c = n->v;   // expected-error {{'->' on an '__unsafe_indexable' pointer can switch off Safe C's checks}}
  return a + b + c;
}

int raw_ok(int *__unsafe_indexable p) {
  __unsafe { return *p; }
}

// These declaration escapes are rejected in '__unsafe' code too, and the message says
// so instead of pointing at '__unsafe'; returns_nonnull points at _Nonnull.
__unsafe __attribute__((returns_nonnull)) void *escape_nn(unsigned long n); // expected-error {{'returns_nonnull' can switch off Safe C's checks wherever the declaration is used, so '__unsafe' does not allow it; write '_Nonnull' on the return type instead, which is checked}}
__unsafe __attribute__((section("__DATA,__x"))) int escape_sect(void) { return 0; }
__attribute__((section("__DATA,__x"))) int bad_sect(void) { return 0; } // expected-error {{'section' can switch off Safe C's checks; remove it, or keep it only in code marked '__unsafe'}}
// What returns_nonnull's message suggests: checked at each return.
int escape_cell;
int *_Nonnull escape_nonnull_ok(void) { return &escape_cell; }
