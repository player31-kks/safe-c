// 'extern typeof(f) f;' (EXPORT_SYMBOL) repeats a declaration: it neither fails nor
// loosens f.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN:   -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -include safec.h -verify -verify-ignore-unexpected=note %s
void free(void *_Nullable);
struct item { int x; };

__unsafe char *_Nullable *_Nullable split(void) { return 0; }
extern typeof(split) split;
void take(int *_Owned p) { free(p); }
extern typeof(take) take;
void twice(int *_Owned p) {
  take(p);
  take(p); // expected-error {{'p' is passed to 'take' after it was passed to 'take' on line 13}}
}
void borrowed(int *p) { take(p); } // expected-error {{passed to 'take': this is a borrow, not an owner}}

int counted(struct item *_Unchecked *__counted_by(n) c, int n) { return c != 0 && n > 0; }
extern typeof(counted) counted;
int call_counted(struct item *a) { return counted(&a, 1); } // expected-error {{this takes the address of an '_Unchecked' variable}}
