// A range-for over a class whose begin() and end() come from two vectors:
// vector's bounded iterator checks each step against its own vector, so the
// walk past the first one stops at run time instead of writing past it.
#include <vector>
struct Two {
  std::vector<int> a = std::vector<int>(4, 1);
  std::vector<int> b = std::vector<int>(4, 2);
  std::vector<int>::iterator begin() { return a.begin(); }
  std::vector<int>::iterator end() { return b.end(); }
};
int main() {
  Two t;
  for (int &x : t)
    x = 7;
  return 0;
}
