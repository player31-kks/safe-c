// expect: 'o' holds a borrow inside a class that doesn't declare lifetime parameters; the checker cannot tell how long that borrow lives [SCX0026]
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
