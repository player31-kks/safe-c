// expect: 'f' holds a borrow inside a class; the checker cannot follow a borrow kept inside a class [SCX0026]
#include <algorithm>
#include <vector>
int main() {
  std::vector<int> v{1, 2, 3};
  const auto f = [&v] { v.push_back(4); v.push_back(5); v.push_back(6); };
  int sum = 0;
  std::for_each(v.begin(), v.end(), [&](int a) { f(); sum += a; });
  return sum;
}
