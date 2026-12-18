// expect: 'd' holds several __unsafe objects whose destructors run code; one's destructor may free what another still borrows [SCX0027]
// deque<LS2>: an int id field; the borrows live in a function-local static table inside an __unsafe member
#ifndef __SAFE_CXX__
#define __unsafe
#endif
#include <string>
#include <string_view>
#include <vector>
#include <optional>
#include <memory>
#include <utility>
#include <variant>
#include <tuple>
#include <functional>
#include <algorithm>
#include <numeric>
#include <ranges>
#include <array>
#include <deque>
#include <span>
// Ref: views a string. T6: keeps only the address of its const& argument; copies copy that address.
class __unsafe Ref { const std::string* p_;
public:
  __unsafe explicit Ref(const std::string& s) : p_(&s) {}
  __unsafe Ref(const Ref& o) : p_(o.p_) {}
  __unsafe Ref& operator=(const Ref& o) { p_ = o.p_; return *this; }
  __unsafe void set(const std::string& s) { p_ = &s; }
  __unsafe char at0() const { return (*p_)[0]; } };
// IRef: like Ref but converts implicitly from a string.
class __unsafe IRef { const std::string* p_;
public:
  __unsafe IRef(const std::string& s) : p_(&s) {}
  __unsafe IRef(const IRef& o) : p_(o.p_) {}
  __unsafe IRef& operator=(const IRef& o) { p_ = o.p_; return *this; }
  __unsafe char at0() const { return (*p_)[0]; } };
// Watch: reads the string it views when destroyed (T14 allows it).
class __unsafe Watch { const std::string* p_;
public:
  __unsafe explicit Watch(const std::string& s) : p_(&s) {}
  __unsafe Watch(const Watch& o) : p_(o.p_) {}
  __unsafe Watch& operator=(const Watch& o) { p_ = o.p_; return *this; }
  Watch(Watch&&) = default; Watch& operator=(Watch&&) = default;
  __unsafe ~Watch() { volatile char c = (*p_)[0]; (void)c; } };
// SMut: clears and frees the string it borrows mutably when destroyed (T14 allows it).
class __unsafe SMut { std::string* s_;
public:
  __unsafe explicit SMut(std::string& s) : s_(&s) {}
  SMut(const SMut&) = delete; SMut& operator=(const SMut&) = delete; SMut(SMut&&) = delete; SMut& operator=(SMut&&) = delete;
  __unsafe ~SMut() { s_->clear(); s_->shrink_to_fit(); }
  __unsafe void grow() { s_->append(1000, 'g'); } };
#include <set>
#include <queue>
#include <any>
#include <typeinfo>
#include <list>
#include <iterator>
#include <map>
// Keep: remembers the last string it was called with and returns the first char of the previous one.
// T6: non-const, so T11 says the object borrows the argument after a call; the read is of a borrow the checker tracks.
class __unsafe Keep { const std::string* p_ = nullptr;
public:
  Keep() = default;
  __unsafe Keep(const Keep& o) : p_(o.p_) {}
  __unsafe Keep& operator=(const Keep& o) { p_ = o.p_; return *this; }
  __unsafe char operator()(const std::string& s) { char c = p_ ? (*p_)[0] : 0; p_ = &s; return c; }
  __unsafe char last() const { return p_ ? (*p_)[0] : 0; } };
// PRef<T>: views a T (T6: keeps its const& argument's address only).
template <class T> class __unsafe PRef { const T* p_;
public:
  __unsafe explicit PRef(const T& x) : p_(&x) {}
  __unsafe PRef(const PRef& o) : p_(o.p_) {}
  __unsafe PRef& operator=(const PRef& o) { p_ = o.p_; return *this; }
  __unsafe T get() const { return *p_; } };
// SV: views a string's characters (T6: a string_view of its const& argument; copies copy the view).
class __unsafe SV { std::string_view v_;
public:
  __unsafe explicit SV(const std::string& s) : v_(s) {}
  __unsafe SV(const SV& o) : v_(o.v_) {}
  __unsafe SV& operator=(const SV& o) { v_ = o.v_; return *this; }
  __unsafe char at0() const { return v_[0]; } };
