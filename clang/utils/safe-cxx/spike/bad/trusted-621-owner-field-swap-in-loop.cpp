// expect: this call may change or free memory that a borrow still in use points into; the borrow would dangle after it [SCX0004]
// Swapping a std::unique_ptr field with a local while a reference to its
// object is live hands the object to the local, which frees it at the end of
// the block.
#include <memory>
class __unsafe Inner {
 public:
  virtual ~Inner() = default;
  virtual int Get() const { return 1; }
};
class __unsafe Holder {
 public:
  Holder() : inner_(std::make_unique<Inner>()) {}
  int Bad() {
    const Inner& r = *inner_;
    {
      std::unique_ptr<Inner> other;
      inner_.swap(other);
    }
    return r.Get();
  }

 private:
  std::unique_ptr<Inner> inner_;
};
int main() {
  Holder h;
  return h.Bad();
}
