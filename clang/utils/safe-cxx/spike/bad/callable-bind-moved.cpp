// expect: 'sv' points into 'b', which a later call may move or free
// the view points into the bound argument, which moves away with b
#include <cstdio>
#include <functional>
#include <string>
#include <string_view>
int main() {
  auto b = std::bind([](const std::string &s) -> std::string_view { return s; },
                     std::string(100, 'x'));
  std::string_view sv = b();
  { auto dead = std::move(b); }
  std::printf("%c\n", sv[50]);
}
