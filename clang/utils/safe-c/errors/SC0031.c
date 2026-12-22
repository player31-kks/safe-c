#include <stddef.h>
__bounds_proven static int at(const int *__counted_by(n) a, size_t n, size_t i) { return a[i]; }
int f(void) { int a[3] = {1, 2, 3}; return at(a, 3, 5); }
