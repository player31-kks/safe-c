// expect: 'reinterpret_pointer_cast' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
// Reads a Base as an int (#175).
#include <memory>

struct Base {
  virtual ~Base() = default;
};

std::shared_ptr<const int> type_pun(std::shared_ptr<const Base> base) {
  return std::reinterpret_pointer_cast<const int>(base);
}

int main() { return *type_pun(std::make_shared<const Base>()); }
