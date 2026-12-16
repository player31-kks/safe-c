// expect: stack memory associated with local variable
// a function returns a unique_lock on a mutex that dies when the function returns
#include <cstdio>
#include <memory>
#include <mutex>
std::unique_lock<std::mutex> take() {
  auto m = std::make_unique<std::mutex>();
  return std::unique_lock<std::mutex>(*m);
}
int main() {
  std::unique_lock<std::mutex> lk = take();
  std::printf("locked %d\n", lk.owns_lock());
}
