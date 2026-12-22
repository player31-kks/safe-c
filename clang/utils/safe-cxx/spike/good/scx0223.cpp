// example: SCX0223
#include <safe/generator.hpp>
#include <vector>
safe::generator<int> each(std::vector<int> v) {
  for (int x : v)
    co_yield x;
}
