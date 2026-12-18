// expect: 'v.begin()' overlaps another argument the call can write through; the write could change or free what 'v.begin()' refers to [SCX0001]
#include <algorithm>
#include <vector>
void f(std::vector<int> &v) { std::copy(v.begin(), v.end(), v.begin()); }
