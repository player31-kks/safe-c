// expect: a parameter that is a non-const reference to a reference, pointer, view or iterator
#include <iterator>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>
#define LONG "a string long enough to live on the heap, not inline"
template <typename T> __unsafe void sneaky(T &&sv) {
  std::string local = LONG;
  sv = local;
}
template <typename T> void outer(T &&sv) { sneaky(sv); }
int main() {
  std::string keep = LONG;
  std::string_view sv = keep;
  outer(sv);
  return sv[0];
}
