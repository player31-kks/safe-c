// expect: is later invalidated
// the mutex is replaced while a lock refers to it; the lock's implicit destructor unlocks freed memory
#include <cstdio>
#include <memory>
#include <mutex>
int main() {
  auto m = std::make_unique<std::mutex>();
  std::unique_lock<std::mutex> lk(*m);
  m = std::make_unique<std::mutex>();
  std::printf("done\n");
}
