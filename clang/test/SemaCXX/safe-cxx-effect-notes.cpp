// The gate for safecxx-std.apinotes: every member of each standard class below
// must get the same three answers (element accessor, keeps element
// references, invalidation method) from its SafeCXXEffect note as from the
// tables in LifetimeAnnotations.cpp, and every member the tables single out
// must have a note. A wrong, missing or extra note is an error here.
// REQUIRES: system-darwin
// RUN: %clang -std=c++23 -fsyntax-only -fsafe-cxx -Xclang -fsafe-cxx-check-effect-notes %s 2>&1 | FileCheck %s --implicit-check-not=error:
// CHECK: remark: checked the effect notes of {{[0-9]+}} methods in {{[0-9]+}} classes, 0 disagree

#include <array>
#include <bitset>
#include <deque>
#include <expected>
#include <flat_map>
#include <flat_set>
#include <forward_list>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <queue>
#include <set>
#include <span>
#include <stack>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <valarray>
#include <vector>

// sizeof instantiates each class and declares its members, as a use would.
template <class... T> constexpr bool complete = ((sizeof(T) > 0) && ...);
static_assert(complete<
    std::vector<int>, std::vector<bool>, std::basic_string<char>,
    std::basic_string_view<char>, std::deque<int>, std::list<int>,
    std::forward_list<int>, std::array<int, 4>, std::set<int>,
    std::multiset<int>, std::map<int, int>, std::multimap<int, int>,
    std::unordered_set<int>, std::unordered_multiset<int>,
    std::unordered_map<int, int>, std::unordered_multimap<int, int>,
    std::flat_set<int>, std::flat_multiset<int>, std::flat_map<int, int>,
    std::flat_multimap<int, int>, std::priority_queue<int>, std::queue<int>,
    std::stack<int>, std::unique_ptr<int>, std::unique_ptr<int[]>,
    std::shared_ptr<int>, std::optional<int>, std::expected<int, int>,
    std::span<int>, std::valarray<int>, std::bitset<8>>);
