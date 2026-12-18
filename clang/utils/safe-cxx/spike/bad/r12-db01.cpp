// expect: static 'g' has a destructor that may run user code; at exit it may read a static that is already destroyed [SCX0025]
#include <array>
#include <cstdio>
#include <deque>
#include <list>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <variant>
extern const std::string late;
struct Q {
  int x = 0;
  bool operator<(const Q &) const { return false; }
  ~Q() { std::printf("%s\n", late.c_str()); }
};
const std::tuple<int, Q> g{};
const std::string late = "hello world long string here!! and then some";
int main() { return 0; }
