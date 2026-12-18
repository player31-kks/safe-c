// expect: this view class field points into the object itself; a view class is copied freely, and a copy would point into the old object [SCX0007]
// A checked member may not give the object in a std::unique_ptr field a
// borrow of another field of the same object: a later member that changes
// that field (here, growing the vector) leaves the borrow dangling, and no
// caller can see it.
#include <memory>
#include <vector>
class __unsafe Ref {
 public:
  explicit Ref(int& x) { Set(x); }
  int Get() const { return Read(); }

 private:
  __unsafe void Set(int& x) { p_ = &x; }
  __unsafe int Read() const { return *p_; }
  int* p_ = nullptr;
};
class __unsafe Holder {
 public:
  Holder() { v_.push_back(1); }
  void Point() { r_ = std::make_unique<Ref>(v_[0]); }
  void Grow() {
    for (int i = 0; i < 100; i++) v_.push_back(i);
  }
  int Get() const { return r_ ? r_->Get() : 0; }

 private:
  std::vector<int> v_;
  std::unique_ptr<Ref> r_;
};
int main() {
  Holder h;
  h.Point();
  h.Grow();
  return h.Get();
}