// VH: borrows a vector mutably. T6: get() hands back what it borrows; extend() appends src's elements (T13: src may not overlap the object).
class __unsafe VH { std::vector<int>* v_;
public:
  __unsafe explicit VH(std::vector<int>& v) : v_(&v) {}
  VH(const VH&) = delete; VH& operator=(const VH&) = delete;
  __unsafe std::vector<int>& vec() const { return *v_; }
  __unsafe void extend(const std::vector<int>& src) { for (int x : src) v_->push_back(x); }
  __unsafe void extend_n(const int& x, int n) { for (int i = 0; i < n; i++) v_->push_back(x); } };
// Own: owns a heap string. T6: copy deep-copies, move steals; operator= relies on T13 (its argument never overlaps the object).
class __unsafe Own { std::string* p_;
public:
  __unsafe explicit Own(const char* s) : p_(new std::string(s)) {}
  __unsafe Own(const Own& o) : p_(new std::string(*o.p_)) {}
  __unsafe Own(Own&& o) : p_(o.p_) { o.p_ = nullptr; }
  __unsafe Own& operator=(const Own& o) { delete p_; p_ = new std::string(*o.p_); return *this; }
  __unsafe Own& operator=(Own&& o) { delete p_; p_ = o.p_; o.p_ = nullptr; return *this; }
  __unsafe ~Own() { delete p_; }
  __unsafe char at0() const { return p_ ? (*p_)[0] : 0; } };
// VC: copyable VH. T6(d): a copy borrows the same vector, never the source object.
class __unsafe VC { std::vector<int>* v_;
public:
  __unsafe explicit VC(std::vector<int>& v) : v_(&v) {}
  __unsafe VC(const VC& o) : v_(o.v_) {}
  __unsafe VC& operator=(const VC& o) { v_ = o.v_; return *this; }
  __unsafe std::vector<int>& vec() const { return *v_; }
  __unsafe void extend(const std::vector<int>& src) { for (int x : src) v_->push_back(x); }  // T13: src may not overlap the object
  __unsafe void merge(const VC& o) { for (int x : *o.v_) v_->push_back(x); }  // T13: o (and what it borrows) may not overlap the object
  __unsafe void extend_span(std::span<const int> s) { for (int x : s) v_->push_back(x); }  // T13: s's elements may not overlap
  __unsafe void extend_it(std::vector<int>::const_iterator b, std::vector<int>::const_iterator e) { for (; b != e; ++b) v_->push_back(*b); }  // T13
  __unsafe void fill(std::vector<int>& dst) const { for (int x : *v_) dst.push_back(x); }  // T6(b): const, changes only dst; T13: dst may not overlap
  __unsafe void push(const int& x) { for (int i = 0; i < 1000; i++) v_->push_back(x); } };  // T13: x may not point into the vector
// HH: borrows a VC. T6: forwards to it; relies on T13 for s.
class __unsafe HH { VC* h_;
public:
  __unsafe explicit HH(VC& h) : h_(&h) {}
  HH(const HH&) = delete; HH& operator=(const HH&) = delete;
  __unsafe void extend(const std::vector<int>& s) { h_->extend(s); } };
// VE: constructor appends x 1000 times to v (T13: x may not point into v).
class __unsafe VE { std::vector<int>* v_;
public:
  __unsafe VE(std::vector<int>& v, const int& x) : v_(&v) { for (int i = 0; i < 1000; i++) v.push_back(x); }
  VE(const VE&) = delete; VE& operator=(const VE&) = delete; };
