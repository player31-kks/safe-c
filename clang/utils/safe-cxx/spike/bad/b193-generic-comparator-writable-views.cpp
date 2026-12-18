// expect: std::sort may call the callable with the same element as both arguments, and the callable takes writable views; two writable views of one element are not allowed [SCX0031]
#include <algorithm>
#include <span>
#include <vector>
struct Node { std::vector<Node> children; int value = 0; };
int main() {
  std::vector<Node> a(2), b(2);
  std::vector<std::span<Node>> r;
  r.push_back(std::span<Node>(a));
  r.push_back(std::span<Node>(b));
  std::sort(r.begin(), r.end(), [](auto x, auto y) {
    x[0].children.clear();
    return y[0].value < 0;
  });
}
