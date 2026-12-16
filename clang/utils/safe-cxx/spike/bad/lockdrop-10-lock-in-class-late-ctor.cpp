// expect: is later invalidated
// as u32, but the constructor is defined after main, so main sees only its declaration
#include <cstdio>
#include <memory>
#include <mutex>
struct Session {
  std::lock_guard<std::mutex> g;
  int id = 0;
  Session(std::mutex &m, int id);
};
int main() {
  auto m = std::make_unique<std::mutex>();
  Session s(*m, 1);
  m.reset();
  std::printf("session %d\n", s.id);
}
Session::Session(std::mutex &m, int id) : g(m), id(id) {}
