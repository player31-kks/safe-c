// expect: is later invalidated
// the mutex lives in a list node; clearing the list frees it while a guard still refers to it
#include <cstdio>
#include <list>
#include <mutex>
int main() {
  std::list<std::mutex> locks;
  locks.emplace_back();
  std::lock_guard<std::mutex> g(locks.front());
  locks.clear();
  std::printf("done\n");
}
