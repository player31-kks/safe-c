// expect: 'c' points into 'ps', which a later call may move or free before 'c' is used
// A write through an element of a span of spans grows the inner string c points into.
#include <span>
#include <string>
#include <vector>
int g(std::span<std::span<std::string>> ps) {
  const std::string &r = ps[0][0];
  const char &c = r[3];
  ps[0][0] += std::string(1000, 'z');
  return c;
}
int main() {
  std::vector<std::string> a(1, std::string(50, 'x'));
  std::vector<std::span<std::string>> ps;
  ps.push_back(std::span<std::string>(a));
  return g(ps);
}
