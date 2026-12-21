// expect: 'f' holds a borrow inside a class that doesn't declare lifetime parameters; the checker cannot tell how long that borrow lives [SCX0026]
#include <algorithm>
#include <vector>
int main() {
  std::vector<int> v{1, 2, 3};
  std::vector<int> w{7};
  const auto f = [&w] { for (int i = 0; i < 100; ++i) w.push_back(i); };
  int &r = w[0];
  std::for_each(v.begin(), v.end(), [&](int) { f(); });
  r = 3;
  return 0;
}
