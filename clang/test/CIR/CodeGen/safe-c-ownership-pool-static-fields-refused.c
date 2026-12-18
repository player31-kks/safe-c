// What the '_Static' and numbers-only rules for pool structs still refuse: a
// '_Static' field takes only literals, globals and other '_Static' pointers,
// never a pool block, a borrow or a local; and a nested struct must be numbers
// at every depth (no pointer hidden one level down, no union, no '_Atomic').
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -DDECL -verify=decl %s
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -DLOCAL -verify=local %s
// A file with an error in a declaration is not checked further, so those are
// under DECL.
#define _Owned [[clang::annotate_type("safec_owned")]]
#define _Static [[clang::annotate_type("safec_static")]]
#define _In_pool [[clang::annotate_type("safec_in_pool")]]
#define _In_pool_of(p) [[clang::annotate_type("safec_in_pool_of", #p)]]
#define _Zeroed __attribute__((annotate("safec_zeroed")))
#define NULL ((void *)0)
typedef unsigned long size_t;
typedef unsigned char u_char;
struct chunk { struct chunk *_Owned _Nullable next; };
struct pool { struct chunk *_Owned _Nullable chunks; };
struct pool *_Owned _Nullable pool_create(void);
void pool_destroy(struct pool *_Owned p);
void *_Nullable _In_pool _Zeroed pool_alloc(struct pool *p, size_t n) __attribute__((malloc, alloc_size(2)));

typedef struct { size_t buffer_size; } conf_t;

struct trak {
  struct trak *_Nullable _In_pool next;
  const conf_t *_Static _Nullable conf;
};

#ifndef DECL
// A block of the struct's own pool: read back as '_Static', it would outlive
// the pool.
void own_pool(struct pool *p, struct trak *_In_pool_of(p) t) {
  conf_t *_Nullable c = pool_alloc(p, sizeof *c);
  t->conf = c; // expected-error {{a '_Static' field holds only literals and the addresses of globals}}
}

// A borrow from the caller, which may be a pool block or a local.
void borrowed(struct pool *p, struct trak *_In_pool_of(p) t, const conf_t *c) {
  t->conf = c; // expected-error {{a '_Static' field holds only literals and the addresses of globals}}
}

// A block of another pool, which is destroyed first.
void other_pool(struct pool *p, struct trak *_In_pool_of(p) t) {
  struct pool *_Owned _Nullable q = pool_create();
  if (!q)
    return;
  conf_t *_Nullable c = pool_alloc(q, sizeof *c);
  t->conf = c; // expected-error {{a '_Static' field holds only literals and the addresses of globals}}
  pool_destroy(q);
}

#ifdef LOCAL
// A local of this frame (refused before the ownership check, which a file with
// such an error does not reach; so under LOCAL).
void local(struct pool *p, struct trak *_In_pool_of(p) t) {
  conf_t c = {1};
  t->conf = &c; // local-error {{storing the address of local 'c' through a pointer or in a global lets it outlive 'c'; return the value instead, or allocate the object with malloc and store the pointer to that}}
}
#endif
#else
// A pointer hidden one level down in a nested struct.
struct hides { int n; struct { char *_Owned _Nullable p; } in; };
struct with_hidden { struct trak *_Nullable _In_pool up; struct hides h; }; // decl-error {{field 'h' is a struct with no '_In_pool' field, but a struct with '_In_pool' fields may hold only numbers, '_In_pool' and '_Static' pointers, structs of numbers and structs like it, so that nothing in its pool can be freed except by destroying the pool}}
// Numbers in a union: unions stay refused.
union nums { int i; float f; };
struct holds_nums { int n; union nums u; };
struct with_union { struct trak *_Nullable _In_pool up; struct holds_nums h; }; // decl-error {{field 'h' is a struct with no '_In_pool' field, but a struct with '_In_pool' fields may hold only numbers, '_In_pool' and '_Static' pointers, structs of numbers and structs like it, so that nothing in its pool can be freed except by destroying the pool}}
// '_Atomic' one level down.
struct counter { _Atomic int hits; };
struct with_atomic { struct trak *_Nullable _In_pool up; struct counter c; }; // decl-error {{field 'c' is a struct with no '_In_pool' field, but a struct with '_In_pool' fields may hold only numbers, '_In_pool' and '_Static' pointers, structs of numbers and structs like it, so that nothing in its pool can be freed except by destroying the pool}}
// A '_Static' pointer to a struct that owns memory: freeing through it would
// free what the field says nothing frees.
struct owner { char *_Owned _Nullable buf; };
struct with_owner { struct trak *_Nullable _In_pool up; struct owner *_Static _Nullable o; }; // decl-error {{field 'o' is a pointer that is not '_In_pool', but a struct with '_In_pool' fields may hold only numbers, '_In_pool' and '_Static' pointers, structs of numbers and structs like it, so that nothing in its pool can be freed except by destroying the pool}}
// An array of '_Static' pointers: only a single pointer field is accepted.
struct with_array { struct trak *_Nullable _In_pool up; const char *_Static _Nullable names[2]; }; // decl-error {{field 'names' is a pointer that is not '_In_pool', but a struct with '_In_pool' fields may hold only numbers, '_In_pool' and '_Static' pointers, structs of numbers and structs like it, so that nothing in its pool can be freed except by destroying the pool}}
// A struct of numbers and a '_Static' pointer, with no '_In_pool' field.
struct named { int n; const char *_Static _Nullable name; };
struct with_named { struct trak *_Nullable _In_pool up; struct named nm; }; // decl-error {{field 'nm' is a struct with no '_In_pool' field, but a struct with '_In_pool' fields may hold only numbers, '_In_pool' and '_Static' pointers, structs of numbers and structs like it, so that nothing in its pool can be freed except by destroying the pool}}
#endif
// local-note@* {{above stopped the ownership check}}
