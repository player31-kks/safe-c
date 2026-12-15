#include <any>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
using namespace std::literals;
struct Counter {
  int n = 0;
  // const: std::function runs its target from a const operator(), so a
  // target that changes its own state is refused (as Rust's Fn).
  int operator()(int a) const { return n + a; }
};
int main() {
  std::vector<std::function<int(const std::string &)>> fs;
  std::string tag = "x";
  fs.push_back([tag](const std::string &s) { return (int)(s.size() + tag.size()); });
  fs.push_back([](const std::string &s) { return (int)s.size(); });
  std::function<int(int)> c = Counter{};
  c(2);
  auto p = std::make_shared<const std::string>(std::string("y"));
  std::function<std::string()> g = [p] { return *p + "z"; };
  std::any a = 3;
  a = std::string("s");
  int total = 0;
  for (const auto &f : fs)
    total += f("abc");
  try {
    total += std::any_cast<int>(a);
  } catch (const std::bad_any_cast &) {
    total += (int)std::any_cast<std::string>(a).size();
  }
  bool hex = "0x12"sv.substr(0, 2) == "0x"sv;
  return total + c(1) + (int)g().size() + hex;
}
