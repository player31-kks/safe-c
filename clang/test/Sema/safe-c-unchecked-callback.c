// A function whose parameter is the address of an '_Unchecked' pointer is not
// interchangeable with one that takes the address of a checked pointer.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 -include safec.h -verify %s
typedef int next_t(char *_Unchecked *);
int each(next_t *next);
int same(char *_Unchecked *p);
int plain(char *_Nullable *_Unchecked p);
int ok(void) { return each(same); }
int bad(void) { return each(plain); } // expected-error {{parameter 1 of this function has different ownership or bounds annotations than in 'next_t *__single'}}
