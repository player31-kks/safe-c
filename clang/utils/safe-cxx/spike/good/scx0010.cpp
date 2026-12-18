// example: SCX0010
#include <mutex>
#include <optional>
#include <string>
struct L {
  std::string s = std::string(40, 'x');
  void lock() {}
  void unlock() { (void)s.size(); }
};
int main() {
  L m;
  std::optional<std::lock_guard<L>> g;
  g.emplace(m);
  return 0;
}
