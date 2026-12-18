// expect: 's' is a mutable global or static; any function could change it while a caller holds a borrow into it [SCX0024]
// A function-local thread_local string reassigned by a recursive call under a view.
#include <string>
#include <string_view>
int f(int depth) {
  thread_local std::string s = "short";
  std::string_view sv = s;
  if (depth == 0) {
    s = std::string(100, 'x');
    return 0;
  }
  f(depth - 1);
  return sv[0];
}
int main() { return f(1); }
