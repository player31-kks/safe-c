// expect: is later invalidated
// the guard borrows a mutex owned through a reference parameter; replacing it frees the mutex before the guard's destructor
#include <cstdio>
#include <memory>
#include <mutex>
void rotate(std::unique_ptr<std::mutex> &m) {
  std::lock_guard<std::mutex> g(*m);
  m = std::make_unique<std::mutex>();
  std::printf("rotated\n");
}
int main() {
  auto m = std::make_unique<std::mutex>();
  rotate(m);
}
