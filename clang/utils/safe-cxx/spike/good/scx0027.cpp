// example: SCX0027
class __unsafe Res {
  int *p_;
public:
  __unsafe Res() : p_(new int(1)) {}
  __unsafe ~Res() { delete p_; }
  Res(const Res &) = delete;
  Res &operator=(const Res &) = delete;
  Res(Res &&) = delete;
  Res &operator=(Res &&) = delete;
  __unsafe int get() const { return *p_; }
};
#include <optional>
int main() {
  std::optional<Res> a, b;
  a.emplace();
  return a ? a->get() : 0;
}
