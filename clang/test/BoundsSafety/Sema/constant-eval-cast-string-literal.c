// RUN: %clang_cc1 -fsyntax-only -fbounds-safety -verify %s

// A string literal cast to another pointee type is still a constant when the
// literal has room for what the target pointer claims.

#include <ptrcheck.h>
#include <stdint.h>

typedef struct { unsigned long len; unsigned char *data; } str_t;
static str_t names[] = {{3, (unsigned char *)"mp4"}, {0, 0}};

static unsigned char *p = (unsigned char *)"mp4";
static unsigned char *end = (unsigned char *)"mp4" + 3;
static uint32_t *word = (uint32_t *)"abc";
static unsigned char *__counted_by(4) c4 = (unsigned char *)"mp4";
static unsigned char *__sized_by(4) s4 = (unsigned char *)"mp4";
static uint16_t *__counted_by(2) h2 = (uint16_t *)"mp4";

// expected-error@+1{{initializer element is not a compile-time constant}}
static uint64_t *too_small = (uint64_t *)"ab";
// expected-error@+1{{initializer element is not a compile-time constant}}
static unsigned char *past = (unsigned char *)"mp4" + 4;
// expected-error@+1{{initializer element is not a compile-time constant}}
static unsigned char *__counted_by(5) c5 = (unsigned char *)"mp4";
// expected-error@+1{{initializer element is not a compile-time constant}}
static unsigned char *__sized_by(5) s5 = (unsigned char *)"mp4";
// expected-error@+1{{initializer element is not a compile-time constant}}
static uint16_t *__counted_by(3) h3 = (uint16_t *)"mp4";
