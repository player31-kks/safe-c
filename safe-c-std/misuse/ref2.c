/* A block of another arena stored in the array. */
#include "arena.h"
struct item { int v; };
ARENA_REFS(marks, struct item);
int main(void){ struct arena *_Owned _Nullable a=arena_new(64), *_Owned _Nullable b=arena_new(64); int r=0; if(a&&b){ struct item *_Nullable it=ARENA_ALLOC(b,struct item); if(it){ struct marks *_Nullable m=marks_add(a,NULL,it); r=m?1:0; } } if(a) arena_free(a); if(b) arena_free(b); return r; }
