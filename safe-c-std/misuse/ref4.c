/* Reading past the array's capacity. */
#include "arena.h"
struct item { int v; };
ARENA_REFS(marks, struct item);
int main(void){ struct arena *_Owned _Nullable a=arena_new(1); if(!a) return 1; struct item *_Nullable it=ARENA_ALLOC(a,struct item); struct marks *_Nullable m=it?marks_add(a,NULL,it):NULL; int r=0; if(m){ const struct item *_Nullable q=m->v[m->cap+1].p; r=q?q->v:0; } arena_free(a); return r; }
