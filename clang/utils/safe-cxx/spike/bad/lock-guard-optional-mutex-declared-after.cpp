// expect: this variable's destructor may read a borrow of a variable declared after it; on every exit the later variable is destroyed first [SCX0010]
// A guard holds its mutex: destroying it after the mutex unlocks freed memory.
#include <mutex>
#include <optional>
#include <string>
struct L {
  std::string s = std::string(40, 'x');
  void lock() {}
  void unlock() {
    volatile char c = s[0];
    (void)c;
  }
};
int main() {
  std::optional<std::lock_guard<L>> g;
  L m;
  g.emplace(m);
  return 0;
}
