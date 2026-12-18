// expect: this variable's destructor may read a borrow of a variable declared after it; on every exit the later variable is destroyed first [SCX0010]
// T14 drop check: o's destructor reads what it borrows, and s is declared after
// o. The normal path ends the borrow (o = std::nullopt), but an exception
// before that destroys s first.
#ifndef __SAFE_CXX__
#define __unsafe
#endif
#include <optional>
#include <string>
class __unsafe Tee {
 public:
  explicit Tee(std::string& s) { Init(s); }
  Tee(const Tee &) = delete;
  Tee &operator=(const Tee &) = delete;
  Tee(Tee &&) = delete;
  Tee &operator=(Tee &&) = delete;
  ~Tee() { Flush(); }

 private:
  __unsafe void Init(std::string& s) { a_ = &s; }
  __unsafe void Flush() { volatile char x = a_->data()[10]; (void)x; }
  std::string* a_ = nullptr;
};
static int may_throw(int x) {
  if (x > 1)
    throw 1;
  return x;
}
static int run(int argc) {
  std::optional<Tee> o;
  std::string s(50, 'x');
  o.emplace(s);
  int r = may_throw(argc);
  o = std::nullopt;
  return r;
}
int main(int argc, char **) {
  try {
    return run(argc);
  } catch (int) {
  }
  return 0;
}
