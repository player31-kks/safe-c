/* Indexing a view at its count, one past the end. */
#define VEC_NAME ints
#define VEC_TYPE int
#include "vec.h"
int main(void){ struct ints v={0}; if(!ints_resize(&v,8)||!v.p){ints_free(&v);return 1;} VEC_VIEW(a,v); int r=0; for(size_t i=0;i<=a_n;i++) r+=a[i]; ints_free(&v); return r; }
