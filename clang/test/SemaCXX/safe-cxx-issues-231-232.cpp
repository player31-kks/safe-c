// An unlisted std::ranges algorithm is refused like its std:: twin, though it
// is called through an operator() (#232: ranges::destroy double-freed). The
// read-only and heap siblings of listed algorithms are listed (#231).
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %S/Inputs/safe-cxx-ranges -verify %s

#include <algorithm>

void hole(std::vector<int> &v) {
  std::ranges::destroy(v); // expected-error {{'destroy' is not on the Safe C++ library list; the checker does not know what it keeps,}}
}
void listed(std::vector<int> &v) { std::ranges::sort(v); }

// The list is by name; the stand-in takes ints so only the name decides here.
// Real calls keep the iterator range rules (begin/end of one container).
bool listed_algorithms(int a, int b) {
  std::make_heap(a, b);
  return std::find_end(a, b, a, b) == std::find_first_of(a, b, a, b) &&
         std::is_heap(a, b) && std::is_permutation(a, b, a, b);
}

// Safe C++ fix notes.
// expected-note@9 {{use a standard container, algorithm or other listed alternative}}
