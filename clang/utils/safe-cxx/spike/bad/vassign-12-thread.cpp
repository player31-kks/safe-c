// expect: '[a]() mutable { a = 'x'; }' is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
#include <algorithm>
#include <cstddef>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <thread>
class [[gsl::Pointer]] App {
  std::string &s_;

public:
  App(std::string &s) : s_(s) {}
  App operator=(char c) {
    s_.push_back(c);
    return *this;
  }
};
int main() {
  std::string s = "abc";
  App a(s);
  std::jthread t([a]() mutable { a = 'x'; });
  s += "def";
  return 0;
}
