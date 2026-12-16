// expect: is later invalidated
// a class keeps a lock_guard field; its implicit destructor unlocks a mutex that was freed
#include <cstdio>
#include <memory>
#include <mutex>
struct Session {
  std::lock_guard<std::mutex> g;
  int id = 0;
  Session(std::mutex &m, int id) : g(m), id(id) {}
};
int main() {
  auto m = std::make_unique<std::mutex>();
  Session s(*m, 1);
  m.reset();
  std::printf("session %d\n", s.id);
}
