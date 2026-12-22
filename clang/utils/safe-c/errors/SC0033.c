#include <string.h>
struct msg { int n; int data[__counted_by(n)]; };
void f(struct msg *m) { memset(m, 0, sizeof *m); }
