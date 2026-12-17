// RUN: %clang_cc1 -fsyntax-only -fbounds-safety -verify %s

// A static initializer of a __counted_by or __sized_by field from a string
// literal cast to another pointee type is a constant when the count, taken
// from the sibling count field's initializer, fits the literal.

#include <ptrcheck.h>

typedef unsigned char u_char;
typedef unsigned long size_t;

typedef struct { size_t len; u_char *__counted_by(len) data; } S;
typedef struct { u_char *__counted_by(len) data; size_t len; } SAfter;
typedef struct { size_t len; u_char *__sized_by(len) data; } SB;
typedef struct { size_t len; int *__counted_by(len) data; } SI;
typedef struct { size_t len; u_char *__counted_by_or_null(len) data; } SN;

static S ok1 = { 3, (u_char *)"mp4" };
static S ok2 = { 4, (u_char *)"mp4" };
static S ok3[] = { { 3, (u_char *)"mp4" }, { 0, 0 } };
static S ok4 = { 3, (u_char *)"mp4" + 1 };
static SAfter ok5 = { (u_char *)"mp4", 3 };
static SAfter ok6 = { .len = 4, .data = (u_char *)"mp4" };
static SB ok7 = { 4, (u_char *)"mp4" };
static SI ok8 = { 2, (int *)"abcdefg" };
static SN ok9 = { 3, (u_char *)"mp4" };

static S bad1 = { 5, (u_char *)"mp4" }; // expected-error{{initializer element is not a compile-time constant}}
static S bad2 = { 4, (u_char *)"mp4" + 1 }; // expected-error{{initializer element is not a compile-time constant}}
static SAfter bad3 = { (u_char *)"mp4", 5 }; // expected-error{{initializer element is not a compile-time constant}}
static SB bad4 = { 5, (u_char *)"mp4" }; // expected-error{{initializer element is not a compile-time constant}}
static SI bad5 = { 3, (int *)"abcdefg" }; // expected-error{{initializer element is not a compile-time constant}}

size_t n = 3;
static S bad6 = { n, (u_char *)"mp4" }; // expected-error{{initializer element is not a compile-time constant}}

static S bad7 = { 3, __unsafe_forge_single(u_char *, "mp4") }; // expected-error{{initializing 'bad7.data' of type 'u_char *__single __counted_by(len)' (aka 'unsigned char *__single') and count value of 3 with 'u_char *__single' (aka 'unsigned char *__single') always fails}}
static S bad8 = { 3, __unsafe_forge_bidi_indexable(u_char *, "mp4", 2) }; // expected-error{{initializer element is not a compile-time constant}}
