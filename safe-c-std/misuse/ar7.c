#include "arena.h"
struct node { int v; };
int main(void) { struct arena *_Owned _Nullable a = arena_new(64); if (!a) return 0; (void)arena_alloc(a, 8, 8);
  struct arena_chunk_ *_Nullable c = a->head_; if (c) c->used = 1000000; a->next_cap_ = 0;
  struct node *_Nullable n = ARENA_ALLOC(a, struct node); if (n) n->v = 3; int r = n ? n->v - 3 : 0; arena_free(a); return r; }
