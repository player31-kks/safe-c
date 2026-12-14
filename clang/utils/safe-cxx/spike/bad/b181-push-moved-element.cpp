// expect: an argument that overlaps a mutable reference argument
// An element moved into its own container: the library may assume an rvalue
// argument aliases nothing ([res.on.arguments]).
#include <cstdio>
#include <string>
#include <utility>
#include <vector>
int main() {
  std::vector<std::string> v{"a"};
  v.push_back(std::move(v[0]));
  printf("%d\n", (int)v.size());
}
