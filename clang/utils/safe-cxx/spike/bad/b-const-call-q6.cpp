// expect: a std::function target that can change its own state when called through const
// const method calls a std::function field; the target iterates its captured vector and
// re-enters through the const object, which grows the vector under the loop
#include <functional>
#include <string>
#include <vector>
#include <cstdio>
class Bus {
public:
  explicit Bus(std::function<void(const Bus &, int)> f) : f_(std::move(f)) {}
  void fire(int d) const { f_(*this, d); }
private:
  std::function<void(const Bus &, int)> f_;
};
int main() {
  Bus bus([names = std::vector<std::string>(2, std::string(40, 'n'))](const Bus &b, int d) mutable {
    if (d > 0) {
      for (int i = 0; i < 100; ++i) names.push_back(std::string(40, 'x'));
      return;
    }
    for (const std::string &n : names) {
      b.fire(1);
      std::printf("%c\n", n[0]);
    }
  });
  bus.fire(0);
}
