void fill(int *_Owned _Nullable *out);
struct box { int *_Owned _Nullable p; };
void f(struct box *b) { fill(&b->p); }
