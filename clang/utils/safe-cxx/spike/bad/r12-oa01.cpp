// expect: this range's two iterators may come from different containers; a loop from one to the other could run off the end [SCX0003]
#include <algorithm>
#include <deque>
#include <list>
#include <set>
#include <string>
#include <unordered_set>
#include <vector>
int main() {
  std::string s = "hello";
  std::string t(40, 0x61);
  std::string u(40, 0x62);
  std::vector<int> v{1, 2};
  std::vector<int> w(40, 3);
  std::vector<int> x(40, 4);
  s.replace(s.begin(), s.end(), t.begin(), u.end());
  return s.size();
}
