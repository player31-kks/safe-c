// expect: const_cast is not allowed
// A table that holds a non-const pointer to const data, which a reader could write.
#include <cstdio>
struct R { unsigned short lo = 0, hi = 0; };
struct [[gsl::Pointer]] G {
  const char* name = nullptr;
  const R* r = nullptr;
  int n = 0;
  const R* ranges() const { return r; }
};
struct [[gsl::Pointer]] W { R* r = nullptr; R* get() const { return r; } };
static const R cr[] = {{1, 2}};
const W w = {const_cast<R*>(cr)};
int main() { w.get()->lo = 9; std::printf("%d\n", cr[0].lo); }
