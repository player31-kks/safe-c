struct box { int *_Static __counted_by(4) p; };
int drop(struct box *_Owned b);
int f(struct box *_Owned b) { return *(b->p + drop(b)); }
