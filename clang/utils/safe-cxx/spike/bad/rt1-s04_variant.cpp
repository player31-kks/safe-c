// expect: this argument is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
#include <thread>
#include <memory>
#include <mutex>
#include <optional>
#include <tuple>
#include <vector>
#include <variant>
#include <array>
#include <utility>
int main() {
  std::variant<int, std::shared_ptr<int>> t = std::make_shared<int>(0);
  std::jthread a([t] { for (int i = 0; i < 1000; i++) *std::get<1>(t) += 1; });
  std::jthread b([t] { for (int i = 0; i < 1000; i++) *std::get<1>(t) += 1; });
}
