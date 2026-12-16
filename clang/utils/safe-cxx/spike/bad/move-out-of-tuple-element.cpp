// expect: moving out of element 'std::get<0>(tup)'
#include <cstdio>
#include <memory>
#include <tuple>
int main() {
  auto tup = std::make_tuple(std::make_unique<int>(5), 1.619);
  std::unique_ptr<int> x = std::move(std::get<0>(tup));
  std::printf("%d %d\n", *x, *std::get<0>(tup));
}
