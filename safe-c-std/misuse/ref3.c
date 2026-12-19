/* A stack local stored in the array. */
#include "arena.h"
struct item { int v; };
ARENA_REFS(marks, struct item);
int main(void){ struct arena *_Owned _Nullable a=arena_new(64); if(!a) return 1; struct item x={1}; struct marks *_Nullable m=marks_add(a,NULL,&x); int r=m?1:0; arena_free(a); return r; }
