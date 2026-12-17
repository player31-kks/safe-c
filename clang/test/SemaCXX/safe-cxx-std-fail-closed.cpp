// Safe C++ decides two facts about the standard library from
// safecxx-std.apinotes and fails closed without them: a std member called by
// name needs a SafeCXXEffect or SafeCXXMember note, and a std class holds a
// borrow unless a SafeCXXOwns: true note says it owns its data.
// REQUIRES: system-darwin
// RUN: not %clang -std=c++23 -fsyntax-only -fsafe-cxx -isystem %S/Inputs/safe-cxx-fail-closed %s 2>&1 | FileCheck %s --implicit-check-not=error:

#include <string>
#include <string_view>
#include <system_error>
#include <vector>
#include <widget.h>

// A member with no note is refused.
unsigned long max(const std::vector<int> &v) { return v.max_size(); }
// CHECK: error: 'std::vector::max_size' is not allowed in Safe C++: it has no Safe C++ annotations, so the checker cannot tell what it borrows, changes or frees; use an annotated alternative, or ask for it to be annotated

// A noted member is called as before.
unsigned long size(const std::vector<int> &v) { return v.size(); }

// A banned member keeps its reason.
void overwrite(std::string &s) {
  s.resize_and_overwrite(4, [](char *, unsigned long n) { return n; });
}
// CHECK: error: resize_and_overwrite is not allowed in Safe C++; the size its operation returns is not checked

// A std class with no owns note holds a borrow (and is not on the list).
struct HoldsWidget {
  std::widget w;
};
// CHECK: error: std::widget is not allowed in Safe C++
// CHECK: error: a field holding a raw pointer, reference or view is not allowed in Safe C++

// error_code's note says it holds a borrow (its category): it may not
// outlive a local category.
struct Cat : std::error_category {
  const char *name() const noexcept override { return "cat"; }
  std::string message(int) const override { return "cat"; }
};
std::error_code make() {
  Cat cat;
  return std::error_code(1, cat);
}
// CHECK: error: returning a class that holds a reference, pointer, view or iterator is not allowed in Safe C++
// CHECK: error: a temporary of a class that holds a borrow is not allowed in Safe C++

// Owning std classes hold a borrow only through their type arguments.
struct Owns {
  std::vector<std::string> names;
};
Owns build() { return Owns{{std::string("a")}}; }
struct HoldsViews {
  std::vector<std::string_view> names;
};
// CHECK: error: a field holding a raw pointer, reference or view is not allowed in Safe C++
