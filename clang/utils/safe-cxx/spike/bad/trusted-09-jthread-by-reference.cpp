// expect: 'Counter' has a raw pointer field and its own destructor but no move constructor, move assignment; the compiler's copy copies the pointer, and both destructors free it [SCX0015]
// An __unsafe class object is not handed to a thread by reference.
#include <functional>
#include <thread>
class __unsafe Counter {
 public:
  Counter() { Alloc(); }
  Counter(const Counter&) = delete;
  Counter& operator=(const Counter&) = delete;
  ~Counter() { Free(); }
  void Inc() { Bump(); }

 private:
  __unsafe void Alloc() { n_ = new int(0); }
  __unsafe void Free() { delete n_; }
  __unsafe void Bump() { ++*n_; }
  int* n_ = nullptr;
};
void work(Counter& c) {
  for (int i = 0; i < 100000; i++)
    c.Inc();
}
int main() {
  std::jthread t;
  {
    Counter c;
    t = std::jthread([&c] { work(c); });
  }
  return 0;
}
