// expect: 'std::string_view(s)' is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
// example: SCX0033
#include <string>
#include <string_view>
#include <thread>
// The thread gets a view of s, which main may destroy first.
int main() {
  std::string s = "abc";
  std::jthread t([](std::string_view v) { (void)v.size(); }, std::string_view(s));
  return 0;
}
