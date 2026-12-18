// What '_In_pool_of' on a parameter or a result does not allow, and H4/H5:
// what a struct with '_In_pool' fields may not hold.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -DDECL -verify=decl,expected %s
// A file with an error in a declaration is not checked further, so those are
// under DECL.
#define _Owned [[clang::annotate_type("safec_owned")]]
#define _Static [[clang::annotate_type("safec_static")]]
#define _In_pool [[clang::annotate_type("safec_in_pool")]]
#define _In_pool_of(p) [[clang::annotate_type("safec_in_pool_of", #p)]]
#define _Zeroed __attribute__((annotate("safec_zeroed")))
#define _Resets_pool [[clang::annotate_type("safec_resets_pool")]]
#define _Take(p) __builtin_safec_take(p)
#define NULL ((void *)0)
typedef unsigned long size_t;
void free(void *_Nullable p);
struct chunk { struct chunk *_Owned _Nullable next; };
struct pool { struct chunk *_Owned _Nullable chunks; };
struct pool *_Owned _Nullable pool_create(void);
void pool_destroy(struct pool *_Owned p);
void *_Nullable _In_pool _Zeroed pool_alloc(struct pool *p, size_t n) __attribute__((malloc, alloc_size(2)));

struct node {
  int value;
  struct node *_Nullable _In_pool parent;
};

static void add_child(struct pool *p, struct node *_In_pool_of(p) parent) {
  struct node *_Nullable n = pool_alloc(p, sizeof *n);
  if (n)
    n->parent = parent;
}
static struct node *_Nullable _In_pool_of(p) new_node(struct pool *p) {
  return pool_alloc(p, sizeof(struct node));
}

// A block of another pool, passed as a block of 'p'.
void other_pool(void) {
  struct pool *_Nullable a = pool_create();
  struct pool *_Nullable b = pool_create();
  if (a && b) {
    struct node *_Nullable n = pool_alloc(b, sizeof *n);
    if (n)
      add_child(a, n); // expected-error {{argument 2 of 'add_child' must be a block of the pool passed as 'p' (it is '_In_pool_of(p)'), and this pointer is not known to be one; pass a pointer from that pool's allocator, or an '_In_pool' field of a block in it}}
  }
  if (a)
    pool_destroy(a);
  if (b)
    pool_destroy(b);
}

// A pointer to a local is in no pool.
void not_a_block(struct pool *p, struct node *n) {
  add_child(p, n); // expected-error {{argument 2 of 'add_child' must be a block of the pool passed as 'p' (it is '_In_pool_of(p)'), and this pointer is not known to be one; pass a pointer from that pool's allocator, or an '_In_pool' field of a block in it}}
}

// The owner of a pool may destroy it: never passed next to its blocks.
void consume(struct pool *_Owned p, struct node *n);
void owned_handle(void) {
  struct pool *_Nullable p = pool_create();
  if (!p)
    return;
  struct node *_Nullable n = pool_alloc(p, sizeof *n);
  if (n)
    consume(p, n); // expected-error {{'n' is passed to 'consume' after it was passed to 'consume' on line 67}} expected-note {{'n' points into what 'p' owns from here}} expected-note {{'p' is passed to 'consume' here}}
  else
    pool_destroy(p);
}
#ifdef DECL
void eat(struct pool *_Owned p, struct node *_In_pool_of(p) n); // decl-error {{'_In_pool_of(p)' needs 'p' to be a plain borrowed pool pointer, not '_Owned', '_Resets_pool', '_Static' or '_Unchecked', so the function cannot free the pool its blocks live in}}

// H3: no global holds a block (nor any borrow), so none is stored there.
static struct node *_Nullable keep; // decl-error {{'keep' can be changed by any thread, so two threads could race on it; declare it '_Thread_local' (one per thread, the same as now in a program with one thread), '_Atomic', '_Guarded_by(lock)', 'const' if it never changes, or mark it '__unsafe' if one thread sets it before the others start}} decl-error {{'keep' is shared by the whole program and holds a pointer; if it never changes put 'const' after the '*', otherwise keep it in a struct that main owns and pass that}}
void to_global(struct pool *p, struct node *_In_pool_of(p) n) {
  keep = n; // decl-error {{this global holds pointers}}
}

