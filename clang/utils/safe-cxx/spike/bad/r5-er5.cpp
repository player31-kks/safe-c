// expect: this argument overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what this argument refers to [SCX0001]
#include <string>
#include <string_view>
#include <vector>
int main() {
  std::vector<std::string> vs{std::string(100, 'a'), std::string(100, 'b'),
                              std::string(100, 'c')};
  std::string_view s0(vs[0]);
  std::string_view sv = s0.substr(0);
  int n = 0;
  std::erase_if(vs, [sv, &n](const std::string &s) {
    n += sv[50];
    return s[0] == 'a';
  });
  return n & 1;
}
