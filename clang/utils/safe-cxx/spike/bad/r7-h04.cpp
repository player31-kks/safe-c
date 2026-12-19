// expect: a field of class type in view class 'SV'; a view class is copied freely, so it holds only borrows and plain values and doesn't run code of its own [SCX0019]
#include <cstdio>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#define L "hello world long string past sso buffer"
struct [[gsl::Pointer]] SV {
  std::vector<int> own;
  std::span<int> sp;
  SV() : own(4, 1), sp(own) {}
  void grow() {
    for (int i = 0; i < 100; i++)
      own.push_back(i);
  }
  int first() const { return sp.front(); }
};
int main() {
  SV s;
  s.grow();
  std::printf("%d\n", s.first());
}
