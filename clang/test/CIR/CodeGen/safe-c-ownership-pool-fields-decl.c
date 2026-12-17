// '_In_pool' on a field that cannot point into its struct's pool.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
#define _In_pool [[clang::annotate_type("safec_in_pool")]]
typedef unsigned char u_char;
struct ok { u_char *_Nullable _In_pool p; struct ok *_Nullable _In_pool next; };
struct bad_union { union { u_char *_In_pool p; long n; } u; }; // expected-error {{an '_In_pool' field points to data in its struct's pool: not a function, a pointer or a member of a union}}
struct bad_ptr { u_char *_In_pool *_In_pool pp; }; // expected-error {{an '_In_pool' field points to data in its struct's pool: not a function, a pointer or a member of a union}}
