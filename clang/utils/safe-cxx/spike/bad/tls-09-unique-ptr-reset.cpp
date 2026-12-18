// expect: static 'box' has a destructor that may run user code; at exit it may read a static that is already destroyed [SCX0025]
// A thread_local owner reset by a hidden call under a borrow of its pointee.
#include <memory>
thread_local std::unique_ptr<int> box = std::make_unique<int>(1);
void drop() { box.reset(); }
int main() {
  const int &r = *box;
  drop();
  return r;
}
