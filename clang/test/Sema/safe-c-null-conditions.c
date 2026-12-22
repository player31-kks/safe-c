// What a condition proves about a pointer, through the wrappers a kernel's
// macros put around it (WARN_ON's statement expression, unlikely()), and what
// it no longer proves once a later operand changes the pointer.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -include safec.h -verify -verify-ignore-unexpected=note %s
int use(int *p);
int *_Nullable get(void);
int check(void);
#define unlikely(x) __builtin_expect(!!(x), 0)
#define WARN_ON(c) ({ int ret = !!(c); if (unlikely(ret)) check(); unlikely(ret); })

int merged_or(int *_Nullable a, int *_Nullable b) { if (unlikely(!a || !b)) return -1; return use(a) + use(b); }
int merged_and(int *_Nullable a, int c) { if (unlikely(a && c)) return use(a); return 0; }
int warn(int *_Nullable a) { if (WARN_ON(!a)) return -1; return use(a); }
int warn_or(int *_Nullable a, int c) { if (WARN_ON(!a || c)) return -1; return use(a); }
int ternary(int c, int *_Nullable a, int *b) { return use((c && a) ? a : b); }
int ternary_or(int c, int *_Nullable a, int *b) { return use((!a || c) ? b : a); }
int ternary_warn(int *_Nullable a, int *b) { return use(WARN_ON(!a) ? b : a); }

int bad_merged_and(int *_Nullable a, int c) { if (unlikely(!a && c)) return -1; return use(a); } // expected-error {{passing nullable pointer to nonnull parameter 'p'}}
int bad_merged_or(int *_Nullable a, int c) { if (unlikely(a || c)) return use(a); return 0; } // expected-error {{passing nullable pointer to nonnull parameter 'p'}}
int bad_warn_and(int *_Nullable a, int c) { if (WARN_ON(!a && c)) return -1; return use(a); } // expected-error {{passing nullable pointer to nonnull parameter 'p'}}
int bad_warn_sense(int *_Nullable a) { if (WARN_ON(a)) return -1; return use(a); } // expected-error {{passing nullable pointer to nonnull parameter 'p'}}
int bad_ternary(int c, int *_Nullable a, int *b) { return use((c || a) ? a : b); } // expected-error {{passing nullable pointer to nonnull parameter 'p'}}
int bad_ternary_sense(int c, int *_Nullable a, int *b) { return use((c && a) ? b : a); } // expected-error {{passing nullable pointer to nonnull parameter 'p'}}
int bad_inside(int *_Nullable a) { if (({ int r = !a; a = get(); r; })) return -1; return use(a); } // expected-error {{passing nullable pointer to nonnull parameter 'p'}}
int bad_shadow(int *_Nullable a, int *b) { if (({ int *_Nullable a = b; !a; })) return -1; return use(a); } // expected-error {{passing nullable pointer to nonnull parameter 'p'}}

// (These were accepted.)
int bad_later(int *_Nullable a) { if (a && (a = 0, 1)) return use(a); return 0; } // expected-error {{passing nullable pointer to nonnull parameter 'p'}}
int bad_later_call(int *_Nullable a) { if (a && (a = get(), check())) return use(a); return 0; } // expected-error {{passing nullable pointer to nonnull parameter 'p'}}
int bad_later_or(int *_Nullable a) { if (!a || (a = 0, 0)) return 0; return use(a); } // expected-error {{passing nullable pointer to nonnull parameter 'p'}}
int bad_later_flag(int *_Nullable a) { int ok = a && (a = 0, 1); if (ok) return use(a); return 0; } // expected-error {{passing nullable pointer to nonnull parameter 'p'}}
int bad_later_ternary(int *_Nullable a, int *b) { return use((a && (a = 0, 1)) ? a : b); } // expected-error {{passing nullable pointer to nonnull parameter 'p'}}
int bad_pointee(int *_Nullable a) { int *_Nullable *pp = &a; if (*pp && (a = 0, 1)) return use(*pp); return 0; } // expected-error {{passing nullable pointer to nonnull parameter 'p'}}

// NULL has no alignment; what malloc returns does.
struct big { int x; } __attribute__((aligned(64)));
struct holder { struct big *_Nullable _Static p; };
void clear_big(struct holder *h) { h->p = (void *)0; h->p = ((void *)0); }
void *_Nullable _Static any(void);
void bad_big(struct holder *h) { h->p = any(); } // expected-error {{converting 'void *__single _Nullable}} expected-error {{'struct big' needs more alignment than 'malloc' gives, so this pointer may be misaligned}}
