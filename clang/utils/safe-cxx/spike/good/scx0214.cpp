// example: SCX0214
#include <memory_resource>
#include <vector>
struct Lines {
  std::pmr::vector<int> offsets;
};
Lines scan() {
  std::pmr::monotonic_buffer_resource arena;
  std::pmr::vector<int> scratch(&arena);
  scratch.push_back(1);
  Lines l{std::pmr::vector<int>(scratch)};
  return l;
}
