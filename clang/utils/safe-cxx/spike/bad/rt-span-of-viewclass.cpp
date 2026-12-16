// expect: 'c' points into 'ps', which a later call may move or free before 'c' is used
// A view class element of a span writes through the string it borrows, which c points into.
#include <span>
#include <string>
#include <vector>
#include <array>
class P {
  std::string &err_;
public:
  P(std::string &e) : err_(e) {}
  const std::string &get() const { return err_; }
  void set_long() const { err_.assign(1000, 'z'); }
  void set_long_nc() { err_.assign(1000, 'z'); }
};
int g(std::span<P> ps) { const char &c = ps[0].get()[3]; ps[0].set_long_nc(); return c; }
int main() {
  std::string a(50, 'x');
  std::vector<P> ps;
  ps.push_back(P(a));
return g(ps);
}
