// expect: a range whose begin() and end() may come from different containers
#include <algorithm>
#include <cstdio>
#include <numeric>
#include <vector>
struct W {
  std::vector<int> a = std::vector<int>(8, 1);
  std::vector<int> b = std::vector<int>(8, 2);
  auto begin() const { return a.begin(); }
  auto end() const { return b.end(); }
};
struct M {
  std::vector<int> a = std::vector<int>(8, 1);
  std::vector<int> b = std::vector<int>(8, 2);
  auto begin() { return a.begin(); }
  auto end() { return b.end(); }
};

int main() {
  M m;
  std::ranges::sort(m);
  std::printf("%d\n", m.a[0]);
}
