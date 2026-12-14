// expect: a static or global that holds a reference, pointer, view or iterator
#include <atomic>
int x;
std::atomic<int *> p{&x};
int main() { return *p.load(); }
