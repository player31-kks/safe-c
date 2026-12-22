#include <stdlib.h>
void f(void) {
  int *_Owned _Nullable a[2] = {[0 ... 1] = malloc(sizeof(int))};
  free(a[0]);
}
