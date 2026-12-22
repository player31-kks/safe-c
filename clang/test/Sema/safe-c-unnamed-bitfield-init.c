// A braced list has no entry for a bit-field with no name, so the fields after
// one were matched with the wrong initializers: a crash, or a count read from
// another field.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -include safec.h -verify -verify-ignore-unexpected=note %s
struct inner { int a; };
struct s { unsigned : 0; union { int x; } u; struct inner next; };
const struct s g = { .next = { 0 } };

struct counted { unsigned : 0; int a; int n; int *__attribute__((__counted_by__(n))) p; };
const struct counted empty = { .a = 1, .n = 0 };

// The count is 'n', not the field after it.
static const int cells[1] = {1};
struct wrong { unsigned : 0; int n; int m; const int *_Static __counted_by(n) p; };
const struct wrong too_many = { .n = 100, .m = 1, .p = cells }; // expected-error {{initializing 'too_many.p' of type 'const int *__single __counted_by(n)}}
// (This one was accepted, and read past the end of 'cells'.)
const struct wrong too_many_0 = { .n = 100, .m = 0, .p = cells }; // expected-error {{initializing 'too_many_0.p' of type 'const int *__single __counted_by(n)}}
const struct wrong right = { .n = 1, .m = 100, .p = cells };

struct two { int n : 4; int : 4; int : 4; int m; int *_Nullable __counted_by_or_null(m) q; };
const struct two t = { .n = 1, .m = 3, .q = 0 };

// In a function, where the check of a count can run.
int local(int n) {
  int a[2] = {1, 2};
  struct { unsigned a : 3; unsigned : 0; int n; int *_Nullable __counted_by_or_null(n) p; } none = { .a = 1, .n = 0, .p = 0 };
  struct { unsigned : 8; int n; int *__counted_by(n) p; int pad; } some = { .n = n, .p = a, .pad = 2 };
  return none.p == 0 && some.n > 0 ? some.p[0] : 0;
}

// The null checker names the right field too.
const int *_Nullable _Static maybe(void);
const int *_Static always(void);
struct ptrs { unsigned : 8; const int *_Nonnull _Static p; const int *_Nullable _Static q; };
void first(void) { struct ptrs x = { .p = maybe(), .q = always() }; (void)x; } // expected-error {{assigning nullable pointer to nonnull member 'p'}}
void second(void) { struct ptrs x = { .p = always(), .q = maybe() }; (void)x; }
