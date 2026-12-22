// '__unsafe' on a global that holds a pointer allows it. Ordinary code that uses
// it is still refused, since nothing checked what it gets.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN:   -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -include safec.h -verify -verify-ignore-unexpected=note %s
void free(void *_Nullable);
struct item { int x; };

__unsafe static struct item def_item = { .x = 1 };
__unsafe struct item *gp = &def_item;
int use(void) { return gp->x; } // expected-error {{this global is '__unsafe' and holds pointers; use it only inside '__unsafe'}}
void put(struct item *p) { gp = p; } // expected-error {{this global is '__unsafe' and holds pointers}}
int use_block(void) { __unsafe { return gp->x; } }
__unsafe void put_ok(struct item *p) { gp = p; }

struct item *_Nullable bare; // expected-error {{'bare' can be changed by any thread}} expected-error {{'bare' is shared by the whole program and holds a pointer}}

// What such a global gives is '_Unchecked': followed only inside '__unsafe', and
// not freed.
void leak_out(void) {
  struct item *_Unchecked p;
  __unsafe { p = gp; }
  (void)p->x; // expected-error {{an '_Unchecked' pointer is followed only inside '__unsafe'}}
}
