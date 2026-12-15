// expect: an iterator result of a library algorithm over a range whose iterator is a raw pointer
// initializer_list iterators are raw const T*: a search that finds nothing returns one past the end
#include <algorithm>
#include <initializer_list>
#include <cstdio>
int main() {
  std::initializer_list<int> il = {1, 2, 3};
  std::printf("%d\n", *std::ranges::find(il, 99));
}
