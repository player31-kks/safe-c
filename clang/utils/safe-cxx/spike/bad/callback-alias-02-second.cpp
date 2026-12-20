// expect: cannot use 'v' because the result of 'v.begin()' borrows it as non-const
// A callable that writes through its arguments, passed to a std algorithm that hands it
// two views of the same element (or one already borrowed). Rust refuses the borrows.
#include <algorithm>
#include <array>
#include <vector>

using Row = std::vector<int>;

bool compare(const Row& a, Row& b) {
    const int& saved = a[0];
    b.reserve(2'000'000);
    return saved == 0;
}

struct Predicate {
    operator decltype(&compare)() const { return compare; }
};

int main() {
    std::array<Row, 1> v{Row(1'000'000)};
    return std::equal(v.begin(), v.end(), v.begin(), v.end(), Predicate{});
}

