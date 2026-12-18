// expect: field 'l' borrows memory the class doesn't own; Safe C++ needs to know how long it lives [SCX0014]
// r23: a guard inside a class member of a struct is the same borrow one level down.
#include <safe/guarded.hpp>
class H { public: safe::guard<int> l; int get() { return *l; } };
struct W { H h; };
static W f() { safe::guarded<int> g(1); return W{H{g.lock()}}; }
int main() { W w = f(); return w.h.get(); }
