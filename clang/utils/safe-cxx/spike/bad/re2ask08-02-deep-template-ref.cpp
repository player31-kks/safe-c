// expect: field 'v' borrows memory the struct doesn't own; Safe C++ needs to know how long it lives [SCX0014]
// Ask 08 hostile: a reference deep inside template instances.
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>
template <class T> struct W {
  std::vector<std::shared_ptr<const T>> v;
};
struct R {
  const int &r;
};
struct H {
  W<W<W<W<W<W<R>>>>>> w;
};
int main() {
  H h;
  return (int)h.w.v.size();
}
