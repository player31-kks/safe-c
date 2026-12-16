// expect: changing an object shared through std::shared_ptr
// A second owner holds a borrow; a change through the first invalidates it.
#include <memory>
#include <vector>
struct S { std::vector<int> v{1, 2, 3}; };
int main() {
  auto a = std::make_shared<S>();
  auto b = a;
  int& r = b.operator->()->v[0];
  a.operator->()->v.push_back(4);
  return r;
}
