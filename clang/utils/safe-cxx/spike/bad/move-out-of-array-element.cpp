// expect: moving out of element 'data[index]'
#include <array>
#include <cstdio>
#include <memory>
int main(int argc, char **) {
  std::array<std::unique_ptr<int>, 5> data;
  for (auto &d : data)
    d = std::make_unique<int>(7);
  int index = argc;
  std::unique_ptr<int> y = std::move(data[index]);
  std::printf("%d %d\n", *y, *data[1]);
}
