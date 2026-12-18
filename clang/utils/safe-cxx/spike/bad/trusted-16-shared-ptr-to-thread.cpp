// expect: 'Cache' has a raw pointer field and its own destructor but no move constructor, move assignment; the compiler's copy copies the pointer, and both destructors free it [SCX0015]
// A std::shared_ptr<const T> of an __unsafe class is not shared with a
// thread: its const methods are not known to be safe to run at once.
#include <memory>
#include <thread>
class __unsafe Cache {
 public:
  Cache() { Alloc(); }
  Cache(const Cache&) = delete;
  Cache& operator=(const Cache&) = delete;
  ~Cache() { Free(); }
  int Get() const { int s = 0; for (int i = 0; i < 100000; i++) s += Touch(); return s; }

 private:
  __unsafe void Alloc() { hits_ = new int(0); }
  __unsafe void Free() { delete hits_; }
  __unsafe int Touch() const { return ++*hits_; }
  int* hits_ = nullptr;
};
int use(std::shared_ptr<const Cache> c) { return c->Get(); }
int main() {
  std::jthread t;
  {
    auto c = std::make_shared<const Cache>();
    t = std::jthread(use, c);
    use(c);
  }
  return 0;
}
