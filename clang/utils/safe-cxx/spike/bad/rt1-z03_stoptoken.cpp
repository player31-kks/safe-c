// expect: this argument is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
#include <thread>
#include <memory>
#include <stop_token>
#include <tuple>
int main() {
  auto t = std::make_tuple(std::make_shared<int>(0));
  std::jthread a([t](std::stop_token st) { for (int i = 0; i < 1000 && !st.stop_requested(); i++) *std::get<0>(t) += 1; });
  std::jthread b([t](std::stop_token) { for (int i = 0; i < 1000; i++) *std::get<0>(t) += 1; });
}
