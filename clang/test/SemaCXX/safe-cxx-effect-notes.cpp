// Safe C++ learns what a std member does from its SafeCXXEffect note in
// safecxx-std.apinotes and from nothing else; a member with none is taken at
// its worst. -fsafe-cxx-check-effect-notes names each member a file calls that
// may need a note (it returns something that can borrow, or it is non-const
// in a class the notes describe) and has none. The effects gate runs it over
// every Safe C++ program and port.
// REQUIRES: system-darwin || scpp-windows-libcxx
// RUN: %clang %{safe_cxx_libcxx} -std=c++23 -fsyntax-only -fsafe-cxx -Xclang -fsafe-cxx-check-effect-notes %s 2>&1 | FileCheck %s --implicit-check-not=error: --implicit-check-not="no effect note"
// RUN: not %clang %{safe_cxx_libcxx} -std=c++23 -fsyntax-only -fsafe-cxx -Xclang -fsafe-cxx-check-effect-notes -DMISSING %s 2>&1 | FileCheck %s --check-prefix=MISSING --implicit-check-not=error:
// CHECK: remark: checked the effect notes of {{[1-9][0-9]*}} standard library members, 0 missing
// MISSING: error: 'std::list::unique' is not allowed in Safe C++: it has no Safe C++ annotations
// MISSING: remark: no effect note for 'std::list::unique'
// MISSING: remark: checked the effect notes of {{[0-9]+}} standard library members, 1 missing

#include <deque>
#include <initializer_list>
#include <list>
#include <map>
#include <optional>
#include <string>
#include <vector>

int use(std::vector<int> &v, std::list<int> &l, std::map<int, int> &m,
        std::deque<int> &d, std::string &s, std::optional<int> &o) {
  int n = 0;
  for (int x : v)
    n += x;
  for (auto &[k, val] : m)
    n += val;
  for (int x : {1, 2, 3})
    n += x;
  v.push_back(1);
  l.push_back(2);
  d.push_front(3);
  s.append("x");
  n += v.at(0) + l.front() + d.back() + s[0] + o.value() + (int)v.size();
#ifdef MISSING
  l.unique();
#endif
  return n;
}
