/* vstream.h: variants of different sizes packed one after another in one
   byte array, each taking only its tag and its own bytes (a log, a message
   stream, bytecode).

     struct vstream s = {0};
     struct move m = {id, dx, dy};
     if (!vstream_add(&s, MOVE, &m, sizeof m)) ...          no memory
     vstream_add(&s, SAY, &say, offsetof(struct say, b) + say.len);   a prefix
     vstream_add(&s, TICK, NULL, 0);                         a tag alone
     struct vcursor c = {0};
     uint8_t tag;
     while (vstream_next(&s, &c, &tag))
       switch (tag) {
       case MOVE: { struct move m; vstream_get(&s, &c, &m, sizeof m); ... }
       ...
       }
     vstream_free(&s);

   A payload is copied in and copied out, never pointed into, so the stream
   can grow while a cursor walks it. vstream_get fills its local with the
   stored bytes and zeroes the rest; a payload is at most 255 bytes. Payloads
   are plain data: the checker refuses passing a struct that holds pointers
   as the void pointer, since bytes copied into one could forge a pointer. */
#ifndef SAFEC_VSTREAM_H
#define SAFEC_VSTREAM_H
#include "safec.h"
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#if defined(__clang__)
#pragma clang assume_nonnull begin
#endif

/* Each element is: tag byte, size byte, size payload bytes. */
struct vstream {
  size_t cap;
  unsigned char *_Owned _Nullable __counted_by(cap) p;
  size_t len;
};
/* at: the element vstream_next last returned; next: the one after it. */
struct vcursor {
  size_t at, next;
};

static inline int vstream_reserve(struct vstream *s, size_t bytes) {
  if (bytes == 0 || (s->p && bytes <= s->cap))
    return 1;
  if (bytes < s->len || bytes > SIZE_MAX / 4)
    return 0;
  unsigned char *_Owned _Nullable bigger = calloc(bytes, 1);
  if (!bigger)
    return 0;
  if (s->p && s->len <= s->cap)
    memcpy(bigger, s->p, s->len);
  free(_Take(s->p));
  _Set(s->p, s->cap, bigger, bytes);
  return 1;
}

static inline int vstream_add(struct vstream *s, uint8_t tag,
                              const void *_Nullable __sized_by(n) payload, size_t n) {
  if (n > 255 || s->len > SIZE_MAX / 4)
    return 0;
  if ((!s->p || s->len > s->cap || s->cap - s->len < n + 2) &&
      !vstream_reserve(s, s->len * 2 + n + 64))
    return 0;
  if (!s->p || s->len > s->cap || s->cap - s->len < n + 2)
    return 0;
  s->p[s->len] = tag;
  s->p[s->len + 1] = (unsigned char)n;
  if (n && payload)
    memcpy(&s->p[s->len + 2], payload, n);
  s->len += n + 2;
  return 1;
}

/* Moves c to the next element and gives its tag; 0 at the end. */
static inline int vstream_next(const struct vstream *s, struct vcursor *c, uint8_t *tag) {
  size_t at = c->next;
  if (!s->p || s->len > s->cap || at >= s->len || s->len - at < 2)
    return 0;
  size_t n = s->p[at + 1];
  if (s->len - at - 2 < n)
    return 0;
  *tag = s->p[at];
  c->at = at;
  c->next = at + 2 + n;
  return 1;
}

/* Copies the payload of c's element into out (n bytes): the stored bytes,
   then zeroes. 0 if there is no element or its bytes do not fit in n. */
static inline int vstream_get(const struct vstream *s, const struct vcursor *c,
                            void *__sized_by(n) out, size_t n) {
  size_t at = c->at;
  if (!s->p || s->len > s->cap || at >= s->len || s->len - at < 2)
    return 0;
  size_t k = s->p[at + 1];
  if (k > n || s->len - at - 2 < k)
    return 0;
  if (k == n) {
    memcpy(out, &s->p[at + 2], n);
  } else if (s->len - at - 2 >= n && n <= 255) {
    /* A shorter payload with n bytes after it in the stream: fixed-size
       copies (inline once n is a constant) beat a call sized by k. */
    unsigned char t[255];
    memcpy(t, &s->p[at + 2], n);
    for (size_t i = k; i < n; i++)
      t[i] = 0;
    memcpy(out, t, n);
  } else {
    memset(out, 0, n);
    memcpy(out, &s->p[at + 2], k);
  }
  return 1;
}

static inline void vstream_free(struct vstream *_Empties s) {
  free(_Take(s->p));
  s->len = 0;
}

#if defined(__clang__)
#pragma clang assume_nonnull end
#endif
#endif
