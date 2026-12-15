// expect: a std::function target that can change its own state when called through const
// re-entry through an implicit call: a local's destructor calls the std::function again
#include <functional>
#include <memory>
#include <vector>
#include <cstdio>
struct Node {
  std::function<void(const std::shared_ptr<const Node> &, int)> f;
};
class Again {
public:
  explicit Again(const std::shared_ptr<const Node> &n) { n_.push_back(n); }
  ~Again() {
    for (const std::shared_ptr<const Node> &n : n_)
      if (n) n->f(n, 1);
  }
private:
  std::vector<std::shared_ptr<const Node>> n_;
};
int main() {
  auto sp = std::make_shared<const Node>(Node{
      [v = std::vector<int>(4, 1)](const std::shared_ptr<const Node> &self, int d) mutable {
        if (d > 0) {
          v.assign(1000, 2);
          v.shrink_to_fit();
          return;
        }
        int &r = v[0];
        { Again a(self); }
        r = 5;
        std::printf("%d\n", r);
      }});
  sp->f(sp, 0);
}
