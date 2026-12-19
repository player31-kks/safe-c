/* A view returned from the function that made it, outliving the vector. */
#define VEC_NAME ints
#define VEC_TYPE int
#include "vec.h"
static int *_Nullable first(void){ struct ints v={0}; if(!ints_resize(&v,8)||!v.p){ints_free(&v);return 0;} VEC_VIEW(a,v); int *p=&a[0]; ints_free(&v); return p; }
int main(void){ int *_Nullable p=first(); return p?*p:0; }
