// expect: std::bind is not allowed in Safe C++; use a lambda instead
// std::bind is refused even where its result would be safe
#include <functional>
int main() {
  auto add = std::bind([](int x, int y) { return x + y; }, 1, std::placeholders::_1);
  return add(2) - 3;
}
