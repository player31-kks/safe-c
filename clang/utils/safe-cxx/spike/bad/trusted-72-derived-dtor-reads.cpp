// expect: 'Tee' has a raw pointer field and its own destructor but no copy constructor, copy assignment, move constructor, move assignment; the compiler's copy copies the pointer, and both destructors free it [SCX0015]
// A derived object given a borrow through a Base& is read by its destructor.
#include <string>
class __unsafe Tee {
 public:
  explicit Tee(const std::string& s) { Init(s); }
  ~Tee() { Flush(); }

 private:
  __unsafe void Init(const std::string& s) { p_ = s.data(); }
  __unsafe void Flush() { volatile char c = p_[10]; (void)c; }
  const char* p_ = nullptr;
};
class __unsafe DTee : public Tee {
 public:
  using Tee::Tee;
};
void Set(Tee& t, const std::string& s) { t = Tee(s); }
int main() {
  std::string a(50, 'a');
  DTee d(a);
  {
    std::string s(50, 'x');
    Set(d, s);
  }
  return 0;
}
