// expect: 'exit' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
#include <thread>
#include <cstdlib>
#include <cstdio>
#include <vector>
#include <atomic>
#include <memory>
const std::vector<int>& table() {
  static const std::vector<int> t(1000, 1);
  return t;
}
int main() {
  auto go = std::make_shared<std::atomic<int>>(0);
  table();
  std::jthread a([go] {
    long s = 0;
    go->store(1);
    for (int k = 0; k < 200000; ++k)
      for (int x : table()) s += x;
    std::printf("%ld\n", s);
  });
  while (go->load() == 0) {}
  std::exit(0);
}
