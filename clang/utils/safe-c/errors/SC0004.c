#include <stdlib.h>
void f(void) {
  int *_Owned _Nullable p = malloc(sizeof *p);
  if (p) *p = 1;
}
