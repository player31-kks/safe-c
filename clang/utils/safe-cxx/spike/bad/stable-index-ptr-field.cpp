// expect: 'r[i]' indexes a C array or raw pointer; nothing checks that the index is in bounds [SCX0036]
// Indexing a table's pointer field: its extent is not known to the checker.
#include <cstdio>
struct R { unsigned short lo = 0, hi = 0; };
struct [[gsl::Pointer]] G {
  const char* name = nullptr;
  const R* r = nullptr;
  int n = 0;
  const R* ranges() const { return r; }
};
static const R cr[] = {{1, 2}};
struct [[gsl::Pointer]] V { const R* r = nullptr; int n = 0; const R& at(int i) const { return r[i]; } };
const V t = {cr, 1};
int main() { std::printf("%d\n", t.at(5).lo); }
