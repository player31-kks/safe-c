// '__unsafe' on a function allows a signature no ownership rule covers, and on a
// global an initializer that is a compound literal. Ordinary code that calls such
// a function is still refused.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN:   -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -include safec.h -verify -verify-ignore-unexpected=note %s
struct item { int x; };

// A compound literal is a global of its own.
__unsafe struct item lit = (struct item){ .x = 1 };
__unsafe struct item *lit_p = &(struct item){ 2 };
const struct item *const bad_lit = &(struct item){ 3 }; // expected-error {{a compound literal outside a function is a global any thread can change}}

// Signatures with no rule.
__unsafe char *_Nullable *_Nullable split(void) { return 0; }
__unsafe void fill(int *_Owned _Nullable **out) { (void)out; }
void call_split(void) { (void)split(); } // expected-error {{no ownership rule covers 'split'}}
void call_block(void) { __unsafe { (void)split(); } } // expected-error {{no ownership rule covers 'split'}}
__unsafe void call_ok(void) { char *_Nullable *_Nullable v = split(); (void)v; }
char *_Nullable *_Nullable unmarked(void) { return 0; } // expected-error {{returns a pointer to a pointer, which has no rule}}
