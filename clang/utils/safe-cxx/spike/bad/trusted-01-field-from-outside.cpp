// expect: raw pointer passed to unchecked library function 'basic_string_view'; it may read or write past the end of the buffer [SCX0030]
// Checked code may not read a field of an __unsafe class: the copy of the
// pointer is not tied to what the object borrows.
#include <string>
#include <string_view>
class __unsafe Cursor {
 public:
  explicit Cursor(const std::string& s) { Init(s); }
  const char* p_ = nullptr;

 private:
  __unsafe void Init(const std::string& s) { p_ = s.data(); }
};
int main() {
  std::string_view v = "";
  {
    std::string s(50, 'x');
    Cursor c(s);
    v = std::string_view(c.p_, 10);
  }
  return v[0];
}
