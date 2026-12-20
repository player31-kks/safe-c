// expect: cannot use 'views' because the result of 'views.begin()' borrows it as non-const
// A callable that writes through its arguments, passed to a std algorithm that hands it
// two views of the same element (or one already borrowed). Rust refuses the borrows.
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
    return std::equal(views.begin(), views.end(), views.begin(), views.end(), Predicate{});
}

