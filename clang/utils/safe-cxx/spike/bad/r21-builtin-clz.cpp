// expect: '__builtin_clz' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
// r21: a builtin is declared where it is first called, so it was never checked against the library list;
// __builtin_clz(0) is undefined.
int f(unsigned x) { return __builtin_clz(x); }
int main() { return f(0) == 7; }
