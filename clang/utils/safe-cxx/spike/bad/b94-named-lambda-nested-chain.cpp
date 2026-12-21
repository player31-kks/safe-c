// expect: 'f' holds a borrow inside a class that doesn't declare lifetime parameters; the checker cannot tell how long that borrow lives [SCX0026]
#include <algorithm>
#include <vector>
int main() {
  std::vector<int> v{1, 2, 3};
  const auto f = [&v] { v.clear(); v.shrink_to_fit(); };
  int n = 0;
  std::for_each(v.begin(), v.end(), [&](int a) {
    std::vector<int> w{1};
    std::for_each(w.begin(), w.end(), [&](int) { f(); });
    n += a;
  });
  return n;
}
