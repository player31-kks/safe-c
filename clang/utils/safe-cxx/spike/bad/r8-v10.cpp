// expect: a base class in view class 'D'; a view class is copied freely, so it holds only borrows and plain values and doesn't run code of its own [SCX0019]
#include <algorithm>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>
#ifndef __SAFE_CXX__
#define __unsafe
#endif
#define L "hello world long string past sso buffer"
#define CAT(a, b) a##b
#define LB [[CAT(cla, ng)::lifetimebound]]
struct [[gsl::Pointer]] B {
  std::vector<int> &v;
  B(std::vector<int> &a) : v(a) {}
  void grow() const {
    for (int i = 0; i < 100; i++)
      v.push_back(i);
  }
};
struct [[gsl::Pointer]] D : B {
  std::span<int> sp;
  D(std::vector<int> &a) : B(a), sp(a) {}
  int first() const { return sp[0]; }
};
int main() {
  std::vector<int> vec{1};
  D d(vec);
  d.grow();
  std::printf("%d\n", d.first());
}
