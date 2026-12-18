// expect: 'Appender' has a raw pointer field and its own destructor but no move constructor, move assignment; the compiler's copy copies the pointer, and both destructors free it [SCX0015]
// A copy runs the __unsafe class's own copy constructor, which may change what the source borrows (R2).
#include <cstdlib>
#include <string>
#include <vector>
#include <optional>
class __unsafe Appender {
  std::vector<int>* v_;
 public:
  __unsafe explicit Appender(std::vector<int>& v) : v_(&v) {}
  __unsafe Appender(const Appender& o) : v_(o.v_) { v_->resize(v_->size() * 4 + 64); }
  __unsafe Appender& operator=(const Appender& o) { v_ = o.v_; return *this; }
  __unsafe ~Appender() { v_->resize(v_->size() * 4 + 64); }
};
int main() { std::vector<int> v{1}; std::optional<Appender> o; o.emplace(v); std::optional<Appender> o2; int& e = v[0]; o2 = o; return e; }
