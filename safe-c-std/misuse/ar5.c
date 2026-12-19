#include "arena.h"
struct node { int v; struct node *_Nullable _In_pool next; };
struct tree { struct arena *_Owned _Nullable a; struct node *_Nullable _In_pool_of(a) root; };
int main(void) { struct tree t = {arena_new(64), NULL}; if (!t.a) return 0; t.root = ARENA_ALLOC(t.a, struct node); struct arena *_Owned _Nullable a = _Take(t.a); if (a) arena_free(a); return t.root ? t.root->v : 0; }
