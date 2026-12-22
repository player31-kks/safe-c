// A global that names a CPU register. Compiled code keeps its stack pointer and
// other values there, so '__unsafe' marks the declaration and also each use:
// one marked declaration does not let ordinary code move the stack.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple x86_64-linux-gnu -include safec.h -verify %s

register unsigned long bare asm("rsp"); // expected-error {{'bare' is a CPU register}}

__unsafe register unsigned long sp asm("rsp");

unsigned long read_ok(void) { __unsafe { return sp; } }
__unsafe unsigned long read_fn_ok(void) { return sp; }
void call_ok(void) { __unsafe { asm volatile("nop" : "+r"(sp)); } }
unsigned long size_ok(void) { return sizeof(sp); }

unsigned long read(void) { return sp; } // expected-error {{'sp' is a CPU register, which compiled code uses for its own purposes, so a write to it can corrupt any function; mark its declaration and each use of it '__unsafe'}}
void write(void) { sp = 0; } // expected-error {{'sp' is a CPU register}}
void bump(void) { sp += 8; } // expected-error {{'sp' is a CPU register}}

// A label that names a symbol is still refused.
__unsafe extern int cell asm("other"); // expected-error {{an asm label can switch off Safe C's checks}}
__unsafe int fn(int) asm("other_fn"); // expected-error {{an asm label can switch off Safe C's checks}}
