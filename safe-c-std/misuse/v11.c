#define VEC_NAME ints
#define VEC_TYPE int
#include "vec.h"
int main(void){ struct ints v={0}; ints_add(&v,1); int *_Nullable p=ints_at(&v,0); ints_reserve(&v,1000); int r = p?*p:0; ints_free(&v); return r; }
