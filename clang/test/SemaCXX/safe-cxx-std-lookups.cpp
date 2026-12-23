// REQUIRES: system-darwin || scpp-windows-libcxx
// RUN: %clang %{safe_cxx_libcxx} -std=c++23 -fsyntax-only -fsafe-cxx -Xclang -verify %s
// RUN: not %clang %{safe_cxx_libcxx} -std=c++23 -fsyntax-only -fsafe-cxx -Xclang -fsafe-cxx-check-effect-notes %s 2>&1 | FileCheck %s --check-prefix=NOTES
// NOTES: checked the effect notes of {{[0-9]+}} standard library members, 0 missing

// Read-only lookups (count, contains, max_size, key_comp) and the plain
// mutators push, get, peek and put are on the standard library list. push
// still ends borrows into the container.

#include <map>
#include <set>
#include <stack>
#include <queue>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <istream>
#include <ostream>
#include <memory>

int lookups(const std::map<int, int> &m, const std::set<int> &s,
            const std::unordered_map<int, int> &um,
            const std::unordered_set<int> &us, const std::vector<int> &v) {
  int n = static_cast<int>(m.count(1) + us.count(2) + um.count(3));
  if (s.contains(4) && m.contains(5))
    ++n;
  if (v.max_size() > 0 && m.max_size() > 0)
    ++n;
  if (m.key_comp()(1, 2))
    ++n;
  return n;
}

int stacks(std::stack<int> &st, std::queue<int> &q) {
  st.push(1);
  q.push(2);
  return st.top() + q.front();
}

int kept_across_push(std::stack<int> &st) { // expected-error {{'r' points into 'st', which a later call may move or free before 'r' is used}}
  int &r = st.top();
  st.push(1);        // expected-note {{this call may move or free what 'st' holds}}
  return r;          // expected-note {{'r' is used here}}
}

int chars(std::istream &in, std::ostream &out) {
  int c = in.peek();
  if (c != std::char_traits<char>::eof())
    out.put(std::char_traits<char>::to_char_type(in.get()));
  return std::char_traits<char>::to_int_type('a');
}

// enable_shared_from_this holds only a weak_ptr to the object, so a class
// deriving from it owns its data and a shared_ptr to it can be passed.
class Node : public std::enable_shared_from_this<Node> { public: int v = 0; };
std::shared_ptr<const Node> self(std::shared_ptr<const Node> n) { return n->shared_from_this(); }
std::shared_ptr<const Node> keep(std::shared_ptr<const Node> n) { return n; }
