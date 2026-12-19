#include "arena.h"
struct node { int v; struct node *_Nullable _In_pool next; };
int main(void) { struct arena *_Owned _Nullable a = arena_new(64); if (!a) return 0; struct node *_Nullable n = ARENA_ALLOC(a, struct node); arena_reset(a); struct node *_Nullable m = ARENA_ALLOC(a, struct node); if (m) m->v = 5; int r = n ? n->v : 0; arena_free(a); return r; }
