// example: SCX0214
#include <memory_resource>
#include <vector>
struct Lines {
  std::pmr::vector<int> offsets;
};
Lines scan() {
  std::pmr::monotonic_buffer_resource arena;
  Lines l{std::pmr::vector<int>(&arena)};
  return l;
}
// expect: this std::pmr container may be on an arena; a std::pmr field or by-value parameter must be on the default resource, because the checker can't tell that the arena outlives it [SCX0214]
