// expect: is later invalidated
// a helper frees the mutex while a lock refers to it; the lock's implicit destructor unlocks freed memory
#include <cstdio>
#include <memory>
#include <mutex>
void drop(std::unique_ptr<std::mutex> &p) { p.reset(); }
int main() {
  auto m = std::make_unique<std::mutex>();
  std::lock_guard<std::mutex> g(*m);
  drop(m);
  std::printf("done\n");
}
