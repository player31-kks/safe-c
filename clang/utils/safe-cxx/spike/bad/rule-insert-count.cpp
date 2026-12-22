// expect: insert with a count is not allowed
#include <cstddef>
#include <vector>
void grow(std::vector<int> &v, std::size_t n) { v.insert(v.begin(), n, 0); }
