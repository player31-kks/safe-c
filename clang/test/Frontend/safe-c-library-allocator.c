// A types file can say which function frees a library allocator's memory when
// the header already marks it with a plain 'malloc', and blocks are freed only
// by the function their own allocator names.
// REQUIRES: system-darwin
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang -fsafe-c -I %t/types -isystem %t/sys -fsyntax-only -Xclang -verify %t/a.c

//--- sys/sec.h
typedef __SIZE_TYPE__ size_t;
void *sec_malloc(const size_t size) __attribute__((malloc));
void sec_free(void *ptr);
struct box { int n; };
struct box *box_new(void);
void box_free(struct box *b);

//--- types/sec.h
#include_next <sec.h>
#pragma clang safe_c types
void sec_free(void *_Owned _Nullable ptr);
void *_Owned _Nullable sec_malloc(const size_t size)
    __attribute__((malloc(sec_free, 1), alloc_size(1)));
void box_free(struct box *_Owned _Nullable b);
struct box *_Owned _Nullable box_new(void) __attribute__((malloc(box_free, 1)));

//--- a.c
#include <sec.h>
#include <stdlib.h>
int ok(void) {
  unsigned char *_Owned _Nullable p = sec_malloc(8);
  if (!p) return 1;
  p[7] = 1;
  int r = p[7];
  sec_free(p);
  return r;
}
void ok_array(void) {
  int *_Owned _Nullable p = sec_malloc(4 * sizeof(int));
  if (p) p[3] = 1;
  sec_free(p);
}
int leaks(void) {
  unsigned char *_Owned _Nullable p = sec_malloc(8);
  return p ? 1 : 0; // expected-error {{'p' still owns memory when the function returns}}
}
void twice(void) {
  unsigned char *_Owned _Nullable p = sec_malloc(8);
  sec_free(p); // expected-note {{here}}
  sec_free(p); // expected-error {{'p' is passed to 'sec_free' after it was passed to 'sec_free'}}
}
void wrong_free(void) {
  unsigned char *_Owned _Nullable p = sec_malloc(8);
  free(p); // expected-error {{this was made by 'sec_malloc', so 'sec_free' must free it, not 'free'}}
}
void wrong_realloc(void) {
  void *_Owned _Nullable p = sec_malloc(8);
  void *_Owned _Nullable q = realloc(p, 16); // expected-error {{this was made by 'sec_malloc', so 'sec_free' must free it, not 'realloc'}}
  free(q);
}
void malloc_to_library(void) {
  char *_Owned _Nullable p = malloc(8);
  sec_free(p); // expected-error {{this was made by 'malloc', so 'free' must free it, not 'sec_free'}}
}
void malloc_to_library_struct(void) {
  struct box *_Owned _Nullable p = malloc(sizeof *p);
  box_free(p); // expected-error {{this was made by 'malloc', so 'free' must free it, not 'box_free'}}
}
void other_library(void) {
  struct box *_Owned _Nullable p = box_new();
  sec_free(p); // expected-error {{this was made by 'box_new', so 'box_free' must free it, not 'sec_free'}}
}
// The program may allocate a library's struct itself.
void malloc_struct(void) {
  struct box *_Owned _Nullable p = malloc(sizeof *p);
  if (p) p->n = 1;
  free(p);
}
