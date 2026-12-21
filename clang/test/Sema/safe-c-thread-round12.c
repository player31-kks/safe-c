// Blind thread round 12: three ways to make the lock checker believe
// something untrue, and a crash.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -verify %s

struct _Capability("mutex") mutex { int state; };
void mutex_lock(struct mutex *m) _Acquires(m);
void mutex_unlock(struct mutex *m) _Releases(m);
struct mutex stats_lock;
int hits _Guarded_by(stats_lock);

// A pointer taken before the annotated redeclaration keeps the bare type.
void bump(void);
void (*early)(void) = bump;
void bump(void) _Requires(&stats_lock); // expected-error {{'bump' gains a lock annotation its earlier declaration does not have}}

// Annotated from the start: fine, and repeating it is fine.
void bump2(void) _Requires(&stats_lock);
void bump2(void) _Requires(&stats_lock);

// Safe C's own marks and the system's macros cannot be redefined.
#undef _Releases // expected-error {{undefining '_Releases' changes what}}

// A macro of the program's own may be.
#define MINE 1
#undef MINE
#define MINE 2

_Atomic _Bool flag;

// Blind thread round 14: __counted_by on a struct tag crashed.
struct __counted_by(1) tagged { int x; }; // expected-error {{Safe C has no rules for this}}
