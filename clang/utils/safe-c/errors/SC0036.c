struct value { int kind; union _Tagged_by(kind) { int n _When(0); float f _When(1); }; };
int f(struct value *v) { return v->n; }
