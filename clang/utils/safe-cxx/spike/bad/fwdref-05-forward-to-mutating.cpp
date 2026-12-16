// expect: local variable 'local' does not live long enough
#include <iterator>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>
#define LONG "a string long enough to live on the heap, not inline"
template <typename T> void rebind(T &&sv) {
  std::string local = LONG;
  sv = local;
}
template <typename T> void outer(T &&sv) { rebind(sv); }
int main() {
  std::string keep = LONG;
  std::string_view sv = keep;
  outer(sv);
  return sv[0];
}
