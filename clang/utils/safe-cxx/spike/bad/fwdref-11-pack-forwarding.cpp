// expect: local variable 'local' does not live long enough [-Werror,-Wlifetime-safety-use-after-scope]
#include <iterator>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>
#define LONG "a string long enough to live on the heap, not inline"
template <typename... T> void rebindAll(T &&...sv) {
  std::string local = LONG;
  ((sv = local), ...);
}
int main() {
  std::string keep = LONG;
  std::string_view sv = keep;
  rebindAll(sv);
  return sv[0];
}
