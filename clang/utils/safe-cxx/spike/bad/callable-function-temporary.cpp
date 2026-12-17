// expect: temporary object does not live long enough
// the view points into the std::function temporary's captured string
#include <cstdio>
#include <functional>
#include <string>
#include <string_view>
int main() {
  std::string_view sv = std::function<std::string_view()>(
      [s = std::string(100, 'x')]() -> std::string_view { return s; })();
  std::printf("%c\n", sv[50]);
}
