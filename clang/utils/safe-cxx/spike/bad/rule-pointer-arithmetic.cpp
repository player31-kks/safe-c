// expect: pointer arithmetic is not allowed
int second(const int *p) { return *(p + 1); }
