// expect: a std::function target that can change its own state when called through const
// shared_ptr<const T> where T holds a std::function: "const" shared object mutates through a callback
#include <functional>
#include <memory>
#include <vector>
#include <cstdio>
struct Node {
  std::function<int(const std::function<void()> &, int)> f;
};
int main() {
  auto sp = std::make_shared<const Node>(Node{
      [v = std::vector<int>(4, 1)](const std::function<void()> &cb, int depth) mutable -> int {
        if (depth > 0) {
          v.assign(1000, 2);
          v.shrink_to_fit();
          return 0;
        }
        int &r = v[0];
        cb();
        r = 5;
        return r;
      }});
  std::function<void()> again = [sp]() { sp->f([] {}, 1); };
  std::printf("%d\n", sp->f(again, 0));
}
