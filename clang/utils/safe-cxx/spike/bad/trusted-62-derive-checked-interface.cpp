// expect: 'Impl' is __unsafe but its base 'IGet' is not; a conversion to 'IGet' would drop what the object borrows, and the base's public members would reach state the class's unchecked code relies on [SCX0200]
// An __unsafe class may not derive from a checked interface: converting to it
// drops every borrow the object holds.
#include <memory>
#include <string>
struct IGet {
  virtual ~IGet() = default;
  virtual char Get() const = 0;
};
class __unsafe Impl : public IGet {
 public:
  explicit Impl(const std::string& s) { Init(s); }
  char Get() const override { return Peek(); }

 private:
  __unsafe void Init(const std::string& s) { p_ = s.data(); }
  __unsafe char Peek() const { return p_[10]; }
  const char* p_ = nullptr;
};
std::unique_ptr<IGet> Mk() {
  std::string s(50, 'x');
  return std::make_unique<Impl>(s);
}
int main() { return Mk()->Get(); }
