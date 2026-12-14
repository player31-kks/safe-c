// expect: a borrow field of a view class set from another field
// A view class whose second span field is set from the first: a write through
// one frees what the other iterates.
#include <cstdio>
#include <span>
#include <vector>
struct Node {
  std::vector<int> kids;
};
struct [[gsl::Pointer]] Two {
  std::span<Node> a;
  std::span<Node> b;
  explicit Two(std::span<Node> p) : a(p), b(a) {}
  int go() {
    for (int &k : a[0].kids) {
      b[0].kids.push_back(k);
    }
    return 0;
  }
};
int main() {
  std::vector<Node> v(1);
  v[0].kids = {1, 2};
  v[0].kids.shrink_to_fit();
  Two t(v);
  std::printf("%d\n", t.go());
}
