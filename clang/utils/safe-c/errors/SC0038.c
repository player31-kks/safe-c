struct a { int *_Nullable p; };
struct b { long n; };
struct a *f(struct b *b) { return (struct a *)b; }
