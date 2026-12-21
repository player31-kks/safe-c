// expect: 'sv' is passed to be changed, and it holds a reference, view or iterator; the callee could re-point it at something that dies first [SCX0034]
#include <iterator>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>
#define LONG "a string long enough to live on the heap, not inline"
template <typename T> void ex(T &&sv) {
  std::string local = LONG;
  (void)std::exchange(sv, std::string_view(local));
}
int main() {
  std::string keep = LONG;
  std::string_view sv = keep;
  ex(sv);
  return sv[0];
}
