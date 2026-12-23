// A std::error_code is a view of its category. A function declared with no
// body that returns one borrows every argument whose type may reach a
// category at any depth (element, pointee, template argument, field, base),
// and none whose type provably cannot (a socket, a string).
// REQUIRES: system-darwin || scpp-windows-libcxx
// RUN: not %clang %{safe_cxx_libcxx} -std=c++23 -fsyntax-only -fsafe-cxx -ferror-limit=0 %s 2>&1 | FileCheck %s --implicit-check-not=error:

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <variant>
#include <vector>

struct Cat : std::error_category {
  std::string tag = std::string("cat");
  const char *name() const noexcept override { return "cat"; }
  std::string message(int) const override { return tag; }
};

std::error_code pick(std::vector<Cat> &);
std::error_code pick(std::unique_ptr<Cat> &);
std::error_code pick(std::optional<Cat> &);
std::error_code pick(std::map<int, Cat> &);
std::error_code pick(std::variant<int, Cat> &);
std::error_code pick(std::shared_ptr<Cat> &);
template <class T> std::error_code pick_any(T &);

int vec() {
  std::vector<Cat> cats(1);
  std::error_code ec = pick(cats);
  cats.clear();
  return ec.value();
}
// CHECK: error: 'ec' points into 'cats'
int uptr() {
  std::unique_ptr<Cat> c = std::make_unique<Cat>();
  std::error_code ec = pick(c);
  c.reset();
  return ec.value();
}
// CHECK: error: 'ec' points into 'c'
int opt() {
  std::optional<Cat> c;
  c.emplace();
  std::error_code ec = pick(c);
  c.reset();
  return ec.value();
}
// CHECK: error: 'ec' points into 'c'
int map() {
  std::map<int, Cat> m;
  m[1];
  std::error_code ec = pick(m);
  m.clear();
  return ec.value();
}
// CHECK: error: 'ec' points into 'm'
int variant() {
  std::variant<int, Cat> v(std::in_place_index<1>);
  std::error_code ec = pick(v);
  v = 1;
  return ec.value();
}
// CHECK: error: 'ec' points into 'v'
int sptr() {
  std::shared_ptr<Cat> c = std::make_shared<Cat>();
  std::error_code ec = pick(c);
  c.reset();
  return ec.value();
}
// CHECK: error: 'ec' points into 'c'
int templ() {
  std::vector<Cat> cats(1);
  std::error_code ec = pick_any(cats);
  cats.clear();
  return ec.value();
}
// CHECK: error: 'ec' points into 'cats'

// Nothing in these can hold a category: the code borrows neither.
struct Sock {
  int fd = -1;
  std::string host = std::string();
};
std::error_code connect(Sock &);
std::error_code open(const std::string &);
int sock() {
  Sock s;
  std::error_code ec = connect(s);
  s.host.clear();
  return ec.value();
}
int str() {
  std::string p("x");
  std::error_code ec = open(p);
  p.clear();
  return ec.value();
}
