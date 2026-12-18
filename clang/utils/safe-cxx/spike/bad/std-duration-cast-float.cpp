// A floating-point count out of the integer range is undefined (issue #141).
// expect: 'duration_cast' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
#include <chrono>
std::chrono::seconds f(std::chrono::duration<double> d) {
  return std::chrono::duration_cast<std::chrono::seconds>(d);
}
