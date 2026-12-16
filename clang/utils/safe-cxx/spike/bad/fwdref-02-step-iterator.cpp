// expect: a parameter that is a non-const reference to a reference, pointer, view or iterator
#include <iterator>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>
#define LONG "a string long enough to live on the heap, not inline"
template <typename It> void step(It &&it) { ++it; }
int main() {
  std::vector<int> v{1};
  auto it = v.begin();
  step(it);
  return *it;
}
