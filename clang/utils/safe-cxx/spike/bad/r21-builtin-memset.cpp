// expect: '__builtin_memset' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
// r21: builtins skipped the library list; __builtin_memset writes past the array.
int main() { char a[4]{}; __builtin_memset(a, 1, 100); return a[0]; }
