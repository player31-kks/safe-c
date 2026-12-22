// The optimizer takes an 'int *' and a 'float *' as never overlapping (C23
// 6.5.1p7), so with both pointing at one object a read can miss a write. Safe C
// refuses the ways to get the second pointer.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -verify -verify-ignore-unexpected=note %s


int set(int *i, float *f);
int longs(long *a, long long *b);
int halves(short *a, _Float16 *b);

int cast(int x) { return set(&x, (float *)&x); }             // expected-error {{'int' and 'float' pointers to the same memory}}
int same_size(long x) { return longs(&x, (long long *)&x); } // expected-error {{'long' and 'long long' pointers to the same memory}}
int half(short x) { return halves(&x, (_Float16 *)&x); }     // expected-error {{pointers to the same memory}}
void kept(int *p) {
  float *f = (float *)p; // expected-error {{'int' and 'float' pointers to the same memory}}
  *f = 1;
}

// The result is the argument itself, so this isn't left to the library.
void launder(int *p) {
  float *f = __builtin_launder((float *)p); // expected-error {{pointers to the same memory}}
  *f = 1;
}

struct A { int v; };
struct B { int v; };
struct M { int i; float f; };
void structs(struct A *a, struct M *m) {
  struct B *b = (struct B *)a; // expected-error {{pointers to the same memory}}
  int *i = (int *)m;           // expected-error {{pointers to the same memory}}
  b->v = *i;
}

struct __attribute__((packed)) P { int v; };
struct __attribute__((packed)) Q { float v; };
int packed(void) {
  char b[4] = {0};
  struct P *p = (struct P *)b; // expected-error {{pointers to the same memory}}
  struct Q *q = (struct Q *)b; // expected-error {{pointers to the same memory}}
  q->v = 1;
  return p->v;
}

union U { int i; float f; };
union N { struct { int x; } a; struct { float x; } b; };
union R { int i[2]; float f[2]; };
int members(union U *u) { return set(&u->i, &u->f); } // expected-error 2 {{a member of a union whose members have different types}}
int nested(union N *n) { return set(&n->a.x, &n->b.x); } // expected-error 2 {{a member of a union whose members have different types}}
int elements(union R *r) { return set(&r->i[1], &r->f[1]); } // expected-error 2 {{a member of a union whose members have different types}}
int decayed(union R *r) { return set(r->i, r->f); } // expected-error 2 {{a member of a union whose members have different types}}

// Accepted: C lets each of these read the other's memory.
void sign(int *p) { unsigned *u = (unsigned *)p; *u = 1; }
void bytes(struct M *m) { char *c = (char *)m; c[0] = 1; }
void first(struct A *a) { int *i = (int *)a; *i = 1; }
enum E : unsigned { E0 };
void enums(enum E *e) { unsigned *u = (unsigned *)e; *u = 0; }
union Same { int i; unsigned u; };
int same_union(union Same *u) { int *i = &u->i; unsigned *v = &u->u; *v = 1; return *i; }
// The rewrites the errors suggest.
float copy(int x) { float f; __builtin_memcpy(&f, &x, sizeof f); return f; }
float through(int x) { union U u = {.i = x}; return u.f; }
// '__unsafe' covers it.
void trusted(int *p) { __unsafe { float *f = (float *)p; *f = 1; } }
// A struct of bytes may be put over a buffer: bytes may read anything.
struct wire { unsigned char type; unsigned char len[4]; };
int over(const unsigned char *__counted_by(5) buf) { const struct wire *w = (const struct wire *)buf; return w->len[0]; }
union One { struct M m; };
union Twins { struct M a; struct M b; };
struct M *one(union One *u) { struct M *m = &u->m; return m; }
void twins(union Twins *t) { struct M *a = &t->a, *b = &t->b; a->i = 1; b->i = 2; }
