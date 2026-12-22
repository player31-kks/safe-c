// expect: an execution policy is not allowed
// flags: -fexperimental-library
#include <algorithm>
#include <execution>
#include <vector>
void f(std::vector<int> &v) {
  std::for_each(std::execution::par, v.begin(), v.end(), [](int &x) { x = 1; });
}
