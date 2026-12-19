/* A view used after free. */
#define VEC_NAME ints
#define VEC_TYPE int
#include "vec.h"
int main(void){ struct ints v={0}; if(!ints_resize(&v,8)||!v.p){ints_free(&v);return 1;} VEC_VIEW(a,v); ints_free(&v); return a[0]; }
