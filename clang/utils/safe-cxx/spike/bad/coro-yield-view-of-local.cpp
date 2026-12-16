// expect: co_yield of a reference, pointer, view or iterator
// The view points at a frame local that ++it destroys; the consumer copied
// the view out before.
#include <safe/generator.hpp>
#include <string>
#include <string_view>
safe::generator<std::string_view> views() {
  {
    std::string s(40, 'x');
    co_yield std::string_view(s);
  }
  co_yield std::string_view("end");
}
int main() {
  auto g = views();
  auto it = g.begin();
  std::string_view sv = *it;
  ++it;
  return sv[0] == 'x' ? 0 : 1;
}
