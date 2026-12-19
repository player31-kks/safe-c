#include "arena.h"
struct node { int v; struct node *_Nullable _In_pool next; };
static void push(struct arena *a, struct node *_In_pool_of(a) list, int v) { struct node *_Nullable n = ARENA_ALLOC(a, struct node); if (!n) return; n->v = v; n->next = list->next; list->next = n; }
int main(void) { struct arena *_Owned _Nullable a = arena_new(16); if (!a) return 1; int s = 0;
  for (int round = 0; round < 2; round++) { struct node *_Nullable list = ARENA_ALLOC(a, struct node); if (!list) break; for (int i = 1; i <= 100; i++) push(a, list, i);
    for (struct node *_Nullable p = list->next; p; p = p->next) s += p->v; arena_reset(a); }
  arena_free(a); return s == 10100 ? 0 : 1; }
