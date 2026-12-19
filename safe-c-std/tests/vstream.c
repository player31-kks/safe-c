// Build from the repo root: build.noindex/bin/clang -fsafe-c -isysroot $(xcrun --show-sdk-path) safe-c-std/tests/vstream.c -o /tmp/vstream
/* Variants of three sizes round-trip in order; a prefix payload reads back
   zero-filled; a local too small for an element is refused. */
#include <stdio.h>
#include "../vstream.h"
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
enum { TICK, MOVE, SAY };
struct move { int32_t id; int16_t dx, dy; };
struct say { int32_t id; uint8_t len; char b[15]; };
int main(void) {
  struct vstream s = {0};
  for (int i = 0; i < 1000; i++) {
    if (i % 3 == 0) {
      struct move m = {i, (int16_t)-i, 2};
      CHECK(vstream_add(&s, MOVE, &m, sizeof m));
    } else if (i % 3 == 1) {
      struct say y = {i, 3, "abc"};
      CHECK(vstream_add(&s, SAY, &y, offsetof(struct say, b) + y.len));
    } else {
      CHECK(vstream_add(&s, TICK, NULL, 0));
    }
  }
  CHECK(s.len == 334 * (2 + 8) + 333 * (2 + 8) + 333 * 2);
  unsigned char big[256] = {0};
  CHECK(!vstream_add(&s, TICK, big, sizeof big));
  struct vcursor c = {0};
  uint8_t tag = 0;
  int i = 0;
  while (vstream_next(&s, &c, &tag)) {
    if (i % 3 == 0) {
      struct move m;
      CHECK(tag == MOVE && vstream_get(&s, &c, &m, sizeof m) && m.id == i && m.dx == -i && m.dy == 2);
      uint8_t small[4];
      CHECK(!vstream_get(&s, &c, small, sizeof small));
    } else if (i % 3 == 1) {
      struct say y;
      memset(&y, 7, sizeof y);
      CHECK(tag == SAY && vstream_get(&s, &c, &y, sizeof y) && y.id == i && y.len == 3);
      CHECK(y.b[0] == 'a' && y.b[2] == 'c' && y.b[3] == 0 && y.b[14] == 0);
    } else {
      CHECK(tag == TICK);
    }
    i++;
  }
  CHECK(i == 1000);
  vstream_free(&s);
  return 0;
}
