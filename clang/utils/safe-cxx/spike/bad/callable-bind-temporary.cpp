// expect: temporary object does not live long enough
// the view points into the bound argument of a temporary std::bind result
#include <cstdio>
#include <functional>
#include <string>
#include <string_view>
int main() {
  std::string_view sv = std::bind([](const std::string &s) -> std::string_view { return s; },
                                  std::string(100, 'x'))();
  std::printf("%c\n", sv[50]);
}
