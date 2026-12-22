// expect: std::inserter is not allowed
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
  std::vector<int> v(3, 1), w(3, 2), x(50, 3);
  std::ranges::transform(x, std::inserter(v, w.begin()),
                         [](int a) { return a; });
  return v.size();
}
