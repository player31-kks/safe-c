// expect: 'Appender' has a raw pointer field and its own destructor but no move constructor, move assignment; the compiler's copy copies the pointer, and both destructors free it [SCX0015]
// The library runs an __unsafe element's destructor, copy or assignment, which may change what the element borrows (R1).
#include <cstdlib>
#include <string>
#include <vector>
#include <memory>
class __unsafe Appender {
  std::vector<int>* v_;
 public:
  __unsafe explicit Appender(std::vector<int>& v) : v_(&v) {}
  __unsafe Appender(const Appender& o) : v_(o.v_) { v_->resize(v_->size() * 4 + 64); }
  __unsafe Appender& operator=(const Appender& o) { v_ = o.v_; return *this; }
  __unsafe ~Appender() { v_->resize(v_->size() * 4 + 64); }
};
int main() { std::vector<int> v{1}; auto u = std::make_unique<Appender>(v); int& e = v[0]; std::unique_ptr<Appender> z; u = std::move(z); return e; }
