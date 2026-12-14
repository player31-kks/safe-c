// An element copied into its own container: [sequence.reqmts] and
// [vector.modifiers] require push_back, emplace_back, insert and emplace to
// work when the argument is an element (the library builds the new element
// before it moves the old ones).
// run:
#include <cstdio>
#include <deque>
#include <string>
#include <vector>
int main() {
  std::vector<std::string> v{std::string(100, 'a')};
  for (int i = 0; i < 20; ++i)
    v.push_back(v[0]);
  v.emplace_back(v[1]);
  v.insert(v.begin(), v[2]);
  std::deque<std::string> d{"x"};
  d.push_back(d[0]);
  std::printf("%d %d\n", (int)v.size(), (int)d.size());
}
