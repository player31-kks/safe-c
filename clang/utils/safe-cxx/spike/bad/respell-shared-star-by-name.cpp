// expect: changing an object shared through std::shared_ptr
#include <memory>
#include <vector>
int main() {
  auto p = std::make_shared<std::vector<int>>(1);
  auto q = p;
  int &r = (p.operator*())[0];
  q.operator->()->resize(1000);
  return r;
}