// H4: a struct with '_In_pool' fields holds no owner, no plain pointer.
struct owns { struct node *_Nullable _In_pool up; struct chunk *_Owned _Nullable c; }; // decl-error {{field 'c' is an '_Owned' pointer, but a struct with '_In_pool' fields may hold only numbers, '_In_pool' and '_Static' pointers, structs of numbers and structs like it, so that nothing in its pool can be freed except by destroying the pool}}
struct plain { struct node *_Nullable _In_pool up; int *_Nullable q; }; // decl-error {{field 'q' is a pointer that is not '_In_pool', but a struct with '_In_pool' fields may hold only numbers, '_In_pool' and '_Static' pointers, structs of numbers and structs like it, so that nothing in its pool can be freed except by destroying the pool}}
union u { int i; float f; };
struct with_union { struct node *_Nullable _In_pool up; union u x; }; // decl-error {{field 'x' is a union, but a struct with '_In_pool' fields may hold only numbers, '_In_pool' and '_Static' pointers, structs of numbers and structs like it, so that nothing in its pool can be freed except by destroying the pool}}

// H5: a count is 'const'.
struct counted { size_t n; char *_Nullable _In_pool __attribute__((counted_by(n))) buf; }; // decl-error {{declare 'n' 'const': it is the count of 'buf' in a pool struct, and two pointers to one block could otherwise change its bounds under each other}}
#endif

// H4: a block is not a struct that holds pointers, unless it is a pool struct.
struct text { const char *_Static _Nullable s; };
void static_in_block(struct pool *p) {
  struct text *_Nullable t = pool_alloc(p, sizeof *t); // expected-error {{a pool block may hold only numbers and '_In_pool' pointers, and this struct holds other pointers; mark its pointer fields '_In_pool', or allocate it with 'malloc' and keep it in an '_Owned' pointer}}
  (void)t;
}

// H3: a block leaves through a global, or an untagged result.
struct node *_Nullable untagged(struct pool *p, struct node *_In_pool_of(p) n) {
  return n; // expected-error {{this returns a block of the pool 'p', which dies with 'p'; declare the result '_In_pool_of(p)' so callers know}}
}
struct node *_Nullable untagged_first(struct node *_In_pool_of(p) n, struct pool *p) {
  return n; // expected-error {{this returns a block of the pool 'p', which dies with 'p'; declare the result '_In_pool_of(p)' so callers know}}
}
struct node *_Nullable _In_pool_of(p) wrong_pool(struct pool *p, struct pool *q) {
  return pool_alloc(q, sizeof(struct node)); // expected-error {{this function's result is '_In_pool_of(p)', so it returns null or a block of the pool 'p', and this value is not known to be one}}
}

// A helper's result ends with its pool.
int after_destroy(void) {
  struct pool *_Nullable p = pool_create();
  if (!p)
    return 0;
  struct node *_Nullable n = new_node(p);
  pool_destroy(p);
  return n ? n->value : 0; // expected-error {{'n' is tested after it was passed to 'pool_destroy' on line 114}} expected-note@-2 {{'n' points into what 'p' owns from here}} expected-note@-1 {{'p' is passed to 'pool_destroy' here}}
}

// A function given a pool for '_In_pool_of' parameters changes it only by
// its allocator, since its callers keep their blocks across the call.
void trim(struct pool *p, struct node *_In_pool_of(p) n) {
  free(_Take(p->chunks)); // expected-error {{'p' is the pool of an '_In_pool_of' parameter, so callers rely on its blocks staying alive across this call, and this may free some; only allocate from it here, or pass it to functions that take it the same way}}
  n->value = 1;
}
void reset_chunks(struct pool *p);
void trim_call(struct pool *p, struct node *_In_pool_of(p) n) {
  reset_chunks(p); // expected-error {{'p' is the pool of an '_In_pool_of' parameter, so callers rely on its blocks staying alive across this call, and this may free some; only allocate from it here, or pass it to functions that take it the same way}}
  n->value = 1;
}

// Two pool handles: the block is in one, the store is into the other.
void two_handles(struct pool *p, struct pool *q, struct node *_In_pool_of(p) a) {
  struct node *_Nullable b = pool_alloc(q, sizeof *b);
  if (b)
    b->parent = a; // expected-error {{'a' is in the pool of parameter 'p', but the struct holding 'parent' is in the pool of parameter 'q'; the pool of parameter 'p' may be freed first and leave 'parent' pointing at freed memory; allocate it from the struct's pool}}
}

// A call through a pointer has no parameter names.
void call_through(void (*_Nullable f)(struct pool *p, struct node *_In_pool_of(p) n), struct pool *p, struct node *_In_pool_of(p) n) {
  if (f)
    f(p, n); // expected-error {{a function with an '_In_pool_of' parameter is called by name, not through a function pointer, so the checker can see which argument is the pool}}
}

