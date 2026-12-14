// expect: changing what a view class borrows
// The same, with the field assigned in the constructor body.
#include <span>
#include <vector>
struct Node {
  std::vector<int> kids;
};
struct [[gsl::Pointer]] Two {
  std::span<Node> a;
  std::span<Node> b;
  explicit Two(std::span<Node> p) : a(p) { b = a; }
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
