// An HTTP/2 send path whose flow-control window can wrap (CVE-2026-123007):
// once the window wraps, 'last' can run past the buffer. In a
// __bounds_proven function the read is refused until the function checks
// 'last' against the buffer size, and that check is what stops the
// out-of-bounds read even with the wrapped window.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -triple aarch64-linux-gnu -isystem %S/Inputs -verify %s
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -triple aarch64-linux-gnu -isystem %S/Inputs -verify -DGUARD %s

typedef __SIZE_TYPE__ size_t;

typedef struct _View {
  unsigned char *__counted_by(size) start;
  size_t size;
  size_t pos, last;
} buf_t;

__bounds_proven size_t send_chain(const buf_t *in, size_t frame_size) {
  buf_t shadow = {in->start, in->size, in->pos, in->last};
  if (frame_size && frame_size < shadow.last - shadow.pos)
    shadow.last = shadow.pos + frame_size;
#ifdef GUARD
  if (shadow.last > shadow.size)
    return 0;
#endif
  size_t sum = 0;
  for (size_t p = shadow.pos; p < shadow.last; p++)
#ifndef GUARD
    sum += shadow.start[p]; // expected-error {{Safe C cannot prove 'p < shadow.size' for 'shadow.start[p]'}} expected-note {{check it first}}
#else
    sum += shadow.start[p];
#endif
  return sum;
}

#ifdef GUARD
// expected-no-diagnostics
#endif
