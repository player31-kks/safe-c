// expect: this call may change or free memory that a borrow still in use points into; the borrow would dangle after it [SCX0004]
// Moving the object out of a std::unique_ptr field and destroying it ends a
// reference to it taken through the field.
#include <memory>
#include <utility>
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
      std::unique_ptr<Inner> taken = std::move(inner_);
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
