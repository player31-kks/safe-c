// expect: 'Buf' has a raw pointer field and its own destructor but no move constructor, move assignment; the compiler's copy copies the pointer, and both destructors free it [SCX0015]
// An __unsafe class object passed as both a const and a non-const reference
// overlaps itself.
#include <cstring>
#include <string_view>
class __unsafe Buf {
 public:
  Buf() { Alloc(); }
  Buf(const Buf&) = delete;
  Buf& operator=(const Buf&) = delete;
  ~Buf() { Free(); }
  std::string_view View() const { return Raw(); }
  void Grow() { Realloc(); }
 private:
  __unsafe void Alloc() { p_ = new char[64]; std::memset(p_, 97, 64); }
  __unsafe void Free() { delete[] p_; }
  __unsafe std::string_view Raw() const { return std::string_view(p_, 64); }
  __unsafe void Realloc() { char* q = new char[128]; std::memcpy(q, p_, 64); delete[] p_; p_ = q; }
  char* p_ = nullptr;
 public:
};
int f(const Buf& a, Buf& b) { std::string_view v = a.View(); b.Grow(); return v[0]; }
int main() { Buf b; return f(b, b); }
