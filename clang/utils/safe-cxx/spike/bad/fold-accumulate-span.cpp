// expect: the result of std::accumulate holds a reference, view or iterator; the library assigns over the running value, which may point into a gone element [SCX0035]
// A fold over a span of strings that returns one of them by view.
#include <numeric>
#include <span>
#include <string>
#include <string_view>
#include <vector>
int main() {
  std::vector<std::string> v(2, std::string(40, 'x'));
  std::span<std::string> sp(v);
  std::string_view r = std::accumulate(
      sp.begin(), sp.end(), std::string_view(),
      [](std::string_view, const std::string &b [[clang::lifetimebound]]) {
        return std::string_view(b);
      });
  v.clear();
  v.shrink_to_fit();
  return r[0];
}
