// A 'const' table of pointers to 'const' structs whose own pointers are fixed.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN:   -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -include safec.h -verify -verify-ignore-unexpected=note %s
typedef long (*fn_t)(const int *);
static long impl(const int *r) { return *r; }
struct attr { const char *_Static name; int mode; fn_t show; };
static const struct attr a1 = { "foo", 1, impl };
static const struct attr *const arr[] = { &a1, &a1 };
int mode(void) { return arr[0]->mode + arr[1]->name[0]; }
long show(const int *r) { return arr[0]->show(r); }

struct attr2 { char *_Owned _Nullable buf; };
static const struct attr2 *_Nullable const owners[] = { 0 }; // expected-error {{'owners' is shared by the whole program and holds a pointer}}
static struct attr *_Nullable const not_const[] = { 0 }; // expected-error {{'not_const' is shared by the whole program and holds a pointer}}

// What a table gives is not an owner.
static const int cell = 1;
static const int *const cells[] = { &cell };
void drop(const int *_Owned p);
void free_entry(void) { drop(cells[0]); } // expected-error {{passed to 'drop': this is a borrow, not an owner}}
