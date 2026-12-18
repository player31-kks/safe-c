// A types file restates a library's 'typedef struct { ... } name;' by
// restating the typedef: the anonymous struct has no tag, so the typedef name
// is what pairs the two. The same field rules as a tagged struct apply, and
// anything else is still a typedef redefinition.
// REQUIRES: system-darwin
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang -fsafe-c -std=c99 -isystem %t/sys -I %t/types -fsyntax-only -Xclang -verify %t/a.c
// RUN: %clang -fsafe-c -std=c23 -isystem %t/sys -I %t/types -fsyntax-only -Xclang -verify %t/a.c
// RUN: %clang -fsafe-c -std=c99 -isystem %t/sys -I %t/types -fsyntax-only -Xclang -verify %t/count.c
// RUN: %clang -fsafe-c -std=c99 -isystem %t/sys -I %t/types -S -emit-llvm -o - %t/a.c | FileCheck %s
// RUN: %clang -fsafe-c -std=c99 -isystem %t/sys -I %t/wrong -fsyntax-only -Xclang -verify %t/wrong.c
// RUN: %clang -fsafe-c -std=c99 -isystem %t/sys -fsyntax-only -Xclang -verify %t/outside.c
// RUN: %clang -fsafe-c -std=c99 -isystem %t/sys -fsyntax-only -Xclang -verify %t/bare.c

//--- sys/str.h
#include <stddef.h>
typedef unsigned char u_char;
typedef struct { size_t len; u_char *data; } str_t;
size_t str_len(str_t *s);
typedef struct { size_t len; u_char *data; } extra_t;
typedef struct { size_t len; u_char *data; } field_t;
typedef struct { size_t len; u_char *data; } target_t;
typedef struct named { size_t len; u_char *data; } named_t;

//--- types/str.h
#include_next <str.h>
#pragma clang safe_c types
typedef struct _View { size_t len; u_char *__counted_by(len) data; } str_t;
size_t str_len(str_t *s);

//--- a.c
// expected-no-diagnostics
#include <str.h>
u_char get(str_t *s, size_t i) { return s->data[i]; }
size_t use(void) {
  u_char buf[8] = {0};
  str_t s;
  s.len = sizeof buf;
  s.data = buf;
  return str_len(&s) + get(&s, 3);
}
// The index is checked against 's->len' at run time.
// CHECK-LABEL: define {{.*}} @get(
// CHECK: icmp ult ptr %arrayidx, %wide_ptr.ub
// CHECK: ret i8

//--- count.c
// (Its own file: the ownership checks run only on a file with no other
// errors.)
#include <str.h>
void only_len(str_t *s) {
  s->len = 100; // expected-error {{assignment to 's->len' requires corresponding assignment to}}
}
// expected-note@* {{above stopped the ownership check}}

//--- wrong/str.h
#include_next <str.h>
#pragma clang safe_c types
// One field more than the library has.
typedef struct { size_t len; u_char *__counted_by(len) data; int flags; } extra_t; // expected-error {{typedef redefinition with different types}}
// 'len' is a size_t in the library.
typedef struct { int len; u_char *__counted_by(len) data; } field_t; // expected-error {{typedef redefinition with different types}}
// The library's typedef names a struct, not a pointer to one.
typedef struct { size_t len; u_char *__counted_by(len) data; } *target_t; // expected-error {{typedef redefinition with different types}}
// The library's struct has a tag; an anonymous struct does not restate it.
typedef struct { size_t len; u_char *__counted_by(len) data; } named_t; // expected-error {{typedef redefinition with different types}}
// expected-note@*:* 4 {{previous definition is here}}

//--- wrong.c
#include <str.h>
// expected-note@* {{above stopped the ownership check}}

//--- outside.c
// Only a types file is believed.
#include <str.h>
typedef struct { size_t len; u_char *__counted_by(len) data; } str_t; // expected-error {{this restatement of 'str_t'}}
// expected-note@* {{above stopped the ownership check}}

//--- bare.c
// Without a types file, the library's struct says nothing of 'data'.
#include <str.h>
u_char get(str_t *s, size_t i) { return s->data[i]; } // expected-error {{array subscript on single pointer}} expected-note {{if 's->data' points to an array}}
// expected-note@* {{above stopped the ownership check}}
