// expect: [SCX0216]
// example: SCX0216
#include <optional>
std::optional<int> find(int id) {
  if (id == 7)
    return id;
  return std::nullopt;
}
int get(int id) {
  auto found = find(id);
  return *found;
}
