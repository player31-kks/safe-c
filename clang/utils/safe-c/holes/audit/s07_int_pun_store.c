#include "safec.h"
#include <stddef.h>
#include <stdio.h>
struct s { size_t len; };
__bounds_proven char f(struct s *v, const char *__counted_by(10) buf) {
  if (v->len >= 10)
    return 0;
  int *ip = (int *)&v->len;
  ip[1] = 1;
  return buf[v->len];
}
int main(void) {
  struct s v = {3};
  char buf[10] = "abcdefghi";
  printf("%d\n", f(&v, buf));
  return 0;
}
