// expect: a range whose begin() and end() may come from different containers
// range-for over a class whose begin and end come from two maps
#include <map>
struct R {
  std::map<int,int> a, b;
  auto begin() { return a.begin(); }
  auto end() { return b.end(); }
};
int main() {
  R r; r.a[1] = 1; r.b[2] = 2;
  long s = 0;
  for (auto &kv : r) s += kv.second;
  return (int)s;
}
