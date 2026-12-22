// An empty struct member (GNU C) has no index in the LLVM or ClangIR struct.
// Its address borrows from the struct that holds it, as any member's does.
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s

#define _Owned [[clang::annotate_type("safec_owned")]]
void *_Nullable malloc(__SIZE_TYPE__);
void free(void *_Nullable);

struct empty {};
struct nest { struct empty a, b; };
struct outer { int x; struct empty e; int y; };
struct first { struct empty e; int x; };
struct arr { int x; struct nest a[3]; };
struct holds { char *_Owned _Nullable p; struct empty e; };
int use(const struct empty *p);

int member(struct outer *o) { return use(&o->e); }
int at_offset_0(struct first *o) { return use(&o->e); }
int in_array(struct arr *o) { return use(&o->a[1].b); }
int beside_owner(struct holds *o) { return use(&o->e); }
void copy(struct outer *a, struct outer *b) { a->e = b->e; }

int after_free(void) {
  struct outer *_Owned _Nullable o = malloc(sizeof *o);
  if (!o)
    return 0;
  const struct empty *p = &o->e; // expected-note {{'p' points into what 'o' owns from here}}
  free(o); // expected-note {{'o' is freed here}}
  return use(p); // expected-error {{'p' is passed to 'use' after it was freed}}
}

int after_free_offset_0(void) {
  struct first *_Owned _Nullable o = malloc(sizeof *o);
  if (!o)
    return 0;
  const struct empty *p = &o->e; // expected-note {{'p' points into what 'o' owns from here}}
  free(o); // expected-note {{'o' is freed here}}
  return use(p); // expected-error {{'p' is passed to 'use' after it was freed}}
}

const struct empty *of_local(void) {
  struct outer o = {1, {}, 2};
  return &o.e; // expected-error {{this returns a pointer to 'o', which ends with the function}}
}

int cast_to_empty(struct outer *o) {
  return use((struct empty *)o); // expected-error {{a pointer cast has no ownership rule}}
}
