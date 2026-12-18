// expect: 'View' has a raw pointer field and its own destructor but no move constructor, move assignment; the compiler's copy copies the pointer, and both destructors free it [SCX0015]
// Built by the library from a named object of its own class, the element may still borrow it: the constructor chosen is a template, not a copy (R4 A).
#include <vector>
#include <string>
#include <cstddef>
#include <memory>
#include <optional>
#include <functional>
#include <utility>
#include <variant>
#include <any>
#include <map>
#include <deque>
#include <list>
#include <tuple>
#include <algorithm>
#include <ranges>
// Honest trusted classes shared by the programs.

// View: window on a vector's buffer; borrows the vector.
class __unsafe View {
  int* p_ = nullptr; std::size_t n_ = 0;
public:
  __unsafe explicit View(std::vector<int>& v) : p_(v.data()), n_(v.size()) {}
  __unsafe View(const View& o) : p_(o.p_), n_(o.n_) {}
  __unsafe View& operator=(const View& o) { p_ = o.p_; n_ = o.n_; return *this; }
  __unsafe ~View() {}
  __unsafe int get(std::size_t i) const { if (i >= n_) __builtin_trap(); return p_[i]; }
  __unsafe void set(std::size_t i, int x) { if (i >= n_) __builtin_trap(); p_[i] = x; }
  __unsafe int& at(std::size_t i) { if (i >= n_) __builtin_trap(); return p_[i]; }
};

// Tag: borrows a string and appends to it when destroyed (T14).
class __unsafe Tag {
  std::string* s_ = nullptr;
public:
  __unsafe explicit Tag(std::string& s) : s_(&s) {}
  __unsafe Tag(const Tag& o) : s_(o.s_) {}
  __unsafe Tag& operator=(const Tag& o) { s_ = o.s_; return *this; }
  __unsafe ~Tag() { volatile std::size_t n = s_->size(); (void)n; s_->append("0123456789abcdefghijklmnopqrstuvwxyz"); }
  __unsafe void retarget(std::string& s) { s_ = &s; }
  __unsafe const std::string& str() const { return *s_; }
};

// Box: owns a heap int; deep copies; ref() borrows the object.
class __unsafe Box {
  int* p_ = nullptr;
public:
  __unsafe explicit Box(int v) : p_(new int(v)) {}
  __unsafe Box(const Box& o) : p_(new int(*o.p_)) {}
  __unsafe Box(Box&& o) noexcept : p_(new int(*o.p_)) {}
  __unsafe Box& operator=(const Box& o) { int* q = new int(*o.p_); delete p_; p_ = q; return *this; }
  __unsafe ~Box() { delete p_; }
  __unsafe const int& ref() const { return *p_; }
  __unsafe void put(int v) { int* q = new int(v); delete p_; p_ = q; }
};

// Bus: no raw fields; its unsafe loops walk d_ while calling out.
class __unsafe Bus {
  std::vector<int> d_;
  std::function<void()> cb_;
public:
  void add(int x) { d_.push_back(x); }
  void on(std::function<void()> f) { cb_ = std::move(f); }
  __unsafe int sum_each(const std::function<void(int)>& f) {
    int s = 0;
    for (const int *p = d_.data(), *e = p + d_.size(); p != e; ++p) { f(*p); s += *p; }
    return s;
  }
  __unsafe int run() {
    int s = 0;
    for (const int *p = d_.data(), *e = p + d_.size(); p != e; ++p) { if (cb_) cb_(); s += *p; }
    return s;
  }
};

class __unsafe TBase {
protected:
  std::string* s_ = nullptr;
public:
  __unsafe explicit TBase(std::string& s) : s_(&s) {}
  __unsafe TBase(const TBase& o) : s_(o.s_) {}
  __unsafe TBase& operator=(const TBase& o) { s_ = o.s_; return *this; }
  __unsafe virtual ~TBase() { volatile std::size_t n = s_->size(); (void)n; s_->append("0123456789abcdefghijklmnopqrstuvwxyz"); }
  __unsafe void retarget(std::string& s) { s_ = &s; }
  __unsafe virtual void poke() { s_->append("0123456789abcdefghijklmnopqrstuvwxyz"); }
};
class __unsafe TDerived : public TBase {
  std::string* t_ = nullptr;
public:
  __unsafe TDerived(std::string& s, std::string& t) : TBase(s), t_(&t) {}
  __unsafe TDerived(const TDerived& o) : TBase(o), t_(o.t_) {}
  __unsafe TDerived& operator=(const TDerived& o) { TBase::operator=(o); t_ = o.t_; return *this; }
  __unsafe ~TDerived() override { volatile std::size_t n = t_->size(); (void)n; t_->append("0123456789abcdefghijklmnopqrstuvwxyz"); }
  __unsafe void poke() override { t_->append("0123456789abcdefghijklmnopqrstuvwxyz"); }
};

// Rc: single-threaded shared handle, non-atomic count; copies share a block.
class __unsafe Rc {
  struct Blk { long n = 1; int v = 0; };
  Blk* b_ = nullptr;
public:
  __unsafe explicit Rc(int v) : b_(new Blk{1, v}) {}
  __unsafe Rc(const Rc& o) : b_(o.b_) { ++b_->n; }
  __unsafe Rc& operator=(const Rc& o) { Rc t(o); std::swap(b_, t.b_); return *this; }
  __unsafe ~Rc() { if (--b_->n == 0) delete b_; }
  __unsafe int get() const { return b_->v; }
};

// Node: a copy shares the source's link; the converting template constructor links to its argument
// (a direct construction, so the new object borrows the argument, T9).
class __unsafe Node {
  const int* p_ = nullptr;
  int v_ = 0;
public:
  __unsafe explicit Node(int v) : v_(v) {}
  __unsafe Node(const Node& o) : p_(o.p_), v_(o.v_) {}
  __unsafe Node& operator=(const Node& o) { p_ = o.p_; v_ = o.v_; return *this; }
  template <class T> __unsafe Node(T& from) : p_(&from.v_) {}
  __unsafe Node(const Node& from, int) : p_(&from.v_) {}
  __unsafe int val() const { return p_ ? *p_ : v_; }
};

// NodeA: like Node, plus a template assignment that links to its argument.
class __unsafe NodeA {
  const int* p_ = nullptr;
  int v_ = 0;
public:
  __unsafe explicit NodeA(int v) : v_(v) {}
  __unsafe NodeA(const NodeA& o) : p_(o.p_), v_(o.v_) {}
  __unsafe NodeA& operator=(const NodeA& o) { p_ = o.p_; v_ = o.v_; return *this; }
  template <class T> __unsafe NodeA& operator=(T& from) { p_ = &from.v_; return *this; }
  __unsafe int val() const { return p_ ? *p_ : v_; }
};

template <class F> class __unsafe Defer {
  F f_;
public:
  __unsafe explicit Defer(F f) : f_(f) {}
  __unsafe Defer(const Defer& o) : f_(o.f_) {}
  __unsafe ~Defer() { f_(); }
};
class __unsafe Kid2 : public Node { public: __unsafe explicit Kid2(int v) : Node(v) {} };
int main() { std::vector<Node> v; { Node a(5); v.emplace_back(a); } return v[0].val(); }
