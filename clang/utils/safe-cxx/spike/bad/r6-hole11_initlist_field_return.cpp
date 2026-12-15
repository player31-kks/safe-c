// expect: stack memory associated with temporary object is returned
#include <initializer_list>
struct S {
  std::initializer_list<int> il;
};
S mk() { return S{{1, 2, 3}}; }
int main() {
  S s = mk();
  int t = 0;
  for (int x : s.il)
    t += x;
  return t - 6;
}
