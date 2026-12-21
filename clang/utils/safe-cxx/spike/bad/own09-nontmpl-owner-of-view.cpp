// expect: 'b' holds a borrow inside a class that doesn't declare lifetime parameters; the checker cannot tell how long that borrow lives [SCX0026]
// Red team a02: A non-template owner whose Owner(T) names a view holds that borrow.
#include <cstdlib>
#include <new>
#include <string>
#include <string_view>
class [[gsl::Owner(std::string_view)]] sv_box {
  std::string_view *p_ = nullptr;
public:
  sv_box() = default;
  sv_box(const sv_box &) = delete;
  sv_box &operator=(const sv_box &) = delete;
  __unsafe ~sv_box() { std::free(p_); }
  __unsafe void set(std::string_view x) {
    if (!p_) { p_ = static_cast<std::string_view *>(std::malloc(sizeof x)); if (!p_) __builtin_trap(); }
    new (p_) std::string_view(x);
  }
  __unsafe std::string_view get() const [[clang::lifetimebound]] { if (!p_) __builtin_trap(); return *p_; }
};
int main() {
  sv_box b;
  {
    std::string s(100, 'x');
    b.set(s);
  }
  return b.get()[50];
}
