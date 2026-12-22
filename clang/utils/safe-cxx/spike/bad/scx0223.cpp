// expect: [SCX0223]
// example: SCX0223
#include <safe/generator.hpp>
#include <vector>
safe::generator<int> grow(std::vector<int> &v) {
  co_yield 0;
  v.push_back(1);
}
