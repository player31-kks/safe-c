// expect: 'v' holds several __unsafe objects whose destructors run code; one's destructor may free what another still borrows [SCX0027]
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
#include <vector>
int main() {
  std::vector<Res> v(2);
  return v[0].get();
}
