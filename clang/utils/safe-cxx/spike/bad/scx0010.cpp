// expect: this variable's destructor may read a borrow of a variable declared after it; on every exit the later variable is destroyed first [SCX0010]
// example: SCX0010
#include <mutex>
#include <optional>
#include <string>
struct L {
  std::string s = std::string(40, 'x');
  void lock() {}
  void unlock() { (void)s.size(); }
};
// The guard is destroyed after m, and unlocks m as it goes.
int main() {
  std::optional<std::lock_guard<L>> g;
  L m;
  g.emplace(m);
  return 0;
}
