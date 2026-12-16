// run:
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>
std::optional<std::vector<int>> get(int n) {
  if (n > 0)
    return std::vector<int>{1, 2, 3};
  return std::nullopt;
}
int main(int argc, char **) {
  int sum = 0;
  std::optional<std::vector<int>> a = get(argc);
  if (a)
    for (int i : *a)
      sum += i;
  std::optional<std::vector<int>> b = get(argc);
  if (!b)
    return 1;
  sum += static_cast<int>((*b).size());
  if (auto c = get(argc))
    sum += c->front();
  sum += static_cast<int>(get(argc).value().size());
  sum += static_cast<int>(get(0).value_or(std::vector<int>{}).size());
  // Elements with no null state may be moved out of.
  std::vector<std::string> names{"a", "b"};
  std::string first = std::move(names[0]);
  std::tuple<std::string, int> t{std::string("c"), 1};
  std::string second = std::move(std::get<0>(t));
  // std::exchange puts a new owner in.
  std::vector<std::unique_ptr<int>> owners;
  owners.push_back(std::make_unique<int>(4));
  std::unique_ptr<int> taken =
      std::exchange(owners[0], std::make_unique<int>(5));
  sum += *taken + *owners[0];
  std::printf("%d %s %s\n", sum, first.c_str(), second.c_str());
}
