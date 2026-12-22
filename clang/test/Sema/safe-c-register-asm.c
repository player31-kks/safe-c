// Inline assembly that only computes an integer from integers is allowed on
// 64-bit ARM. Anything the checker does not recognize is refused.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -triple arm64-apple-macos14 -fsafe-c -fbounds-safety -fsyntax-only -verify %t/ok.c
// RUN: %clang_cc1 -triple aarch64-linux-gnu -fsafe-c -fbounds-safety -fsyntax-only -verify %t/ok.c
// RUN: not %clang_cc1 -triple arm64-apple-macos14 -fsafe-c -fbounds-safety -fsyntax-only %t/bad.c 2>&1 | FileCheck %t/bad.c
// RUN: not %clang_cc1 -triple x86_64-linux-gnu -fsafe-c -fbounds-safety -fsyntax-only %t/ok.c 2>&1 | FileCheck --check-prefix=X86 %s
// X86: refused because on x86-64 only a single 'cpuid' or 'xgetbv' is allowed

//--- ok.c
// expected-no-diagnostics
typedef unsigned long long u64;
unsigned crc_byte(unsigned c, unsigned char b) {
  __asm__ volatile("crc32b %w0, %w0, %w1" : "+r"(c) : "r"(b));
  return c;
}
unsigned crc_word(unsigned c, u64 w) {
  __asm__("crc32x %w[c], %w[c], %x[w]" : [c] "+r"(c) : [w] "r"(w));
  return c;
}
u64 carryless(unsigned a, u64 b) {
  u64 r;
  __asm__("pmull %0.1q, %1.1d, %2.1d" : "=w"(r) : "w"((u64)a), "w"(b));
  return r;
}
u64 high(u64 a, u64 b) {
  u64 r;
  __asm__("umulh %0, %1, %2" : "=r"(r) : "r"(a), "r"(b));
  return r;
}
u64 steps(u64 a, u64 b) {
  u64 r;
  __asm__("eor %0, %1, %2, lsl #3\n\tadd %0, %0, #0x10\n\tror %0, %0, %1"
          : "=&r"(r) : "r"(a), "r"(b));
  return r;
}
u64 constant(void) {
  u64 r;
  __asm__("movz %0, #1, lsl #16\n movk %0, #2" : "=r"(r));
  return r;
}
void pause(void) { __asm__ volatile("yield" : : : "memory"); }

