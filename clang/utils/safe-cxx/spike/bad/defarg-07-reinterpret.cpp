// expect: 'reinterpret_cast<const long*>(kT)[idx()]' indexes a C array or raw pointer; nothing checks that the index is in bounds [SCX0036]
// Default argument reinterprets a 2-int table as longs and reads past it.
static constexpr int kT[2] = {1, 2};
int idx() { return 3; }
long f(long c = reinterpret_cast<const long*>(kT)[idx()]) { return c; }
int main() { return f() == 77; }
