// expect: this view overlaps one already in the container; a function given the container could write through one while it reads the other [SCX0011]
// A view class nested past the depth limit counted as not writable.
#include <cstdio>
#include <span>
#include <vector>
struct Node {
  std::vector<int> kids;
};
struct [[gsl::Pointer]] V0 {
  std::span<Node> s;
  explicit V0(std::span<Node> x) : s(x) {}
  Node &at() const { return s[0]; }
};
struct [[gsl::Pointer]] V1 {
  V0 in;
  explicit V1(V0 x) : in(x) {}
  Node &at() const { return in.at(); }
};
struct [[gsl::Pointer]] V2 {
  V1 in;
  explicit V2(V1 x) : in(x) {}
  Node &at() const { return in.at(); }
};
struct [[gsl::Pointer]] V3 {
  V2 in;
  explicit V3(V2 x) : in(x) {}
  Node &at() const { return in.at(); }
};
struct [[gsl::Pointer]] V4 {
  V3 in;
  explicit V4(V3 x) : in(x) {}
  Node &at() const { return in.at(); }
};
struct [[gsl::Pointer]] V5 {
  V4 in;
  explicit V5(V4 x) : in(x) {}
  Node &at() const { return in.at(); }
};
struct [[gsl::Pointer]] V6 {
  V5 in;
  explicit V6(V5 x) : in(x) {}
  Node &at() const { return in.at(); }
};
struct [[gsl::Pointer]] V7 {
  V6 in;
  explicit V7(V6 x) : in(x) {}
  Node &at() const { return in.at(); }
};
struct [[gsl::Pointer]] V8 {
  V7 in;
  explicit V8(V7 x) : in(x) {}
  Node &at() const { return in.at(); }
};
struct [[gsl::Pointer]] V9 {
  V8 in;
  explicit V9(V8 x) : in(x) {}
  Node &at() const { return in.at(); }
};
struct [[gsl::Pointer]] V10 {
  V9 in;
  explicit V10(V9 x) : in(x) {}
  Node &at() const { return in.at(); }
};
int f7() {
  std::vector<Node> v(1);
  v[0].kids = {1, 2};
  v[0].kids.shrink_to_fit();
  V7 one = V7(V6(V5(V4(V3(V2(V1(V0(std::span<Node>(v)))))))));
  std::vector<V7> vs;
  vs.push_back(one);
  vs.push_back(one);
  for (int k : vs[0].at().kids)
    vs[1].at().kids.push_back(k);
  return (int)v[0].kids.size();
}
int f10() {
  std::vector<Node> v(1);
  v[0].kids = {1, 2};
  v[0].kids.shrink_to_fit();
  V10 one = V10(V9(V8(V7(V6(V5(V4(V3(V2(V1(V0(std::span<Node>(v))))))))))));
  std::vector<V10> vs;
  vs.push_back(one);
  vs.push_back(one);
  for (int k : vs[0].at().kids)
    vs[1].at().kids.push_back(k);
  return (int)v[0].kids.size();
}
int main() { std::printf("%d", f10()); }
