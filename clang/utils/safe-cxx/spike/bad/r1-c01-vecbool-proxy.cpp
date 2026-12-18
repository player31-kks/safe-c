// expect: 'r' holds a borrow inside a class; the checker cannot follow a borrow kept inside a class [SCX0026]
#include <vector>
int main() {
  std::vector<bool> vb(8);
  auto r = vb[0];
  vb.resize(100000);
  vb.shrink_to_fit();
  bool b = r;
  return b;
}
