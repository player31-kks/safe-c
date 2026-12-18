// expect: a std::pmr container may only use the default memory resource; this resource may be an arena the container would outlive [SCX0211]
// example: SCX0211
#include <memory_resource>
#include <vector>
// A resource from a library: it may be an arena destroyed before the vector.
std::pmr::memory_resource *arena_of();
std::pmr::vector<int> make() { return std::pmr::vector<int>(arena_of()); }
