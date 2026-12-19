/* A view of a vector that may have no array. */
#define VEC_NAME ints
#define VEC_TYPE int
#include "vec.h"
int main(void){ struct ints v={0}; VEC_VIEW(a,v); int r=a_n?a[0]:0; ints_free(&v); return r; }
