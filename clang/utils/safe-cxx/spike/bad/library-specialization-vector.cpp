// expect: a specialization of a library class template
// A std::vector specialization of our own whose begin() and end() return two members'.
#include <vector>
#include <algorithm>
struct My {};
template <> struct std::vector<My> {
  std::vector<int> a, b;
  auto begin() { return a.begin(); }
  auto end() { return b.end(); }
};
int main() {
  std::vector<My> v;
  v.a = {3, 2, 1};
  v.b = {1};
  std::fill(v.begin(), v.end(), 7);
}
