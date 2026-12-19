// expect: 'v.begin()' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'v.begin()' refers to [SCX0001]
#include <vector>
void f(std::vector<int> &v) { v.insert(v.end(), v.begin(), v.end()); }
