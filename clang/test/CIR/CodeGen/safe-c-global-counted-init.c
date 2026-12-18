// A global initialized with a '__counted_by' pointer to an array (nginx's
// 'ngx_str_t' in its command tables) is a constant: the '__single' cast of the
// array has no side effect. ClangIR emitted no initializer for it, which
// stopped the ownership check of the whole file.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -triple arm64-apple-macosx13 -fbounds-safety -fclangir -emit-cir %t/plain.c -o - | FileCheck %s
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull \
// RUN:   -triple arm64-apple-macosx13 -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -I %t -verify %t/main.c

//--- plain.c
typedef struct { unsigned long len; unsigned char *__attribute__((counted_by(len))) data; } str_t;
static unsigned char name[] = "mp4";
str_t s = { sizeof(name) - 1, name };
struct cmd { str_t name; int (*set)(void); unsigned long offset; };
int set(void);
struct cmd cmds[] = { { { sizeof(name) - 1, name }, set, 8 }, { { 0, 0 }, 0, 0 } };
// CHECK: cir.global external @s = #cir.const_record<{#cir.int<3> : !u64i, #cir.global_view<@name> : !cir.ptr<!u8i>}>
// CHECK: cir.global external @cmds = #cir.const_array<[#cir.const_record<{#cir.const_record<{#cir.int<3> : !u64i, #cir.global_view<@name> : !cir.ptr<!u8i>}>

//--- tables.h
#pragma clang safe_c legacy
typedef struct { unsigned long len; unsigned char *__attribute__((counted_by(len))) data; } str_t;
static unsigned char name[] = "mp4";
str_t names[] = { { sizeof(name) - 1, name } };

//--- main.c
// expected-no-diagnostics
#include "tables.h"
unsigned long first_len(void);
