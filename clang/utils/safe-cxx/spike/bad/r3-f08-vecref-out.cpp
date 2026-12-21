// expect: this re-points the caller's view, reference or iterator at a borrow of something the signature does not name; callers would not keep it alive [SCX0013]
#include <span>
#include <vector>
void f(std::span<const int> &out, const std::vector<int> &v) { out = v; }
int main() {
  std::vector<int> a(100, 1);
  std::span<const int> s;
  f(s, a);
  a.clear();
  a.shrink_to_fit();
  return s[0];
}
