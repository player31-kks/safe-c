// expect: static 'kH' has a destructor that may run user code; at exit it may read a static that is already destroyed [SCX0025]
// A unique_ptr field may own a class whose destructor runs user code.
#include <memory>
struct Holder {
  std::unique_ptr<int> p;
};
static const Holder kH{};
int main() { return kH.p ? 1 : 0; }
