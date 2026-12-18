// expect: parameter 'h' holds an __unsafe object whose destructor runs code; the caller destroys it after the callee's locals [SCX0021]
// Round 6 follow-up: a by-value parameter of an __unsafe class's member is a copy that dies at return; what it lends to the object or the result ends there.
#include <string>
#include <string_view>
#include <vector>
#include <functional>
#include <utility>
class __unsafe SRef { const std::string* p_;
public: __unsafe explicit SRef(const std::string& s [[clang::lifetimebound]]) : p_(&s) {}
  __unsafe char at3() const { return (*p_)[3]; } };
#define T40 std::string(40, 't')
class __unsafe Holder { std::string* s_;
public: __unsafe Holder() : s_(new std::string(T40)) {}
  __unsafe Holder(const Holder& o) : s_(new std::string(*o.s_)) {}
  Holder(Holder&&) = delete; Holder& operator=(Holder&&) = delete; Holder& operator=(const Holder&) = delete;
  __unsafe ~Holder() { delete s_; }
  __unsafe const std::string& get() const { return *s_; } };
class __unsafe Bag { std::vector<SRef> r_;
public: __unsafe explicit Bag(const std::string& s) { r_.push_back(SRef(s)); }
  __unsafe void adopt(Holder h) { r_[0] = SRef(h.get()); }
  __unsafe char first3() const { return r_[0].at3(); } };
int main() { std::string L(40, 'L'); Bag b(L); b.adopt(Holder()); return b.first3(); }
