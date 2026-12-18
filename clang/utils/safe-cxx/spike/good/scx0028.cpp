// example: SCX0028
#include <random>
int main() {
  std::mt19937 g(42);
  std::uniform_int_distribution<int> d(0, 1);
  return d(g);
}
