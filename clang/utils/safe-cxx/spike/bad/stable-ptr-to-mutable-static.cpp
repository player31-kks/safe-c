// expect: 'box' is a mutable global or static; any function could change it while a caller holds a borrow into it [SCX0024]
// A const pointer field aimed at a mutable static.
#include <cstdio>
struct Box { int x = 0; };
struct [[gsl::Pointer]] V { const Box* b = nullptr; const Box* get() const { return b; } };
static Box box;
const V v{&box};
int main() { box.x = 1; std::printf("%d\n", v.get()->x); }
