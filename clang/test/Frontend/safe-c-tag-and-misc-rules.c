// Rules that are easy to lose because one construct triggers each: tagged
// unions, main's parameters, variable-length arrays of pointers, wide formats,
// a callback other files can call.
// REQUIRES: system-darwin
// RUN: %clang -fsafe-c -fsyntax-only -ferror-limit=0 -Xclang -verify %s
// expected-note@* {{above stopped the ownership check}}
#include <wchar.h>

struct num {
  int kind;
  union _Tagged_by(kind) { long i _When(0); double d _When(1); } u;
};
long through_element(struct num *__counted_by(4) a, int i) {
  switch (a[i].kind) {
  case 0: return a[i].u.i; // expected-error {{'i' is reached through something whose tag cannot be followed here}}
  case 1: return 1;
  }
  return 0;
}
void wrong_member(void) {
  struct num n = {.kind = 1, .u.i = 3}; // expected-error {{this initializer sets the tag to 1 but fills 'i'}}
  (void)n;
}
void tag_pointer(struct num *n) {
  int *p = &n->kind; // expected-error {{'kind' is a tag: changing it through a pointer}}
  *p = 1;
}
void tag_increment(struct num *n) { n->kind++; } // expected-error {{'kind' is a tag: changing it through a pointer}}

// Any bytes are a number, so a mismatched tag reads a wrong number. They are not
// always a '_Bool'.
void plain_tag(struct num *n) { n->kind = 1; }
struct flag {
  int kind;
  union _Tagged_by(kind) { _Bool b _When(0); long n _When(1); } u; // expected-error {{a tag is not checked for a union that holds pointers or a '_Bool'}}
};

struct name { const char *_Static s; };
void vla(int n) {
  if (n < 1 || n > 9)
    return;
  struct name a[n]; // expected-error {{a variable-length array is not zeroed, and 'struct name' holds pointers}}
  (void)a;
}
void wide(void) { wprintf(L"%d\n", 1); } // expected-error {{'wprintf' is not checked: nothing compares its arguments with its format}}

typedef void (*handler)(void *user);
void later(handler h _Noescape, void *user) __attribute__((callback(h, user)));
void visible(void *user) { // expected-note {{a 'void *' parameter is turned back into its type only in a 'static' callback}}
  *(int *)user = 1; // expected-error {{can treat memory as the wrong type}} expected-note@* {{keep the typed pointer instead of 'void *'}}
}
void use(int *n) { later(visible, n); }

int main(int argc, const char *__null_terminated _Static const *__counted_by(argc + 1) argv) { return 0; } // expected-error {{the only count 'main' is given is 'argc'}}
