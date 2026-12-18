// expect: the result of std::accumulate holds a reference, view or iterator; the library assigns over the running value, which may point into a gone element [SCX0035]
// The operation returns a view of what it captures; the result outlives it.
#include <numeric>
#include <string>
#include <string_view>
#include <vector>
int main() {
  std::vector<int> v{1, 2};
  std::string_view r;
  {
    const std::string s(40, 'x');
    r = std::accumulate(
        v.begin(), v.end(), std::string_view(),
        [&s](std::string_view, int) { return std::string_view(s); });
  }
  return r[0];
}
