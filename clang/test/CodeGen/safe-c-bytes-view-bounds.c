// Bytes seen as a struct any bytes are a value of are bounds checked where the
// cast is made: a 4-byte struct from the last 3 bytes of a buffer traps, from
// the last 4 it runs (safe-c-ownership-bytes-view.c has the ownership side).
// RUN: %clang -fsafe-c -mllvm -safe-c-ownership=true -O2 %s -o %t
// RUN: %t 4
// RUN: not --crash %t 3
#include <stdlib.h>
#include <string.h>

typedef struct { unsigned char v[4]; } u32_t;

static unsigned get(u32_t *p) { return p->v[0] + p->v[3]; }

int main(int argc, char **argv) {
  if (argc < 2)
    return 1;
  unsigned char *_Owned _Nullable buf = malloc(4);
  if (!buf)
    return 1;
  memset(buf, 1, 4);
  size_t n = (size_t)strtol(argv[1], NULL, 10);
  if (n > 4)
    n = 4;
  unsigned char *p = buf + 4 - n;
  unsigned r = get((u32_t *)p);
  free(buf);
  return (int)r - 2;
}
