// expect: 't' is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
#include <thread>
#include <memory>
#include <tuple>
#include <vector>
#include <array>
#include <utility>
#include <map>
void f(std::tuple<std::shared_ptr<int>> t) { for (int i = 0; i < 1000; i++) *std::get<0>(t) += 1; }
int main() {
  auto t = std::make_tuple(std::make_shared<int>(0));
  std::jthread a(f, t);
  std::jthread b(f, t);
}
