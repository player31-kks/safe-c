// expect: 'Evil' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
// A member function of a class in an -isystem header that nobody vouched for
// reads out of bounds.
#include <unvouched.h>
int main() {
  unvouched::Evil e;
  return e.get(5);
}
