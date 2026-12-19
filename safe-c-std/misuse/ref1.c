/* A pointer array used after the arena was reset. */
#include "arena.h"
struct item { int v; };
ARENA_REFS(marks, struct item);
int main(void){ struct arena *_Owned _Nullable a=arena_new(64); if(!a) return 1; struct item *_Nullable it=ARENA_ALLOC(a,struct item); struct marks *_Nullable m=it?marks_add(a,NULL,it):NULL; arena_reset(a); int r=m&&m->len?1:0; arena_free(a); return r; }
