// Safe C++ decides two facts about the standard library from
// safecxx-std.apinotes and fails closed without them: a std member called by
// name needs a SafeCXXEffect or SafeCXXMember note, and a std class holds a
// borrow unless a SafeCXXOwns: true note says it owns its data.
// REQUIRES: system-darwin || scpp-windows-libcxx
// RUN: not %clang %{safe_cxx_libcxx} -std=c++23 -fsyntax-only -fsafe-cxx -isystem %S/Inputs/safe-cxx-fail-closed %s 2>&1 | FileCheck %s --implicit-check-not=error:

#include <expected>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>
#include <widget.h>

// A member with no note is refused.
std::allocator<int> alloc(const std::vector<int> &v) { return v.get_allocator(); }
// CHECK: error: 'std::vector::get_allocator' is not allowed in Safe C++: it has no Safe C++ annotations, so the checker cannot tell what it borrows, changes or frees; use an annotated alternative, or ask for it to be annotated

// A noted member is called as before.
unsigned long size(const std::vector<int> &v) { return v.size(); }

// A banned member keeps its reason.
void overwrite(std::string &s) {
  s.resize_and_overwrite(4, [](char *, unsigned long n) { return n; });
}
// CHECK: error: resize_and_overwrite is not allowed; the size its operation returns is not checked

// A std class with no owns note holds a borrow (and is not on the list).
struct HoldsWidget {
  std::widget w;
};
// CHECK: error: 'std::widget' is not on the Safe C++ library list
// CHECK: error: field 'w' borrows memory the struct doesn't own

// error_code's note makes it a view of its category: it may not outlive a
// local category.
struct Cat : std::error_category {
  const char *name() const noexcept override { return "cat"; }
  std::string message(int) const override { return "cat"; }
};
std::error_code make() {
  Cat cat;
  return std::error_code(1, cat);
}
// CHECK: error: stack memory associated with local variable 'cat' is returned

// One built from a static category, or with none, borrows nothing a caller
// can free.
std::error_code generic() { return std::error_code(1, std::generic_category()); }
std::error_code made() { return std::make_error_code(std::errc::invalid_argument); }
std::error_code none() { return std::error_code(); }
std::error_condition cond() {
  return std::make_error_condition(std::errc::invalid_argument);
}
// An expected holding one is tracked like an optional of a view.
std::expected<int, std::error_code> parsed(int n) {
  if (n < 0)
    return std::unexpected(std::make_error_code(std::errc::invalid_argument));
  return n;
}
std::expected<int, std::error_code> local_failure() {
  Cat cat;
  return std::unexpected(std::error_code(1, cat));
}
// CHECK: error: stack memory associated with local variable 'cat' is returned

// Owning std classes hold a borrow only through their type arguments.
struct Owns {
  std::vector<std::string> names;
};
Owns build() { return Owns{{std::string("a")}}; }
struct HoldsViews {
  std::vector<std::string_view> names;
};
// CHECK: error: field 'names' borrows memory the struct doesn't own
