// Safe C gives an unannotated system-header global, field or return value
// __single so the program can use it. Inline functions in the same header were
// then checked against that __single, and their table lookups were errors.
// Code in a system header sees the types it declared, as under plain
// -fbounds-safety; the program's own uses, and a non-system header's code,
// are still checked.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -isystem %t/sys -fsyntax-only -fsafe-c -fbounds-safety -triple x86_64-unknown-linux-gnu \
// RUN: -mllvm -safe-c-redeclared=false -verify %t/a.c
// RUN: %clang_cc1 -I %t/sys -fsyntax-only -fsafe-c -fbounds-safety -triple x86_64-unknown-linux-gnu \
// RUN: -mllvm -safe-c-redeclared=false -verify=user %t/a.c

//--- sys/crc.h
extern unsigned *const table; // user-note {{pointer 'table' declared here}}
struct ring { unsigned *slots; };
unsigned *next_slot(void);
static inline unsigned lookup(unsigned c) { return table[c & 0xf]; } // user-error {{array subscript on single pointer 'table'}} user-note {{unannotated pointer}}
static inline unsigned *step(unsigned c) { return table + c; } // user-error {{pointer arithmetic on single pointer 'table'}}
static inline unsigned slot(struct ring *r, int i) { return r->slots[i]; } // user-error {{array subscript on single pointer 'r->slots'}} user-note {{unannotated pointer}}
static inline unsigned after(void) { return next_slot()[1]; } // user-error {{array subscript on single pointer}} user-note {{unannotated pointer}}

//--- a.c
#include <crc.h>
unsigned use(struct ring *r) {
  // expected-error@+2 {{array subscript on single pointer 'r->slots'}} expected-note@+2 {{unannotated pointer}}
  // user-error@+1 {{array subscript on single pointer 'r->slots'}} user-note@+1 {{unannotated pointer}}
  unsigned n = r->slots[1];
  // expected-error@+2 {{array subscript on single pointer 'table'}} expected-note@+2 {{unannotated pointer}}
  // user-error@+1 {{array subscript on single pointer 'table'}} user-note@+1 {{unannotated pointer}}
  n += table[1];
  return n + lookup(1) + *step(1) + slot(r, 1) + after();
}
