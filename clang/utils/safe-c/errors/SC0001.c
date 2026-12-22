#include <stdlib.h>
int main(void) {
  int *_Owned _Nullable p = malloc(sizeof *p);
  if (!p) return 1;
  *p = 1;
  free(p);
  return *p;
}
