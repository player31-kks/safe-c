// expect: 'invoke' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
#include <functional>
#include <vector>
int f(std::vector<int> &v, const int &x) {
  v.clear();
  v.shrink_to_fit();
  return x;
}
int main() {
  std::vector<int> v{1, 2, 3};
  return std::invoke(f, std::ref(v), std::cref(v[0]));
}
