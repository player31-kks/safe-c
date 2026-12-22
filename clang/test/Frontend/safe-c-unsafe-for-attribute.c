// An attribute that is allowed only on an '__unsafe' function is what its
// '__unsafe' is for: the mark isn't reported as unneeded, and the body keeps its
// ownership checks.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN:   -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -include safec.h -verify -verify-ignore-unexpected=note %s
void free(void *_Nullable);
__unsafe __attribute__((section("__TEXT,__x"))) int placed(int x) { return x; }
__unsafe __attribute__((no_stack_protector)) int early(int x) { return x; }
__unsafe __attribute__((assume_aligned(8))) void *aligned(void *p) { return p; }

__unsafe __attribute__((section("__TEXT,__x"))) void bad_placed(int *_Owned p) { free(p); free(p); } // expected-error {{'p' is freed after it was freed}}
__unsafe __attribute__((no_stack_protector)) void bad_early(int *_Owned p) { free(p); free(p); } // expected-error {{'p' is freed after it was freed}}

// 'target' is for vector code, which no ownership rule covers.
__unsafe __attribute__((target("crc"))) int targeted(int x) { return x; }
__unsafe __attribute__((target("crc"))) void targeted_free(int *_Owned p) { free(p); free(p); }

__unsafe int unneeded(int x) { return x; } // expected-warning {{'unneeded' is '__unsafe', which turns off its ownership checks, but its body passes them}}
