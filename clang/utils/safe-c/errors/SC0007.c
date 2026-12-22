#include <stdlib.h>
struct box { int *_Owned _Nullable p; };
void f(struct box *a, struct box *b) { *a = *b; }
