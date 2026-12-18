// expect: 'p_' is a raw pointer, view, mutable or union field of an __unsafe class, used in a checked member; the class's __unsafe members are what keep it valid, and the checker does not follow it [SCX0202]
// A checked constructor may not set a raw field.
#include <memory>
class __unsafe Ref {
 public:
  explicit Ref(const int* p) : p_(p) {}
  int Read() const { return Get(); }

 private:
  __unsafe int Get() const { return *p_; }
  const int* p_ = nullptr;
};
int main() {
  auto v = std::make_unique<int>(4);
  Ref r(v.get());
  v.reset();
  return r.Read();
}