//--- bad.c
typedef unsigned long long u64;
#define BAD(...) { u64 r = 0, s = 0; __asm__(__VA_ARGS__); }
struct s { u64 n; };
enum e { A, B };
u64 global;
// CHECK: 'ldr' is not on the list
void load(u64 a) BAD("ldr %0, [%1]" : "=r"(r) : "r"(a))
// CHECK: 'str' is not on the list
void store(u64 a) BAD("str %0, [%0]" : : "r"(a))
// CHECK: 'prfm' is not on the list
void prefetch(u64 a) BAD("prfm pldl1keep, [%0]" : : "r"(a))
// CHECK: 'b' is not on the list
void branch(void) BAD("b other")
// CHECK: 'svc' is not on the list
void syscall(void) BAD("svc #0")
// CHECK: 'mrs' is not on the list
void sysreg(void) BAD("mrs %0, tpidr_el0" : "=r"(r))
// CHECK: 'adds' is not on the list
void flags(u64 a) BAD("adds %0, %1, %1" : "=r"(r) : "r"(a) : "cc")
// CHECK: '.inst' is not on the list
void directive(void) BAD(".inst 0")
// CHECK: '/' is not supported in it
void comment(u64 a) BAD("add %0, %1, %1 // x" : "=r"(r) : "r"(a))
// CHECK: ':' is not supported in it
void label(void) BAD("x: nop")
// CHECK: ';' is not supported in it; separate instructions with '\n'
void semicolon(void) BAD("nop; nop")
// CHECK: '$' is not supported in it
void dollar(void) BAD("mov %0, $1" : "=r"(r))
// CHECK: '{' is not supported in it
void dialects(void) BAD("{nop|brk #0}")
// CHECK: 'sp' is not an operand of the asm statement
void stack(void) BAD("mov sp, %0" : : "r"(s))
// CHECK: 'x19' is not an operand of the asm statement
void named_write(void) BAD("mov x19, %0" : : "r"(s))
// CHECK: 'x19' is not an operand of the asm statement
void named_read(void) BAD("mov %0, x19" : "=r"(r))
// CHECK: 'xzr' is not an operand of the asm statement
void zero_write(void) BAD("mov xzr, %0" : : "r"(s))
// CHECK: 'nope' is not an operand of the asm statement
void symbol(void) BAD("mov %0, nope" : "=r"(r))
// CHECK: '%1' is not an operand of the asm statement
void out_of_range(void) BAD("mov %0, %1" : "=r"(r))
// CHECK: it writes to '%0', which is an input
void writes_input(void) BAD("add %0, %0, #1" : : "r"(s))
// CHECK: '%0' is read before it is set
void read_unset(void) BAD("add %0, %0, #1" : "=r"(r))
// CHECK: '%0' is read before it is set
void movk_unset(void) BAD("movk %0, #1" : "=r"(r))
// CHECK: it does not set its output
void output_unset(void) BAD("nop" : "=r"(r))
// CHECK: '%x1' reads 64 bits of a value that has 32
void too_wide(int a) BAD("mov %0, %x1" : "=r"(r) : "r"(a))
// CHECK: '%w1' reads 32 bits of a value that has 8
void narrow(char a) BAD("mov %w0, %w1" : "=r"(r) : "r"(a))
// CHECK: '%1.2d' is not supported
void vector_top(void) BAD("pmull %0.1q, %1.2d, %1.2d" : "=w"(r) : "w"(s))
// CHECK: '%0' is in the wrong kind of register
void wrong_class(void) BAD("mov %0, %1" : "=w"(r) : "w"(s))
// CHECK: input '%2' is read after the output is written
void shared(u64 a, u64 b) BAD("mov %0, %1\n add %0, %0, %2" : "=r"(r) : "r"(a), "r"(b))
// CHECK: constraint '=m' is not supported
void memory_output(void) BAD("nop" : "=m"(r))
// CHECK: constraint 'm' is not supported
void memory_input(void) BAD("nop" : : "m"(r))
// CHECK: constraint '0' is not supported
void tied(void) BAD("add %0, %0, #1" : "=r"(r) : "0"(s))
// CHECK: it has more than one output
void two(void) BAD("nop" : "+r"(r), "+r"(s))
// CHECK: it names the register 'x19'
void clobber(void) BAD("nop" : : : "x19")
// CHECK: an input is not a local integer variable or a constant; copy it to a local variable first
void pointer(u64 *p) BAD("mov %0, %1" : "=r"(r) : "r"(p))
// CHECK: an input is not a local integer variable or a constant; copy it to a local variable first
void element(u64 *__attribute__((__counted_by__(2))) p) BAD("mov %0, %1" : "=r"(r) : "r"(p[5]))
// CHECK: an input is not a local integer variable or a constant; copy it to a local variable first
void assignment(u64 a) BAD("mov %0, %1" : "=r"(r) : "r"(a = 1))
// CHECK: its output is not a local integer variable
void pointer_out(u64 *p) { __asm__("mov %0, #1" : "=r"(p)); }
// CHECK: its output is not a local integer variable
void field(struct s *p) { __asm__("mov %0, #1" : "=r"(p->n)); }
// CHECK: its output is not a local integer variable
void global_out(void) { __asm__("mov %0, #1" : "=r"(global)); }
// CHECK: its output is a bool or an enum
void boolean(void) { _Bool b; __asm__("mov %w0, #2" : "=r"(b)); }
// CHECK: its output is a bool or an enum
void enumeration(void) { enum e b; __asm__("mov %w0, #2" : "=r"(b)); }
// CHECK: its output is not a local integer variable
void bound_out(void) { register u64 x __asm__("x19"); __asm__("mov %0, #0" : "=r"(x)); }
// CHECK: it can jump to a label
void jump(void) { __asm__ goto("nop" : : : : out); out:; }
// The empty form too: the variable is a named register.
// CHECK: [[@LINE+1]]:{{[0-9]+}}: error: inline assembly can switch off
void bound_empty(void) { register u64 x __asm__("x19") = 0; __asm__("" : "+r"(x)); }
