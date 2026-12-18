// expect: 'Tee' has a raw pointer field and its own destructor but no copy constructor, copy assignment, move constructor, move assignment; the compiler's copy copies the pointer, and both destructors free it [SCX0015]
// o = std::nullopt runs the destructor, which may read what o borrows: after
// s is gone it is refused, as o.reset() is.
#include <optional>
#include <string>
class __unsafe Tee {
 public:
  explicit Tee(std::string& s) { Init(s); }
  ~Tee() { Flush(); }

 private:
  __unsafe void Init(std::string& s) { a_ = &s; }
  __unsafe void Flush() { volatile char x = a_->data()[10]; (void)x; }
  std::string* a_ = nullptr;
};
int main() {
  std::optional<Tee> o;
  {
    std::string s(50, 'x');
    o.emplace(s);
  }
  o = std::nullopt;
  return 0;
}
