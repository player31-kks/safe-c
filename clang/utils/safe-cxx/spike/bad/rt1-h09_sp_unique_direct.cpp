// expect: this argument is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
#include <thread>
#include <memory>
#include <vector>
int main() {
  std::vector<std::unique_ptr<int>> v;
  v.push_back(std::make_unique<int>(0));
  auto p = std::make_shared<const std::vector<std::unique_ptr<int>>>(std::move(v));
  std::jthread a([p] { for (int i = 0; i < 1000; i++) *(*p)[0] += 1; });
  std::jthread b([p] { for (int i = 0; i < 1000; i++) *(*p)[0] += 1; });
  return 0;
}
