// expect: this variable's destructor may read a borrow of a variable declared after it; on every exit the later variable is destroyed first [SCX0010]
// The object in a std::unique_ptr field reads, in its destructor, what a
// checked member gave it. The holder is declared before the int it borrows,
// so it is destroyed after it, and the destructor reads a dead int (T14).
#include <memory>
class __unsafe Ref {
 public:
  explicit Ref(int& x) { Set(x); }
  Ref(const Ref&) = delete;
  Ref& operator=(const Ref&) = delete;
  Ref(Ref&&) = delete;
  Ref& operator=(Ref&&) = delete;
  ~Ref() { Touch(); }

 private:
  __unsafe void Set(int& x) { p_ = &x; }
  __unsafe void Touch() { *p_ += 1; }
  int* p_ = nullptr;
};
class __unsafe Holder {
 public:
  void Take(int& x) { r_ = std::make_unique<Ref>(x); }

 private:
  std::unique_ptr<Ref> r_;
};
int main() {
  Holder h;
  int x = 3;
  h.Take(x);
  return 0;
}
