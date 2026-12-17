// expect: does not live long enough
// a < b written for operator<=> is (a <=> b) < 0; the rewritten form's borrow was dropped.
#include <string>
#include <string_view>
struct A { std::string s; };
std::string_view operator<=>(const A &x, const A &) { return x.s; }
std::string_view operator<(std::string_view v, int) { return v; }
int main() {
  std::string_view r;
  {
    A a{"hello world, a string long enough for the heap"}, b{"x"};
    r = a < b;
  }
  return r[0];
}
