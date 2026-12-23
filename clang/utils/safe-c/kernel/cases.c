// Small programs from a port of the Linux kernel to Safe C, one per problem it hit, and beside them code that must
// stay refused. check.ts runs each: "//- name | goal | modes | flags". Goals: accepted, refused, runs (exit 0), traps.
// Modes: off and on are -safe-c-ownership=false and true. "//+" starts a second file ("//+ h" a header, 1.h). known.txt lists the open ones.

//- 02-empty-struct | runs | off on
struct empty {};
static int helper(struct empty *s) { return s == 0; }
int main(void) { struct empty s = {}; return helper(&s); }
//- 03-read-in-block | runs | off
struct box { int *p; };
__attribute__((noinline)) int get(struct box *b) { int *_Nullable q; __unsafe { q = b->p; } if (!q) return 0; return *q; }
int main(void) { struct box b = {0}; return get(&b); }
//- 03-read-in-function | runs | off
struct box { int *p; };
__attribute__((noinline)) __unsafe int get(struct box *b) { int *_Nullable q = b->p; if (!q) return 0; return *q; }
int main(void) { struct box b = {0}; return get(&b); }
//- 03-bad-follow | traps | off
struct box { int *p; };
__attribute__((noinline)) __unsafe int get(struct box *b) { return *b->p; }
int main(void) { struct box b = {0}; return get(&b); }
//- 03-bad-read-after-block | traps | off
struct box { int *p; };
__attribute__((noinline)) int get(struct box *b) { int *_Nullable q; __unsafe { q = b->p; } q = b->p; return q != 0; }
int main(void) { struct box b = {0}; return get(&b); }
//- 04-register-global | accepted | off on | --target=x86_64-linux-gnu -ffreestanding
__unsafe register unsigned long sp asm("rsp");
unsigned long f(void) { __unsafe { return sp; } }
//- 04-bad-unmarked | refused | off on | --target=x86_64-linux-gnu -ffreestanding
register unsigned long sp asm("rsp");
unsigned long f(void) { return sp; }
//- 05-cleanup-ms-extensions | accepted | off on | -fms-extensions
struct wrap { int val; };
void cleanup_fn(struct wrap *w) { w->val = 0; }
__unsafe int f(void) { __attribute__((cleanup(cleanup_fn))) struct wrap w = {0}; return w.val; }
//- 09-empty-member | accepted | off on
struct empty {};
struct outer { int x; struct empty e; };
void f(struct empty *p);
void g(struct outer *o) { f(&o->e); }
//- 10-offsetof-index | accepted | off on
struct s { int a[2]; };
__unsafe unsigned long off(int idx) { return __builtin_offsetof(struct s, a[idx]); }
//- 10-counted-global | accepted | off on
struct reg { unsigned long base; };
struct mtype { unsigned long max; struct reg *_Unchecked __attribute__((counted_by(max))) regions; };
__unsafe static struct reg init_regs[4];
__unsafe struct mtype g_mt = { .regions = init_regs, .max = 4 };
//- 11-null-aligned | accepted | off on
struct big { int x; } __attribute__((aligned(64)));
struct holder { struct big *_Nullable _Static p; };
void clear(struct holder *h) { h->p = ((void *)0); }
//- 11-null-statement-expression | accepted | off on
int use(int *p);
int f(int *_Nullable p) { int r = ({ int ret = !!(!p); ret; }); if (r) return -1; return use(p); }
//- 11-null-ternary | accepted | off
int use(int *p);
int f(int cond, int *_Nullable a, int *b) { int *p = (cond && a) ? a : b; return use(p); }
//- 11-null-expect | accepted | off on
int use(int *p, int *q);
int f(int *_Nullable a, int *_Nullable b) { if (__builtin_expect(!!(!a || !b), 0)) return -1; return use(a, b); }
//- 11-bad-expect-and | refused | off on
int use(int *p, int *q);
int f(int *_Nullable a, int *_Nullable b) { if (__builtin_expect(!!(!a && !b), 0)) return -1; return use(a, b); }
//- 11-bad-ternary-or | refused | off on
int use(int *p);
int f(int cond, int *_Nullable a, int *b) { int *p = (cond || a) ? a : b; return use(p); }
//- 11-bad-statement-expression | refused | off on
int use(int *p);
int f(int *_Nullable p) { int r = ({ int ret = !!(!p); p = 0; ret; }); if (r) return -1; return use(p); }
//- 12-opaque-global | runs | off
struct s { int x; };
const struct s g = { 1 };
void take(const struct s *p) { (void)p; }
//+
struct s;
extern const struct s g;
void take(const struct s *p);
int main(void) { take(&g); return 0; }
//- 12-opaque-inner | runs | off
struct inner;
struct outer { struct inner *_Static _Nullable in; };
void f(struct outer *o) { (void)o; }
//+
struct inner { int y; };
struct outer { struct inner *_Static _Nullable in; };
void f(struct outer *o);
int main(void) { struct outer o = { 0 }; f(&o); return 0; }
//- 12-bad-different-struct | refused | off on
struct s { int x; };
int take(const struct s *p) { return p->x; }
//+
struct s { long pad; int x; };
int take(const struct s *p);
int main(void) { struct s v = { 1, 0 }; return take(&v); }
//- 13-section | accepted | off on
#ifdef __APPLE__
#define SEC "__TEXT,init"
#else
#define SEC ".init.text"
#endif
__unsafe __attribute__((__section__(SEC))) void f(void) {}
//- 13-bad-section-unmarked | refused | off on
#ifdef __APPLE__
#define SEC "__TEXT,init"
#else
#define SEC ".init.text"
#endif
__attribute__((__section__(SEC))) void f(void) {}
//- 13-nostdinc | accepted | off on | -nostdinc
int second(const int *__counted_by(n) p, unsigned long n) { return n > 1 ? p[1] : 0; }
//- 14-volatile-struct | accepted | off on
typedef struct { unsigned long pte; } pte_t;
__unsafe pte_t read_pte(pte_t *ptep) { return *(volatile pte_t *)ptep; }
//- 15-unchecked-parameter | accepted | off on
__unsafe int f(int *_Unchecked p) { return *p; }
//- 15-unneeded-unsafe | accepted | off on
#pragma clang diagnostic ignored "-Wunused-unsafe"
__unsafe int f(int a) { return a + 1; }
//- 15-bad-unmarked | refused | on
int f(int *_Unchecked p) { return *p; }
//- 16-legacy-extern | accepted | off on
#include "1.h"
int f(void) { __unsafe { return g_in; } }
//+ h
#pragma clang safe_c legacy
__unsafe extern int g_in;
//- 16-bad-unmarked-use | refused | off on
#include "1.h"
int f(void) { return g_in; }
//+ h
#pragma clang safe_c legacy
__unsafe extern int g_in;
//- 17-empty-array | runs | off
struct vec { unsigned long addr; };
__unsafe void init(struct vec *v, void *_Unchecked p) { v->addr = (unsigned long)p; }
__attribute__((noinline)) int other(int *p) { return *p; }
__attribute__((noinline)) __unsafe int f(int *p) { struct vec v = {0}; int *a[0]; init(&v, a); return other(p); }
int main(void) { int x = 0; return f(&x); }
//- 17-bad-plain-parameter | traps | off
__attribute__((noinline)) int first(int *p) { return *p; }
__attribute__((noinline)) __unsafe int f(void) { int a[0]; return first(a) * 0; }
int main(void) { return f(); }
//- 18-asm-in-block | accepted | off on
void f(void) { __unsafe { __asm__ volatile("nop"); } }
//- 18-asm-pointer-in-block | accepted | off on
void f(int *p) { __unsafe { __asm__ volatile("" : : "r"(p)); } }
//- 18-compound-literal-global | accepted | off on
struct S { int x; };
__unsafe struct S g = (struct S){ .x = 1 };
//- 18-pointer-pointer-result | accepted | off on
__unsafe char **foo(void) { return 0; }
extern typeof(foo) foo;
//- 18-bad-pointer-pointer-unmarked | refused | on
char *_Nullable *_Nullable foo(void) { return 0; }
//- 19-opaque-sentinel | accepted | off on
struct opq;
extern const struct opq opq_sentinel;
static inline int is_sentinel(const struct opq *p) { return p == &opq_sentinel; }
int f(const struct opq *p) { return is_sentinel(p); }
//- 20-const-function-pointer | accepted | off on
struct pt_regs;
static long impl(const struct pt_regs *r) { return r == 0; }
long (*const single)(const struct pt_regs *) = impl;
//- 20-const-table | accepted | off on
struct pt_regs;
typedef long (*fn_t)(const struct pt_regs *);
static long impl(const struct pt_regs *r) { return r == 0; }
const fn_t table[] = { impl };
//- 20-bad-writable-function-pointer | refused | on
static long impl(int r) { return r; }
long (*single)(int) = impl;
//- 21-const-pointer-table | accepted | off on
struct attr { const char *_Static name; int mode; };
static const struct attr a1 = { "foo", 1 };
static const struct attr *_Nullable const arr[] = { &a1, 0 };
int f(void) { return arr[0] != 0; }
//- 21-unsafe-global-pointer | accepted | off on
struct item { int x; };
__unsafe static struct item def_item = { .x = 1 };
__unsafe struct item *gp = &def_item;
//- 21-bad-global-pointer-unmarked | refused | on
struct item { int x; };
struct item *_Nullable gp;
//- 22-typeof-prototype | accepted | off on
struct s { int weight; };
int f(struct s *_Unchecked *__counted_by(n) c, int n) { return c != 0 && n > 0; }
extern typeof(f) f;
//- 23-unsafe-static-local | accepted | off on | -Werror=unused-unsafe
struct rs { int a; };
int f(void) { __unsafe static struct rs r = { 1 }; return r.a; }
//- 23-bad-static-local-unmarked | refused | on
struct rs { int a; };
int f(void) { static struct rs r = { 1 }; r.a++; return r.a; }
//- 24-wide-local | refused | off on
unsigned long parse(const char *p, char *_Unchecked *endp);
__unsafe unsigned long f(const char *p) { char *endp; return parse(p, &endp); }
//- 24-single-local | accepted | off on
unsigned long parse(const char *p, char *_Unchecked *endp);
__unsafe unsigned long f(const char *p) { char *__single endp = 0; return parse(p, &endp); }
//- 25-callback-in-unsafe | accepted | off on
struct ctx;
__unsafe int f(struct ctx *fc, char *(*sep)(char **)) { return fc == 0 && sep == 0; }
//- 25-callback-unchecked | accepted | off on
struct ctx;
int f(struct ctx *fc, char *(*sep)(char *_Unchecked *)) { return fc == 0 && sep == 0; }
//- 385-file-asm | accepted | off on
#define EXPORT(fn) __unsafe asm("")
EXPORT(f);
//- 385-bad-file-asm-unmarked | refused | off on
#define EXPORT(fn) __unsafe asm(""); asm("")
EXPORT(f);
//- 12-unsafe-declaration | runs | off
#ifdef __aarch64__
#define ZERO "mov w0, #0\n"
#else
#define ZERO "xorl %eax, %eax\n"
#endif
__unsafe __asm__(".text\n.globl _from_asm\n.globl from_asm\n_from_asm:\nfrom_asm:\n" ZERO "ret\n");
//+
__unsafe int from_asm(void);
int main(void) { return from_asm(); }
//- 30-unmarked-err-ptr | traps | off on
struct big { unsigned long a[24]; };
__unsafe __attribute__((noinline)) struct big *_Static make(long e) { return __unsafe_forge_single(struct big *, e); }
__attribute__((noinline)) int is_err(const void *_Nullable p) { return (unsigned long)p >= (unsigned long)-4095L; }
__attribute__((noinline)) int big_is_err(const struct big *_Nullable p) { return is_err(p); }
__attribute__((noinline)) struct big *_Static pass_on(long e) { struct big *p = make(e); return p; }
int main(void) {
  struct big *p = make(-17), *q = pass_on(-1), *r = make(-4095);
  return !(is_err(p) && big_is_err(p) && is_err(q) && big_is_err(q) && big_is_err(r));
}
//- 30-unmarked-err-ptr-O0 | traps | off on | -O0
struct big { unsigned long a[24]; };
__unsafe struct big *_Static make(long e) { return __unsafe_forge_single(struct big *, e); }
__unsafe char *_Static text(long e) { return __unsafe_forge_single(char *, e); }
int is_err(const void *_Nullable p) { return (unsigned long)p >= (unsigned long)-4095L; }
int big_is_err(const struct big *_Nullable p) { return is_err(p); }
int main(void) { struct big *p = make(-17); char *s = text(-1); return !(is_err(p) && big_is_err(p) && is_err(s)); }
//- 30-bad-err-ptr-read | traps | off on | -O0
struct big { unsigned long a[24]; };
__unsafe __attribute__((noinline)) struct big *_Static make(long e) { return __unsafe_forge_single(struct big *, e); }
int main(void) { struct big *p = make(-17); return (int)p->a[3]; }
//- 30-err-ptr-stored | traps | off on
struct big { unsigned long a[24]; };
struct holder { struct big *_Static _Nullable b; };
__unsafe __attribute__((noinline)) struct big *_Static make(long e) { return __unsafe_forge_single(struct big *, e); }
__attribute__((noinline)) void keep(struct holder *h, long e) { struct big *p = make(e); h->b = p; }
int main(void) { struct holder h = {0}; keep(&h, -17); return h.b == 0; }
//- 30-bad-past-end | traps | off on
struct big { unsigned long a[24]; };
__attribute__((noinline)) int use(const struct big *_Nullable p) { return p != 0; }
int main(int argc, char *_Nullable *_Nonnull argv) { struct big b[2] = {0}; struct big *p = b; p += argc + 1; return use(p); }
//- 30-bad-past-end-as-void | traps | off on
struct big { unsigned long a[24]; };
__attribute__((noinline)) int use(const void *_Nullable p) { return p != 0; }
int main(int argc, char *_Nullable *_Nonnull argv) { struct big b[2] = {0}; struct big *p = b; p += argc + 1; return use(p); }
//- 30-bad-before-start | traps | off on
struct big { unsigned long a[24]; };
__attribute__((noinline)) int use(const struct big *_Nullable p) { return p != 0; }
int main(int argc, char *_Nullable *_Nonnull argv) { struct big b[2] = {0}; struct big *p = b; p -= argc; return use(p); }
//- 31-null-in-table | refused | off on
#include <stddef.h>
static const char *const t[] = {"a", "b", NULL};
int main(void) { int n = 0; for (int i = 0; t[i]; i++) n++; return n != 2; }
//- 31-null-in-nullable-table | runs | off on
#include <stddef.h>
static const char *_Nullable const t[] = {"a", "b", NULL};
int main(void) { int n = 0; for (int i = 0; t[i]; i++) n++; return n != 2; }
//- 32-own-abort | accepted | off on
void abort(void) { while (1) { } }
__attribute__((used)) static void *const sym = (void *)&abort;
void reg(void (*cb)(void));
void caller(void) { reg(abort); }
//- 32-bad-library-abort | refused | on
#include <stdlib.h>
void reg(void (*cb)(void));
void caller(void) { reg(abort); }
//- 32-own-noreturn-callback | accepted | off on
__attribute__((noreturn)) void die(void) { while (1) { } }
void reg(void (*cb)(void));
void caller(void) { reg(die); }
//- 32-bad-returning-as-noreturn | refused | off on
void back(void) { }
void reg(__attribute__((noreturn)) void (*cb)(void));
void caller(void) { reg(back); }
