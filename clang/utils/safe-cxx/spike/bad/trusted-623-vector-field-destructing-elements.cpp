// expect: 'v_' is a raw pointer, view, mutable or union field of an __unsafe class, used in a checked member; the class's __unsafe members are what keep it valid, and the checker does not follow it [SCX0202]
// A std::vector field of trusted objects whose destructors may read a borrow
// stays a raw field: destroying or clearing the vector runs one element's
// destructor while another may still borrow what it frees (T14).
#include <vector>
class __unsafe Ref {
 public:
  explicit Ref(int& x) { Set(x); }
  Ref(const Ref&) = default;
  Ref& operator=(const Ref&) = default;
  Ref(Ref&&) = default;
  Ref& operator=(Ref&&) = default;
  ~Ref() { Touch(); }

 private:
  __unsafe void Set(int& x) { p_ = &x; }
  __unsafe void Touch() { *p_ += 1; }
  int* p_ = nullptr;
};
class __unsafe Holder {
 public:
  void Add(int& x) { v_.emplace_back(x); }

 private:
  std::vector<Ref> v_;
};
int main() {
  int x = 3;
  Holder h;
  h.Add(x);
  return 0;
}
