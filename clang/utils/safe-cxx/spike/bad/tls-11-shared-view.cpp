// expect: 'v' holds a borrow inside a class that doesn't declare lifetime parameters; the checker cannot tell how long that borrow lives [SCX0026]
// A shared_ptr to a const view of the main thread's thread_local, read by another thread while main writes.
#include <memory>
#include <thread>
struct [[gsl::Pointer]] IntView {
  const int &r;
  int get() const { return r; }
};
thread_local int x = 0;
int main() {
  auto v = std::make_shared<const IntView>(IntView{x});
  std::jthread t([v] {
    int s = 0;
    for (int i = 0; i < 1000; ++i)
      s += v->get();
    (void)s;
  });
  for (int i = 0; i < 1000; ++i)
    x = x + 1;
  return 0;
}
