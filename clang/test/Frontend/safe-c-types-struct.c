// A types file restates a library's struct, field for field, to say what its
// pointers hold. The library's own fields take the annotations, in any C
// version (the second definition is allowed only for a struct from a system
// header). A struct that differs in more than annotations is an error.
// REQUIRES: system-darwin
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang -fsafe-c -std=c99 -isystem %t/sys -I %t/types -fsyntax-only -ferror-limit=0 -Xclang -verify %t/a.c
// RUN: %clang -fsafe-c -std=c23 -isystem %t/sys -I %t/types -fsyntax-only -ferror-limit=0 -Xclang -verify %t/a.c
// RUN: %clang -fsafe-c -std=c99 -isystem %t/sys -I %t/types -fsyntax-only -Xclang -verify %t/count.c
// RUN: %clang -fsafe-c -std=c99 -isystem %t/sys -I %t/wrong -fsyntax-only -Xclang -verify %t/wrong.c
// RUN: %clang -fsafe-c -std=c99 -isystem %t/sys -fsyntax-only -Xclang -verify %t/bare.c

//--- sys/stream.h
struct stream { const unsigned char *next_in; unsigned avail_in; unsigned char *next_out; unsigned avail_out; };
int pump(struct stream *s);

//--- types/stream.h
#include_next <stream.h>
#pragma clang safe_c types
struct _View stream {
  const unsigned char *_Nullable __counted_by(avail_in) next_in;
  unsigned avail_in;
  unsigned char *_Nullable __counted_by(avail_out) next_out;
  unsigned avail_out;
};
int pump(struct stream *s);

//--- a.c
#include <stream.h>
int ok(const unsigned char *__counted_by(n) in, unsigned n) {
  unsigned char out[16];
  struct stream s = {0};
  s.next_in = in;
  s.avail_in = n;
  s.next_out = out;
  s.avail_out = sizeof out;
  int r = pump(&s);
  return r + (s.avail_out < sizeof out ? out[0] : 0);
}
int past_end(struct stream *s) {
  return s->avail_out; // a number: fine
}
void outlives(struct stream *s) {
  struct stream t = {0};
  {
    unsigned char buf[4];
    t.next_out = buf; // expected-error {{'t.next_out' outlives 'buf'}}
    t.avail_out = 4;
  }
  pump(&t);
}

//--- count.c
// (Its own file: the ownership checks in a.c run only on a file with no other
// errors.)
#include <stream.h>
void only_count(struct stream *s) {
  s->avail_in = 100; // expected-error {{assignment to 's->avail_in' requires corresponding assignment to}}
}
// expected-note@* {{above stopped the ownership check}}

//--- wrong/stream.h
#include_next <stream.h>
#pragma clang safe_c types
// 'avail_in' is not an int in the library.
struct stream { const unsigned char *__counted_by(avail_in) next_in; long avail_in; unsigned char *next_out; unsigned avail_out; }; // expected-error {{type 'struct stream' has incompatible definitions}}
// expected-note@*:* {{field 'avail_in' has type 'unsigned int' here}}
// expected-note@-2 {{field 'avail_in' has type 'long' here}}

//--- wrong.c
#include <stream.h>
// expected-note@* {{above stopped the ownership check}}

//--- bare.c
// Without a types file, the library's struct says nothing of its pointers.
#include <stream.h>
int f(struct stream *s) { return s->next_in[1]; } // expected-error {{array subscript on single pointer}} expected-note {{if 's->next_in' points to an array}}
// expected-note@* {{above stopped the ownership check}}
