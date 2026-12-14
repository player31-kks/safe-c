// expect: a default member initializer on a borrow field of a view class
// The same, with a default member initializer.
#include <span>
#include <vector>
struct Node {
  std::vector<int> kids;
};
struct [[gsl::Pointer]] Two {
  std::span<Node> a;
  std::span<Node> b = a;
  explicit Two(std::span<Node> p) : a(p) {}
  int go() {
    for (int &k : a[0].kids) {
      b[0].kids.push_back(k);
    }
    return 0;
  }
};
int main() {
  std::vector<Node> v(1);
  Two t(v);
  return t.go();
}
