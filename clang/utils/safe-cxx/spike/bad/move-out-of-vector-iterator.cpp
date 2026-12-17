// expect: moving out of element '*it'
#include <cstdio>
#include <memory>
#include <vector>
int main() {
  std::vector<std::unique_ptr<int>> v;
  v.push_back(std::make_unique<int>(1));
  v.push_back(std::make_unique<int>(2));
  auto it = v.begin();
  std::unique_ptr<int> x = std::move(*it);
  std::printf("%d %d\n", *x, *v[0]);
}
