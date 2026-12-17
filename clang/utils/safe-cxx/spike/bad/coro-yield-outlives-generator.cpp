// expect: does not live long enough
// The view refers to a string in the frame, which goes with the generator at
// the end of the block.
#include <safe/generator.hpp>
#include <string>
#include <string_view>
safe::generator<std::string> words() {
  std::string w(40, 'w');
  co_yield w;
}
int main() {
  std::string_view sv;
  {
    auto g = words();
    auto it = g.begin();
    sv = *it;
  }
  return sv[0] == 'w' ? 0 : 1;
}
