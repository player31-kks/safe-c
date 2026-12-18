// expect: 'const_pointer_cast' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
// Drops const from an object other threads may read (#175).
#include <memory>

struct Derived {
  int value = 0;
};

std::shared_ptr<Derived> drop_const(std::shared_ptr<const Derived> d) {
  return std::const_pointer_cast<Derived>(d);
}

int main() {
  drop_const(std::make_shared<const Derived>())->value = 1;
  return 0;
}
