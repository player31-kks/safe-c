// example: SCX0211
#include <memory_resource>
#include <string>
#include <vector>
int count() {
  std::pmr::monotonic_buffer_resource arena;
  std::pmr::vector<std::pmr::string> v(&arena);
  v.emplace_back("on the arena, gone with it");
  return (int)v.size();
}
