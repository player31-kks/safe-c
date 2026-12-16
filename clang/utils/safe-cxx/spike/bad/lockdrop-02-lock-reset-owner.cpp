// expect: is later invalidated
// the mutex's owner is reset while a lock still refers to it; the lock's implicit destructor unlocks freed memory
#include <cstdio>
#include <memory>
#include <mutex>
int main() {
  auto m = std::make_unique<std::mutex>();
  std::unique_lock<std::mutex> lk(*m);
  m.reset();
  std::printf("done\n");
}
