// expect: with the same element as both arguments
// std::equal over const iterators still copies a mutable view into a callable reached through an inherited-free conversion to a function pointer (core rule 6).
#include <algorithm>
#include <array>
#include <span>
#include <vector>

using View = std::span<std::vector<int>>;

bool compare(View a, View b) {
    int& saved = a[0][0];
    b[0].reserve(2'000'000);
    return saved == 0;
}

struct Predicate {
    bool operator()(int, int) const { return true; }
    operator decltype(&compare)() const { return compare; }
};

int main() {
    std::vector<int> data[] = {std::vector<int>(1'000'000)};
    std::array<View, 1> views{data};
    return std::equal(views.cbegin(), views.cend(), views.cbegin(), views.cend(), Predicate{});
}

