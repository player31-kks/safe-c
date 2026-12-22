// The parser reads the token after a function's '}' before the function is
// analyzed. At the end of a header that restored the includer's pointer
// attributes, so the last function got the includer's rules.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -fsyntax-only -fbounds-safety -isystem %t/sys -verify %t/main.c

//--- sys/relaxed.h
struct buf { char *__attribute__((counted_by(size))) data; int size; };
static inline void relaxed(struct buf *b, int n) { b->size = n; }
//--- sys/adopted.h
#pragma clang abi_ptr_attr set(single)
struct abuf { char *__attribute__((counted_by(size))) data; int size; };
static inline void first(struct abuf *b, int n) { b->size = n; } // expected-error {{assignment to 'b->size' requires corresponding assignment}}
static inline void last(struct abuf *b, int n) { b->size = n; } // expected-error {{assignment to 'b->size' requires corresponding assignment}}
//--- sys/outer.h
#include <adopted.h>
int outer(void);
//--- main.c
#include <relaxed.h>
#include <outer.h>
