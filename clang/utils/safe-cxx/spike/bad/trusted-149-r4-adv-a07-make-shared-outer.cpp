// expect: this variable's destructor may read a borrow of a variable declared after it; on every exit the later variable is destroyed first [SCX0010]
// Built by the library from a named object of its own class, the element may still borrow it: the constructor chosen is a template, not a copy (R4 A).
#include <vector>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <utility>
class __unsafe N { const int* p_ = nullptr; int v_ = 0; public:
  __unsafe explicit N(int v) : v_(v) {}
  __unsafe N(const N& o) : p_(o.p_), v_(o.v_) {}
  template <class T> __unsafe N(T& from) : p_(&from.v_) {}
  __unsafe int val() const { return p_ ? *p_ : v_; } };
int main() { std::shared_ptr<N> s; { N a(5); s = std::make_shared<N>(a); } return s->val(); }
