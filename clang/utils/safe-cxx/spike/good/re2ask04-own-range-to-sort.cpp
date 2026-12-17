// std::ranges::sort over an owner container of our own that forwards begin()
// and end() to one member is accepted. RE2 needed a sort member.
#include <algorithm>
#include <vector>
class Set {
  std::vector<int> v_;

public:
  std::vector<int>::iterator begin() [[clang::lifetimebound]] {
    return v_.begin();
  }
  std::vector<int>::iterator end() [[clang::lifetimebound]] { return v_.end(); }
};
void f(Set &s) { std::ranges::sort(s); }
