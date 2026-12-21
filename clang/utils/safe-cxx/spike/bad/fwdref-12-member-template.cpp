// expect: temporary object does not live long enough [-Werror,-Wlifetime-safety-use-after-scope]
#include <iterator>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>
#define LONG "a string long enough to live on the heap, not inline"
struct Rebinder {
  template <typename T> void operator()(T &&sv) const {
    std::string local = LONG;
    sv = local;
  }
};
int main() {
  std::string keep = LONG;
  std::string_view sv = keep;
  Rebinder{}(sv);
  return sv[0];
}

