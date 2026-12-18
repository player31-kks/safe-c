// expect: 'App' has a raw pointer field and its own destructor but no move constructor, move assignment; the compiler's copy copies the pointer, and both destructors free it [SCX0015]
// An __unsafe class's destructor may use what the object borrows, so the
// object may not outlive it, even unused.
#include <string>
class __unsafe App {
 public:
  explicit App(std::string& s) { Init(s); }
  App(const App&) = default;
  App& operator=(const App&) = default;
  ~App() { Flush(); }

 private:
  __unsafe void Init(std::string& s) { d_ = &s; }
  __unsafe void Flush() { n_ += d_->size(); }
  std::string* d_ = nullptr;
  size_t n_ = 0;
};
int main() {
  std::string a(50, 'a');
  App c(a);
  std::string b(50, 'b');
  c = App(b);
  return 0;
}
