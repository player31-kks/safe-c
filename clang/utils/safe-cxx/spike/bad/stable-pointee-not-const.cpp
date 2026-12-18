// expect: 'mr' is a mutable global or static; any function could change it while a caller holds a borrow into it [SCX0024]
// A const table pointing at a mutable static: the data can change under a reader.
#include <cstdio>
struct R { unsigned short lo = 0, hi = 0; };
struct [[gsl::Pointer]] G {
  const char* name = nullptr;
  const R* r = nullptr;
  int n = 0;
  const R* ranges() const { return r; }
};
static R mr[] = {{1, 2}};
const G t[] = {{"a", mr, 1}};
int main() { mr[0].lo = 5; std::printf("%d\n", t[0].ranges()->lo); }
