// expect: 'r' points into 'b', which a later call may move or free
// the reference points into the bound vector, which moves away with b
#include <functional>
#include <vector>
int main() {
  auto b = std::bind([](std::vector<int> &x) -> int & { return x[0]; },
                     std::vector<int>{7, 8});
  int &r = b();
  { auto dead = std::move(b); }
  return r;
}
