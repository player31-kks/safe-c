// expect: parameter 'sv' lets the function re-point the caller's reference, pointer, view or iterator; it could point it at something that dies first [SCX0022]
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
