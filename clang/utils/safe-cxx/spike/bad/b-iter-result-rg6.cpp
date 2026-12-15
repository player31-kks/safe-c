// expect: an iterator result of a library algorithm over a range whose iterator is a raw pointer
// initializer_list: more algorithms whose result may be end(), dereferenced directly
#include <algorithm>
#include <initializer_list>
#include <string>
#include <cstdio>
int sum(std::initializer_list<int> il, int k) {
  switch (k) {
  case 1: return *std::ranges::find_if(il, [](int x) { return x > 100; });
  case 2: return *std::ranges::lower_bound(il, 100);
  case 3: return *std::ranges::upper_bound(il, 100);
  case 4: return *std::ranges::adjacent_find(il);
  case 6: return *std::ranges::partition_point(il, [](int x) { return x < 100; });
  default: return *std::ranges::is_sorted_until(il);
  }
}
int main(int argc, char **) { std::printf("%d\n", sum({1, 2, 3}, argc)); }
