// expect: is later invalidated
// a helper replaces the mutex while a guard refers to it; the guard's implicit destructor unlocks freed memory
#include <cstdio>
#include <memory>
#include <mutex>
void drop(std::unique_ptr<std::mutex> &p) { p = std::make_unique<std::mutex>(); }
int main() {
  auto m = std::make_unique<std::mutex>();
  std::lock_guard<std::mutex> g(*m);
  drop(m);
  std::printf("done\n");
}
