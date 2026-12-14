// expect: 'e' points into 'nodes', which a later call may move or free before 'e' is used
// Rust parity: both Safe C++ and Rust refuse this program.
#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>
struct [[gsl::Pointer]] Ref {
  explicit Ref(int &r [[clang::lifetimebound]]) : r_(r) {}
  int &get() const { return r_; }
private:
  int &r_;
};
struct [[gsl::Pointer]] SRef {
  explicit SRef(std::string &r [[clang::lifetimebound]]) : r_(r) {}
  std::string &get() const { return r_; }
private:
  std::string &r_;
};
int use(std::string_view s) { return (int)s.size(); }
struct Node { int val = 0; std::vector<int> edges; };
int f(std::vector<Node> &nodes, int a, int b) {
  Node &na = nodes[a];
  Node &nb = nodes[b];
  int &e = na.edges[0];
  nb.edges.push_back(1);
  return e;
}
