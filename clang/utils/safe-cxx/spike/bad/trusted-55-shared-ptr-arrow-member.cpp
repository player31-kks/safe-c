// expect: this variable's destructor may read a borrow of a variable declared after it; on every exit the later variable is destroyed first [SCX0010]
// The same through a std::shared_ptr that was never copied.
#include <memory>
#include <string>
class __unsafe Cursor {
 public:
  explicit Cursor(const std::string& s) { Init(s); }
  void Reset(const std::string& s) { Init(s); }
  char Get() const { return Peek(); }

 private:
  __unsafe void Init(const std::string& s) { p_ = s.data(); }
  __unsafe char Peek() const { return p_[10]; }
  const char* p_ = nullptr;
};
int main() {
  std::string a(50, 'a');
  auto p = std::make_shared<Cursor>(a);
  {
    std::string s(50, 'x');
    p->Reset(s);
  }
  return p->Get();
}
