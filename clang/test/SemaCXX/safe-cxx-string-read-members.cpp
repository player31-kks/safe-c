// The read-only members of std::string and std::string_view are accepted:
// each reads the characters and returns a bool, a size or a position, and
// remove_suffix only shrinks the view, as remove_prefix does. copy is not
// among them: it writes through a raw pointer.
// REQUIRES: system-darwin || scpp-windows-libcxx
// RUN: %clang %{safe_cxx_libcxx} -std=c++23 -fsyntax-only -fsafe-cxx -ferror-limit=0 -Xclang -verify -Xclang -verify-ignore-unexpected=note %s

#include <cstddef>
#include <string>
#include <string_view>

size_t string_reads(const std::string &s) {
  size_t n = 0;
  n += s.starts_with("ab") + s.starts_with('a');
  n += s.ends_with("yz") + s.ends_with('z');
  n += s.contains("mid") + s.contains('m');
  n += s.find("x") + s.rfind("x");
  n += s.find_first_of("xy") + s.find_last_of("xy");
  n += s.find_first_not_of(" ") + s.find_last_not_of(" ");
  n += s.length() + s.max_size();
  return n;
}

size_t view_reads(std::string_view v) {
  size_t n = 0;
  n += v.starts_with("ab") + v.starts_with('a');
  n += v.ends_with("yz") + v.ends_with('z');
  n += v.contains("mid") + v.contains('m');
  n += v.find("x") + v.rfind("x");
  n += v.find_first_of("xy") + v.find_last_of("xy");
  n += v.find_first_not_of(" ") + v.find_last_not_of(" ");
  n += v.length() + v.max_size();
  v.remove_prefix(1);
  v.remove_suffix(1);
  return n + v.size();
}

void copy_out(std::string_view v, char *buf) {
  v.copy(buf, 1); // expected-error {{'std::basic_string_view::copy' is not allowed in Safe C++}}
}
