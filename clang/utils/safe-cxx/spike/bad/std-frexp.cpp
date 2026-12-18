// frexp writes through a raw int* (issue #140).
// expect: 'frexp' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
#include <cmath>
double f(double x) {
  int e = 0;
  return std::frexp(x, &e) + e;
}
