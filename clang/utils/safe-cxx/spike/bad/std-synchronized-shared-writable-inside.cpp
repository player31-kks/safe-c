// expect: this argument is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
// A const unique_ptr<int> still gives int&: two readers of this synchronized
// could both write *p under the shared lock, so it may not be shared.
#include <safe/synchronized.hpp>
#include <memory>
#include <thread>
int main() {
  auto g = std::make_shared<const safe::synchronized<std::unique_ptr<int>>>(
      std::make_unique<int>(0));
  std::jthread t([g] {
    auto r = g->read();
    *r.get() += 1;
  });
  auto r = g->read();
  *r.get() += 1;
  return 0;
}
