// A struct a system header declares but never defines (glibc, musl and
// Emscripten declare FILE as 'struct _IO_FILE') holds only the library's
// pointers: passing one to fwrite is not copying owners as bytes (before, every
// fwrite to stdout on Linux was an error). A struct of the program's own with no
// definition here is not trusted this way: another file may define it with
// owners.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -isystem %t/sys -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple x86_64-unknown-linux-gnu \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %t/a.c

//--- sys/stdio.h
typedef unsigned long size_t;
typedef struct _IO_FILE FILE;
extern FILE *stdout;
size_t fwrite(const void *p, size_t n, size_t m, FILE *f);

//--- a.c
#include <stdio.h>

int write_hi(void) {
  return fwrite("hi", 1, 2, stdout) == 2;
}

struct mine;
int write_mine(struct mine *m) {
  // Off Apple fwrite's buffer has a size (safec-libc.apinotes): an incomplete
  // struct has none to check it against, so Sema refuses the call first.
  return fwrite(m, 1, 8, stdout) == 8; // expected-error {{with pointee of size 0}}
}
// expected-note@* {{above stopped the ownership check}}
