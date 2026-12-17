// expect: dereferencing 'opt', which may be null here
#include <cstdio>
#include <optional>
#include <vector>
std::optional<std::vector<int>> get(int n) {
  if (n > 5)
    return std::vector<int>{1, 2, 3};
  return std::nullopt;
}
int main(int argc, char **) {
  std::optional<std::vector<int>> opt = get(argc);
  int sum = 0;
  for (int i : *opt)
    sum += i;
  std::printf("sum = %d\n", sum);
}
