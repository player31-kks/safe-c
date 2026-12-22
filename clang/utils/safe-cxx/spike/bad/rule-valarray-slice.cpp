// expect: a valarray slice, mask or index array is not allowed
#include <valarray>
void clear(std::valarray<int> &v) { v[std::slice(0, 2, 1)] = 0; }
