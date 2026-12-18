// expect: this iterator may not come from the container the call works on; the call could walk past that container's end [SCX0002]
#include <vector>
int main() {
  std::vector<int> v(10), w(10);
  v.erase(w.begin());
  return v[0];
}
