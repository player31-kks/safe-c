#include <stdio.h>
#include <stdlib.h>
void f(void) {
  FILE *_Owned _Nullable in = fopen("a.txt", "r");
  if (in) free(in);
}
