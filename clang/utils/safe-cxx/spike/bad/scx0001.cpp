// expect: 'v.begin()' overlaps another argument the call can write through; the write could change or free what 'v.begin()' refers to [SCX0001]
// example: SCX0001
#include <vector>
// Inserting a vector into itself: the insert may reallocate while it reads.
void twice(std::vector<int> &v) { v.insert(v.end(), v.begin(), v.end()); }
