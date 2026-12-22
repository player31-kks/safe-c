#include <stdlib.h>
struct s { int *_Nullable p; };
void f(int n) {
  if (n < 1) return;
  struct s a[n];
  a[0].p = 0;
}
