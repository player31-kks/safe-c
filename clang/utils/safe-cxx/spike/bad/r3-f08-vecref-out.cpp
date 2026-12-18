// expect: parameter 'out' lets the function re-point the caller's reference, pointer, view or iterator; it could point it at something that dies first [SCX0022]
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
