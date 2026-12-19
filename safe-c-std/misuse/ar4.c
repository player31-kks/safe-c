#include "arena.h"
struct node { int v; struct node *_Nullable _In_pool next; };
int main(void) { struct arena *_Owned _Nullable a = arena_new(64); struct arena *_Owned _Nullable b = arena_new(64); if (!a || !b) { if (a) arena_free(a); if (b) arena_free(b); return 0; }
  struct node *_Nullable x = ARENA_ALLOC(a, struct node); struct node *_Nullable y = ARENA_ALLOC(b, struct node);
  if (x && y) y->next = x; arena_free(a); int r = (y && y->next) ? y->next->v : 0; arena_free(b); return r; }
