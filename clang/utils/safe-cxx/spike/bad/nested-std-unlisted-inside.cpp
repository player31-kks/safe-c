// expect: 'std::reference_wrapper' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
// An unlisted library type six levels down is still found (#174).
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

int main() {
  std::unordered_map<
      std::string,
      std::map<int, std::vector<std::deque<
                        std::optional<std::reference_wrapper<const int>>>>>>
      m;
  return static_cast<int>(m.size());
}
