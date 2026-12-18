// expect: 'f' holds a borrow inside a class; the checker cannot follow a borrow kept inside a class [SCX0026]
#include <vector>
void each([[clang::noescape]] const auto &g, const std::vector<int> &v) {
  for (int e : v) g(e);
}
int main() {
  std::vector<int> v{1, 2, 3};
  const auto f = [&v] { v.clear(); v.shrink_to_fit(); };
  int n = 0;
  each([&](int a) { f(); n += a; }, v);
  return n;
}
