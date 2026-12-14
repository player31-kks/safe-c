// A container of writable views into memory-owning elements is allowed: each
// view is checked as it enters, so the elements never overlap and a callee
// may write through one while it reads another.
// run:
#include <algorithm>
#include <array>
#include <cstdio>
#include <span>
#include <string>
#include <vector>

struct Node {
  std::vector<Node> children;
  int value = 42;
};
using Views = std::vector<std::span<Node>>;

int visit1(Views views) {
  views[0][0].children.reserve(views[0][0].children.capacity() + 1);
  return views[1][0].value;
}
void visit2(std::vector<std::span<std::string>> views) {}

// A callee may add a view of its own to a container it was given.
int extend(Views views, std::span<Node> more) {
  views.push_back(more);
  return (int)views.size();
}

int main() {
  std::vector<Node> a(1), b(1);
  Views views;
  views.push_back(std::span<Node>(a));
  views.push_back(std::span<Node>(b));
  int r = visit1(views);

  std::vector<Node> c(1);
  r += extend(views, std::span<Node>(c));

  // A copy holds the same, disjoint, views.
  Views copy = views;
  r += visit1(copy);

  std::vector<Node> d(1), e(1);
  Views more;
  more.emplace_back(d);
  more.emplace_back(e);
  bool sorted = std::ranges::is_sorted(
      more, [](std::span<const Node> x, std::span<const Node> y) {
        return x[0].value < y[0].value;
      });

  std::vector<Node> f(1), g(1);
  std::array<std::span<Node>, 2> arr{std::span<Node>(f), std::span<Node>(g)};
  std::ranges::sort(arr, [](std::span<const Node> x, std::span<const Node> y) {
    return x.size() < y.size();
  });

  std::vector<std::string> s1(1), s2(1);
  std::vector<std::span<std::string>> strs;
  strs.push_back(std::span<std::string>(s1));
  strs.push_back(std::span<std::string>(s2));
  visit2(strs);

  // clear() empties the container, so a view may enter again.
  views.clear();
  views.push_back(std::span<Node>(a));
  std::printf("%d %d\n", r, (int)sorted);
}
