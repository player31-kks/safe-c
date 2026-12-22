// expect: [SCX0218]
#include <algorithm>
int main(int argc, char **) {
  int x;
  if (argc > 5)
    x = 1;
  return std::max(x, 0);
}
