// expect: 'x' is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
// Two string_views into one string: views are not given to threads.
#include <safe/join.hpp>
#include <string>
#include <string_view>
int main() {
  std::string s = "ab";
  std::string_view x = s, y = s;
  safe::join([](std::string_view &) {}, x, [](std::string_view &) {}, y);
}
