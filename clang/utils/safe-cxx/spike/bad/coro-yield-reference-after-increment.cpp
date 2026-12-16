// expect: 'r' points into 'it'
// *it refers to a frame local that ++it destroys when the body resumes past
// its block.
#include <safe/generator.hpp>
#include <string>
safe::generator<std::string> lines() {
  {
    std::string s(40, 'a');
    co_yield s;
  }
  co_yield std::string("end");
}
int main() {
  auto g = lines();
  auto it = g.begin();
  const std::string &r = *it;
  ++it;
  return r[0] == 'a' ? 0 : 1;
}