#ifdef DECL
// Every declaration says the same.
void redeclared(struct pool *p, struct node *n);
void redeclared(struct pool *p, struct node *_In_pool_of(p) n) {} // decl-error {{this declaration of 'redeclared' disagrees with an earlier one about '_In_pool_of'; every declaration must tag the same parameters with the same pool}} decl-error@-0 {{an earlier declaration marks this parameter differently}}
#endif

// H1, one owner: an owned handle is moved, never copied.
int copied_owner(void) {
  struct pool *_Nullable p = pool_create();
  if (!p)
    return 0;
  struct pool *_Owned q = p;
  struct node *_Nullable n = pool_alloc(q, sizeof *n);
  pool_destroy(p); // expected-error {{'p' is passed to 'pool_destroy' after it was moved on line 154}} expected-note@-2 {{'p' is moved here}}
  pool_destroy(q);
  return n ? n->value : 0;
}

// A pool parameter is never given another value: its blocks would change pool.
void reassigned(struct pool *p, struct pool *q, struct node *_In_pool_of(p) n) {
  p = q; // expected-error {{'p' cannot be reassigned: it is the pool of an '_In_pool_of' parameter or result, which would then name the wrong pool}}
  add_child(p, n);
}

// A local handle given another value names another pool from then on.
void local_handle(struct pool *a, struct pool *b) {
  struct pool *h = a;
  struct node *_Nullable n = pool_alloc(h, sizeof *n);
  h = b;
  struct node *_Nullable m = pool_alloc(h, sizeof *m);
  if (n && m)
    m->parent = n; // expected-error {{'n' is in the pool of parameter 'a', but the struct holding 'parent' is in the pool of parameter 'b'; the pool of parameter 'a' may be freed first and leave 'parent' pointing at freed memory; allocate it from the struct's pool}}
}

// At a merge, a block of a pool ended on one path is ended.
int merged(int k) {
  struct pool *_Nullable p = pool_create();
  if (!p)
    return 0;
  struct node *_Nullable n = pool_alloc(p, sizeof *n);
  if (k) {
    pool_destroy(p);
    p = NULL;
  }
  int v = n ? n->value : 0; // expected-error {{'n' is tested after it was passed to 'pool_destroy' on line 184}} expected-note@-5 {{'n' points into what 'p' owns from here}} expected-note@-3 {{'p' is passed to 'pool_destroy' here}}
  if (p)
    pool_destroy(p);
  return v;
}

// Tags are by name: two pool parameters are two pools, even if one is passed twice.
void two_names(struct pool *p, struct pool *q, struct node *_In_pool_of(q) n) {
  add_child(p, n); // expected-error {{argument 2 of 'add_child' must be a block of the pool passed as 'p' (it is '_In_pool_of(p)'), and this pointer is not known to be one; pass a pointer from that pool's allocator, or an '_In_pool' field of a block in it}}
}

// H1: only the owner ends a pool; a borrowed handle neither destroys nor resets it.
void pool_reset(struct pool *_Resets_pool p);
void ends_borrowed(struct pool *p, struct node *_In_pool_of(p) n) {
  pool_destroy(p); // expected-error {{passed to 'pool_destroy': this is a borrow, not an owner; move a field out with '_Take(...)', or pass on an '_Owned' variable}}
}
void resets_borrowed(struct pool *p, struct node *_In_pool_of(p) n) {
  pool_reset(p); // expected-error {{'p' is the pool of an '_In_pool_of' parameter, so callers rely on its blocks staying alive across this call, and this may free some; only allocate from it here, or pass it to functions that take it the same way}}
}
// H1: a reset ends every block of the pool.
int after_reset(void) {
  struct pool *_Nullable p = pool_create();
  if (!p)
    return 0;
  struct node *_Nullable n = new_node(p);
  pool_reset(p);
  int v = n ? n->value : 0; // expected-error {{'n' is tested after the call to 'pool_reset' on line 212}} expected-note@-2 {{'n' points into what 'p' owns from here}} expected-note@-1 {{'pool_reset' may change what 'p' owns, which can move or free what 'n' points to}} expected-note {{get 'n' again from 'p' after the call}}
  pool_destroy(p);
  return v;
}
// H3: a result in the function's own pool, which it ends.
struct node *_Nullable _In_pool_of(p) own_pool(struct pool *p) {
  struct pool *_Nullable q = pool_create();
  if (!q)
    return NULL;
  struct node *_Nullable x = pool_alloc(q, sizeof *x);
  pool_destroy(q);
  return x; // expected-error {{'x' is copied after it was passed to 'pool_destroy' on line 223}} expected-note@-2 {{'x' points into what 'q' owns from here}} expected-note@-1 {{'q' is passed to 'pool_destroy' here}}
}
