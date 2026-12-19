/* Changing the capacity to index past it. */
#include "arena.h"
struct item { int v; };
ARENA_REFS(marks, struct item);
int main(void){ struct arena *_Owned _Nullable a=arena_new(64); if(!a) return 1; struct item *_Nullable it=ARENA_ALLOC(a,struct item); struct marks *_Nullable m=it?marks_add(a,NULL,it):NULL; if(m) m->cap=100; arena_free(a); return 0; }
