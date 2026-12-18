// expect: 'static_pointer_cast' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
// An unchecked downcast: undefined behaviour when base is not a Derived.
// dynamic_pointer_cast is the checked one (#175).
#include <memory>

struct Base {
  virtual ~Base() = default;
};

struct Derived : Base {
  int value = 0;
};

std::shared_ptr<const Derived> unchecked_downcast(std::shared_ptr<const Base> base) {
  return std::static_pointer_cast<const Derived>(base);
}

int main() { return unchecked_downcast(std::make_shared<const Base>())->value; }
