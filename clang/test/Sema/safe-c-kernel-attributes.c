// Attributes for tools and diagnostics are allowed; ones the optimizer or the
// linker acts on need '__unsafe'.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple x86_64-unknown-linux-gnu -include safec.h -verify %s
__attribute__((patchable_function_entry(0, 0))) void entry(void) {}
__attribute__((no_instrument_function)) void untraced(void) {}
__attribute__((__error__("never called"))) void never(void);
__attribute__((__no_profile_instrument_function__)) void unprofiled(void) {}
const char tag[4] __attribute__((__nonstring__)) = "abcd";

__unsafe __attribute__((section(".init.text"))) void init(void) {}
__unsafe __attribute__((__no_stack_protector__)) void early(void) {}
__unsafe __attribute__((target("ssse3"))) void vector(void) {}
__unsafe __attribute__((__assume_aligned__(8))) void *aligned(void *p) { return p; }

__attribute__((section(".init_array"))) void bad_init(void) {} // expected-error {{'section' can switch off Safe C's checks; remove it, or keep it only in code marked '__unsafe'}}
__attribute__((target("ssse3"))) void bad_vector(void) {} // expected-error {{'target' can switch off}}
__attribute__((__no_stack_protector__)) void bad_early(void) {} // expected-error {{'__no_stack_protector__' can switch off}}
__attribute__((__assume_aligned__(8))) void *bad_aligned(void *p) { return p; } // expected-error {{'__assume_aligned__' can switch off}}
int not_a_string(void) { const char *__null_terminated s = tag; return *s; } // expected-error {{initializing 'const char *__single __terminated_by(0)'}}
