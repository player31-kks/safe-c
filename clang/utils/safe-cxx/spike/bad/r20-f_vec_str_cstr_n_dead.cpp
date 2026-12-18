// expect: 's.c_str()' is forwarded to a constructor as a pointer, string literal or iterator; the checker cannot see what the new object keeps of it [SCX0032]
#include <algorithm>
#include <array>
#include <bitset>
#include <cstdio>
#include <deque>
#include <functional>
#include <iterator>
#include <list>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <queue>
#include <ranges>
#include <set>
#include <span>
#include <stack>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>
int main() {
  std::vector<std::string> v;
  std::string s(3, 'a');
  v.emplace_back(s.c_str(), 1000);
  return v[0].size();
}
