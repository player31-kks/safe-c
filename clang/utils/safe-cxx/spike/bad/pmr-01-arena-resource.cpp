// example: SCX0211
#include <memory_resource>
#include <vector>
// A resource from a library: it may be an arena destroyed before the vector.
std::pmr::memory_resource *arena_of();
std::pmr::vector<int> make() { return std::pmr::vector<int>(arena_of()); }
// expect: a std::pmr container or arena may only use the default memory resource, a local arena (&a) or a [[clang::lifetimebound]] memory_resource* parameter; the checker cannot see where this resource comes from, so the container could outlive it [SCX0211]
