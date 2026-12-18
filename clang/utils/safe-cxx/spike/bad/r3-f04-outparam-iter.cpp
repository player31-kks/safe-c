// expect: parameter 'it' lets the function re-point the caller's reference, pointer, view or iterator; it could point it at something that dies first [SCX0022]
#include <vector>
void f(std::vector<int> &v, std::vector<int>::iterator &it) { it = v.begin(); }
int main() {
  std::vector<int> v(10), w(10);
  auto it = w.begin();
  f(v, it);
  v.resize(1000);
  return *it;
}
