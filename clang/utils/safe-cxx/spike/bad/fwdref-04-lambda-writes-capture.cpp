// expect: 'f' holds a borrow inside a class that doesn't declare lifetime parameters; the checker cannot tell how long that borrow lives [SCX0026]
#include <iterator>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>
#define LONG "a string long enough to live on the heap, not inline"
template <typename T> void viaLambda(T &&sv) {
  std::string local = LONG;
  auto f = [&] { sv = local; };
  f();
}
int main() {
  std::string keep = LONG;
  std::string_view sv = keep;
  viaLambda(sv);
  return sv[0];
}
