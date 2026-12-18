// expect: this returns the view object a reference parameter refers to, not what the view borrows; callers keep only the borrowed data alive [SCX0006]
#include <algorithm>
#include <array>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <variant>
#include <vector>
#ifndef __SAFE_CXX__
#define __unsafe
#endif
#define L "hello world long string past sso buffer"
#define CAT(a, b) a##b
#define LB [[CAT(cla, ng)::lifetimebound]]
struct [[gsl::Pointer]] W {
  std::vector<int> &v;
  W(std::vector<int> &a) : v(a) {}
  std::span<int> all() const { return v; }
  void grow() const {
    for (int i = 0; i < 100; i++)
      v.push_back(i);
  }
  int first() const { return v.at(0); }
};
struct [[gsl::Pointer]] S {
  std::span<int> sp;
  S(std::span<int> a) : sp(a) {}
  int first() const { return sp[0]; }
  std::span<int> all() const { return sp; }
};
struct [[gsl::Pointer]] Q {
  std::span<int> sp;
  Q(std::span<int> a) : sp(a) {}
  Q with(const W &o LB) const { return Q(o.all()); }
  int first() const { return sp[0]; }
};
int main() {
  std::vector<int> w{1};
  Q q(w);
  std::vector<int> v{1, 2};
  W ww(v);
  Q q2 = q.with(ww);
  v.clear();
  v.shrink_to_fit();
  std::printf("%d\n", q2.first());
}
