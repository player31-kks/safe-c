// expect: 't' holds a borrow inside a class; the checker cannot follow a borrow kept inside a class [SCX0026]
#include <tuple>
#include <vector>
int main() {
  std::vector<int> v{1};
  auto t = std::tie(v[0]);
  v.resize(1000);
  return std::get<0>(t);
}
