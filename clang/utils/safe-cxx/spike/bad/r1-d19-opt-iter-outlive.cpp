// expect: 'o' holds a borrow inside a class; the checker cannot follow a borrow kept inside a class [SCX0026]
#include <optional>
#include <vector>
int main() {
  std::optional<std::vector<int>::iterator> o;
  {
    std::vector<int> v{1};
    o = v.begin();
  }
  return **o;
}
