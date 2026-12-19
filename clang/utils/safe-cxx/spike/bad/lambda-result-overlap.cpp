// expect: 'f()' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'f()' refers to [SCX0001]
// A lambda result passed with its target to a function that changes the target.
#include <vector>
static int app(std::vector<int> &v, const int &x) { v.assign(1000, 1); return x; }
int main() { std::vector<int> v(4, 7); auto f = [&]() -> const int & { return v[0]; }; return app(v, f()); }
