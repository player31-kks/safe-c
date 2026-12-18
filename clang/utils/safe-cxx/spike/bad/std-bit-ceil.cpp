// bit_ceil is undefined when the result does not fit (issue #140).
// expect: 'bit_ceil' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
#include <bit>
unsigned f(unsigned u) { return std::bit_ceil(u); }
