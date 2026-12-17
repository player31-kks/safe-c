// expect: is later invalidated
// the guard borrows a mutex in a list passed by reference; clearing the list frees it before the guard's destructor
#include <cstdio>
#include <list>
#include <mutex>
void reset_all(std::list<std::mutex> &locks) {
  std::lock_guard<std::mutex> g(locks.front());
  locks.clear();
  std::printf("cleared\n");
}
int main() {
  std::list<std::mutex> locks;
  locks.emplace_back();
  reset_all(locks);
}
