// expect: the destructor of 'E' can throw; a container would be left holding a destroyed element [SCX0017]
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <list>
#include <map>
#include <optional>
#include <string>
#include <variant>
struct E {
  std::string s;
  int t = 0;
  E() : s(100, (char)97) {}
  ~E() noexcept(false) {
    if (t != 0)
      throw 1;
  }
};
int main() {
  std::deque<E> q(3);
  q.front().t = 1;
  try {
    q.pop_front();
  } catch (int) {
    printf("c\n");
  }
  std::string f(100, (char)90);
  printf("%zu %c\n", q.size(), q.front().s[5]);
  std::exit(0);
}
