// expect: this call may change or free memory that a borrow still in use points into; the borrow would dangle after it [SCX0004]
// A reference to the object a std::unique_ptr field owns ends when a checked
// member resets the field.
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
    inner_ = nullptr;
    return r.Get();
  }

 private:
  std::unique_ptr<Inner> inner_;
};
int main() {
  Holder h;
  return h.Bad();
}
