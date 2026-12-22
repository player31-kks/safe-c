// A callback that is given the address of a pointer: refused unless the pointer is
// '_Unchecked' or the function is '__unsafe'.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN:   -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -include safec.h -verify -verify-ignore-unexpected=note %s
void free(void *_Nullable);
struct item { int x; };

__unsafe int parse(struct item *fc, char *_Nullable (*sep)(char **)) { return fc->x + (sep != 0); }
extern typeof(parse) parse;
int cb(char *_Nullable (*sep)(char **)) { return sep != 0; } // expected-error {{this function pointer's type has no rule}}
typedef int next_t(char *_Unchecked *);
int each(next_t *next, char *_Unchecked q) { char *_Unchecked __single p = q; return next(&p); }
int each_bad(next_t *next, char *_Owned q) { int r = next(&q); free(q); return r; } // expected-error {{this takes the address of an '_Unchecked' variable}}
