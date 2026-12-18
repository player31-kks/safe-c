// expect: 'Tee' has a raw pointer field and its own destructor but no move constructor, move assignment; the compiler's copy copies the pointer, and both destructors free it [SCX0015]
// A vector's assignment assigns element by element: the old borrows stay.
#include <string>
#include <optional>
#include <vector>
#include <utility>
class __unsafe Tee {
 public:
  explicit Tee(std::string& s) { Init(s); }
  __unsafe Tee(const Tee& o) : a_(o.a_), b_(o.b_) {}
  __unsafe Tee& operator=(const Tee& o) { if (this != &o) { if (!b_) b_ = a_; a_ = o.a_; } return *this; }
  ~Tee() { Flush(); }
 private:
  __unsafe void Init(std::string& s) { a_ = &s; }
  __unsafe void Flush() { volatile char x = a_->data()[10]; if (b_) x = b_->data()[10]; (void)x; }
  std::string* a_ = nullptr;
  std::string* b_ = nullptr;
};
int main() { std::string s2(50,'2'); std::vector<Tee> v; { std::string s1(50,'1'); v.push_back(Tee(s1)); std::vector<Tee> w; w.push_back(Tee(s2)); v = w; } return 0; }
