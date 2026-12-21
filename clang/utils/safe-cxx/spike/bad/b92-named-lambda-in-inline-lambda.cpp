// expect: 'f' holds a borrow inside a class that doesn't declare lifetime parameters; the checker cannot tell how long that borrow lives [SCX0026]
#include <algorithm>
#include <vector>
int main() {
  std::vector<int> v{1, 2, 3};
  const auto f = [&v] { v.push_back(4); v.push_back(5); v.push_back(6); };
  int sum = 0;
  std::for_each(v.begin(), v.end(), [&](int a) { f(); sum += a; });
  return sum;
}
