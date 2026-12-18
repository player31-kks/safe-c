// expect: this variable's destructor may read a borrow of a variable declared after it; on every exit the later variable is destroyed first [SCX0010]
// A virtual call through a Base& that lands in an __unsafe override gives the
// derived variable the borrows.
#include <string>
class __unsafe Base {
 public:
  virtual ~Base() = default;
  virtual void Set(const std::string& s) = 0;
  virtual char Get() const = 0;
};
class __unsafe Impl : public Base {
 public:
  explicit Impl(const std::string& s) { Init(s); }
  void Set(const std::string& s) override { Init(s); }
  char Get() const override { return Peek(); }

 private:
  __unsafe void Init(const std::string& s) { p_ = s.data(); }
  __unsafe char Peek() const { return p_[10]; }
  const char* p_ = nullptr;
};
void Fill(Base& b, const std::string& s) { b.Set(s); }
int main() {
  std::string a(50, 'a');
  Impl i(a);
  {
    std::string s(50, 'x');
    Fill(i, s);
  }
  return i.Get();
}
