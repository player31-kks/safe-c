#include <stdlib.h>
struct list { int *_Owned _Nullable p; };
void move(struct list *a, struct list *b) { free(_Take(a->p)); a->p = _Take(b->p); }
void f(struct list *l) { move(l, l); }
