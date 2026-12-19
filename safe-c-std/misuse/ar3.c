#include "arena.h"
struct node { int v; };
struct holder { struct node *_Nullable n; };
static void fill(struct holder *h) { struct arena *_Owned _Nullable a = arena_new(64); if (!a) return; h->n = ARENA_ALLOC(a, struct node); arena_free(a); }
int main(void) { struct holder h = {0}; fill(&h); return h.n ? h.n->v : 0; }
