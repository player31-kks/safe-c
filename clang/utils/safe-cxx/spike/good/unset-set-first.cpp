// run:
// Set on every path before anything else can see it; an array gets a value where it is declared.
#include <algorithm>
#include <array>
#include <string>
#include <vector>
int main(int argc, char **) {
  int x;
  if (argc > 5)
    x = 1;
  else
    x = 2;
  auto read = [&] { return x; };
  int y;
  y = std::max(x, 0);
  std::array<int, 4> a{};
  std::array<int, 2> b = {1, 2};
  std::array<std::string, 2> names;
  std::array<std::vector<int>, 2> lists;
  return read() - y + a[3] + b[0] - 1 + static_cast<int>(names[0].size() + lists[1].size());
}
