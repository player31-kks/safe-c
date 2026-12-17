// expect: local variable 'local' does not live long enough
#include <iterator>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>
#define LONG "a string long enough to live on the heap, not inline"
template <typename T> void keepIt(std::vector<std::string_view> &out, T &&sv) {
  out.push_back(sv);
}
int main() {
  std::vector<std::string_view> out;
  {
    std::string local = LONG;
    std::string_view sv = local;
    keepIt(out, sv);
  }
  return out[0][0];
}
