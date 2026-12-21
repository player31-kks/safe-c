// expect: 'r' holds a borrow inside a class that doesn't declare lifetime parameters; the checker cannot tell how long that borrow lives [SCX0026]
#include <vector>
int main() {
  std::vector<bool> vb(8);
  auto r = vb[0];
  vb.resize(100000);
  vb.shrink_to_fit();
  bool b = r;
  return b;
}
