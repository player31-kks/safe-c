// expect: detaching a thread is not allowed
#include <thread>
void f() {
  std::jthread t([] {});
  t.detach();
}
