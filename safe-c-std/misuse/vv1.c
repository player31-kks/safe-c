/* A view used after add: the add may move the array it points into. */
#define VEC_NAME ints
#define VEC_TYPE int
#include "vec.h"
int main(void){ struct ints v={0}; if(!ints_resize(&v,8)||!v.p){ints_free(&v);return 1;} VEC_VIEW(a,v); for(int i=0;i<99;i++) ints_add(&v,i); int r=a[0]; ints_free(&v); return r; }
