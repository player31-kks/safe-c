// expect: this argument is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
#include <thread>
#include <memory>
#include <tuple>
#include <variant>
#include <set>
#include <deque>
#include <list>
#include <span>
#include <vector>
#include <functional>
int main() {
  std::deque<std::unique_ptr<int>> d; d.push_back(std::make_unique<int>(0));
  auto p = std::make_shared<const std::deque<std::unique_ptr<int>>>(std::move(d));
  std::jthread a([p] { for (int i = 0; i < 1000; i++) *p->front() += 1; });
  std::jthread b([p] { for (int i = 0; i < 1000; i++) *p->front() += 1; });
}