// VO: operators that append their vector argument (T13: argument may not overlap the object).
class __unsafe VO { std::vector<int>* v_;
public:
  __unsafe explicit VO(std::vector<int>& v) : v_(&v) {}
  VO(const VO&) = delete;
  __unsafe VO& operator<<(const std::vector<int>& s) { for (int x : s) v_->push_back(x); return *this; }
  __unsafe void operator()(const std::vector<int>& s) { for (int x : s) v_->push_back(x); }
  __unsafe int operator[](const std::vector<int>& s) { for (int x : s) v_->push_back(x); return 0; }
  __unsafe VO& operator=(const std::vector<int>& s) { for (int x : s) v_->push_back(x); return *this; }
  __unsafe VO& operator-=(const int& x) { for (int i = 0; i < 1000; i++) v_->push_back(x); return *this; } };
// SH: borrows a string mutably; appends views of other text (T13: the view may not overlap).
class __unsafe SH { std::string* s_;
public:
  __unsafe explicit SH(std::string& s) : s_(&s) {}
  SH(const SH&) = delete; SH& operator=(const SH&) = delete;
  __unsafe void app(std::string_view sv) { for (char c : sv) s_->push_back(c); }
  __unsafe void app2(const std::string& a, std::string_view sv) { for (char c : sv) s_->push_back(c); (void)a; } };
#include <fstream>
#include <sstream>
#include <filesystem>
#include <cstring>
#include <cstdlib>
#include <unistd.h>
#include <fcntl.h>
#include <ranges>
#include <unordered_map>
#include <unordered_set>
#include <exception>
#include <stdexcept>
#include <forward_list>
#include <concepts>
#include <type_traits>
// r17 helpers.
// NH: keeps what it borrows in a std::map node handle (map<int, string*>::node_type).
// Reader views the string's characters; clearer clears and frees the string.
// T6: a constructor's result borrows only its argument; the destructor uses what it borrows (T14).
using NodeP = std::map<int, std::string*>::node_type;
using NodeV = std::map<int, std::string_view>::node_type;
class __unsafe NH { NodeP p_; NodeV v_;
public: __unsafe explicit NH(const std::string& s) { std::map<int, std::string_view> m; m[0] = s; v_ = m.extract(0); }
  __unsafe NH(std::string& s, int) { std::map<int, std::string*> m; m[0] = &s; p_ = m.extract(0); }
  NH() = default;
  __unsafe void set(std::string& s) { std::map<int, std::string*> m; m[0] = &s; p_ = m.extract(0); }
  __unsafe void view(const std::string& s) { std::map<int, std::string_view> m; m[0] = s; v_ = m.extract(0); }
  NH(const NH&) = delete; NH& operator=(const NH&) = delete;
  __unsafe NH(NH&& o) : p_(std::move(o.p_)), v_(std::move(o.v_)) {} NH& operator=(NH&&) = delete;
  __unsafe ~NH() { if (!p_.empty()) { p_.mapped()->clear(); p_.mapped()->shrink_to_fit(); }
    if (!v_.empty()) { volatile char c = v_.mapped()[0]; (void)c; } } };
class __unsafe LS2 { int id_ = 0;
  __unsafe static int act(int op, int id, std::string* p, const std::string* r) {
    static std::vector<std::pair<std::string*, std::string_view>> t;
    if (op == 0) { t.push_back({p, r ? std::string_view(*r) : std::string_view()}); return (int)t.size() - 1; }
    auto e = t[id]; if (e.first) { e.first->clear(); e.first->shrink_to_fit(); } else { volatile char c = e.second[0]; (void)c; } return 0; }
public: __unsafe explicit LS2(const std::string& s) : id_(act(0, 0, nullptr, &s)) {}
  __unsafe LS2(std::string& s, int) : id_(act(0, 0, &s, nullptr)) {}
  LS2(const LS2&) = delete; LS2& operator=(const LS2&) = delete; LS2(LS2&&) = delete; LS2& operator=(LS2&&) = delete;
  __unsafe ~LS2() { act(1, id_, nullptr, nullptr); } };
int main() { std::string s(40, 's'); std::deque<LS2> d; d.emplace_back(s, 1); d.emplace_back(std::as_const(s)); return 0; }
