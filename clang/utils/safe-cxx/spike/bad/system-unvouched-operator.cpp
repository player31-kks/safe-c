// expect: 'Evil' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
// An overloaded operator of an unvouched -isystem class reads out of bounds.
#include <unvouched.h>
int main() {
  unvouched::Evil e;
  return e[5];
}
