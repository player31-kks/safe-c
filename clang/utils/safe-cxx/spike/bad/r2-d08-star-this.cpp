// expect: this call may change or free memory that a borrow still in use points into; the borrow would dangle after it [SCX0004]
#include <vector>
struct S;
void helper(S &s);
struct S {
  std::vector<int> v{1, 2, 3};
  int f() {
    int &r = v[0];
    helper(*this);
    return r;
  }
};
void helper(S &s) {
  s.v.clear();
  s.v.shrink_to_fit();
}
int main() {
  S s;
  return s.f();
}
